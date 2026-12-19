//! Scoped observation of native input and hardware-navigation focus.
use super::*;

#[derive(Default)]
pub(super) struct State {
    current: [u32; 2],
    observers: BTreeMap<u32, Signal<bool>>,
    observing: bool,
    closed: bool,
}
impl State {
    pub(super) fn remove(&mut self, id: u32, changes: &mut Vec<Signal<bool>>) {
        let focused = id != 0 && self.current.contains(&id);
        for owner in &mut self.current {
            if *owner == id {
                *owner = 0;
            }
        }
        if let Some(observed) = self.observers.remove(&id) {
            if focused {
                changes.push(observed);
            }
        }
    }
    fn update(&mut self, next: [u32; 2]) -> Vec<(Signal<bool>, bool)> {
        let mut affected = [self.current[0], self.current[1], next[0], next[1]];
        affected.sort_unstable();
        let mut changes = Vec::new();
        let mut previous = 0;
        for id in affected {
            if id == 0 || id == previous {
                continue;
            }
            previous = id;
            let was = self.current.contains(&id);
            let now = next.contains(&id);
            if was != now {
                if let Some(observed) = self.observers.get(&id) {
                    changes.push((observed.clone(), now));
                }
            }
        }
        self.current = next;
        changes
    }
}

impl Element {
    /// Queues a best-effort native focus request. It neither activates the app nor
    /// moves accessibility focus. Removed targets are ignored.
    pub fn request_focus(&self) {
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        let mut inner = inner.borrow_mut();
        if inner.focus.closed
            || inner.dispatcher.is_closing()
            || self.id == 0
            || inner.blocked(self.id)
            || inner.nodes.get(&self.id).is_none_or(|node| {
                node.decorative || matches!(node.kind, OTP_DISPLAY | ICON | BADGE)
            })
        {
            return;
        }
        inner.pending.push(OwnedCommand {
            op: 13,
            id: self.id,
            ..Default::default()
        });
    }

    /// True when this control or its internal editor owns native input or
    /// hardware-navigation focus. Different controls may be focused together.
    pub fn focused(&self) -> Memo<bool> {
        let observed = self.inner.upgrade().and_then(|inner| {
            let mut inner = inner.borrow_mut();
            if inner.focus.closed
                || inner.dispatcher.is_closing()
                || self.id == 0
                || inner.nodes.get(&self.id).is_none_or(|node| {
                    node.decorative || matches!(node.kind, OTP_DISPLAY | ICON | BADGE)
                })
            {
                return None;
            }
            if !inner.focus.observing {
                inner.focus.observing = true;
                inner.pending.push(OwnedCommand {
                    op: 14,
                    id: 0,
                    ..Default::default()
                });
            }
            let initial = inner.focus.current.contains(&self.id);
            Some(
                inner
                    .focus
                    .observers
                    .entry(self.id)
                    .or_insert_with(|| signal(initial))
                    .clone(),
            )
        });
        memo(move || observed.as_ref().is_some_and(Signal::get))
    }
}

pub(super) fn clear_hidden(inner: &mut Inner) -> Vec<(Signal<bool>, bool)> {
    let owners = inner.focus.current;
    if owners == [0, 0] {
        return Vec::new();
    }
    let visible = owners.map(|id| if inner.blocked(id) { 0 } else { id });
    inner.focus.update(visible)
}

pub(super) fn close(inner: &Rc<RefCell<Inner>>) {
    let (current, observers) = {
        let mut inner = inner.borrow_mut();
        inner.focus.closed = true;
        let current = std::mem::take(&mut inner.focus.current);
        (current, std::mem::take(&mut inner.focus.observers))
    };
    batch(|| {
        for id in current {
            if id != 0 {
                if let Some(observed) = observers.get(&id) {
                    observed.set(false);
                }
            }
        }
    });
}

/// # Safety
/// `app` is live and on its owning thread. A non-null snapshot pointer addresses
/// `snapshot.len` readable bytes. Deliver outside borrowed updates and layout.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_focus(app: *mut Ui, snapshot: Bytes) -> i32 {
    boundary(app, |ui| {
        if snapshot.len != 12 || snapshot.data.is_null() {
            return Err("focus snapshot must contain 12 readable bytes".into());
        }
        let bytes = std::slice::from_raw_parts(snapshot.data, snapshot.len);
        let word = |offset| u32::from_le_bytes(bytes[offset..offset + 4].try_into().unwrap());
        if word(0) != 1 {
            return Err("unsupported focus snapshot version".into());
        }
        let changes = {
            let mut inner = ui.inner.borrow_mut();
            if inner.focus.closed || inner.dispatcher.is_closing() {
                return Ok(());
            }
            let mut next = [word(4), word(8)];
            for id in &mut next {
                if !inner.nodes.contains_key(id) || inner.blocked(*id) {
                    *id = 0;
                }
            }
            next.sort_unstable();
            if next[0] == next[1] {
                next[1] = 0;
                next.sort_unstable();
            }
            inner.focus.update(next)
        };
        batch(|| {
            for (observed, value) in changes {
                observed.set(value);
            }
        });
        Ok(())
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    fn app() -> Ui {
        Ui::new("Focus", "dev.eidos.focus", 320., 240.)
    }
    fn bytes(version: u32, first: u32, second: u32) -> [u8; 12] {
        let mut bytes = [0; 12];
        bytes[..4].copy_from_slice(&version.to_le_bytes());
        bytes[4..8].copy_from_slice(&first.to_le_bytes());
        bytes[8..].copy_from_slice(&second.to_le_bytes());
        bytes
    }
    fn send(ui: &mut Ui, first: u32, second: u32) -> i32 {
        let bytes = bytes(1, first, second);
        unsafe {
            eidos_ui_focus(
                ui,
                Bytes {
                    data: bytes.as_ptr(),
                    len: bytes.len(),
                },
            )
        }
    }
    fn from_id(ui: &Ui, id: u32) -> Element {
        Element {
            inner: Rc::downgrade(&ui.inner),
            id,
        }
    }

    #[test]
    fn lazy_observation_and_requests_preserve_create_order() {
        let mut ui = app();
        assert!(ui.inner.borrow().focus.observers.is_empty());
        let target = ui.input("Name", signal(String::new()));
        target.request_focus();
        assert!(ui.inner.borrow().focus.observers.is_empty());
        let first = target.focused();
        let second = target.focused();
        assert!(!first.get() && !second.get());
        let inner = ui.inner.borrow();
        assert_eq!(inner.focus.observers.len(), 1);
        assert_eq!(inner.pending.iter().filter(|c| c.op == 14).count(), 1);
        let create = inner
            .pending
            .iter()
            .position(|c| c.op == 0 && c.id == target.id)
            .unwrap();
        let request = inner.pending.iter().position(|c| c.op == 13).unwrap();
        assert!(create < request);
        assert!(inner
            .pending
            .iter()
            .filter(|c| c.op == 13 || c.op == 14)
            .all(|c| c.text.is_empty() && c.label.is_empty()));
    }

    #[test]
    fn two_owners_update_atomically_without_notifying_unrelated_controls() {
        let mut ui = app();
        let a = ui.button("A", || {});
        let b = ui.button("B", || {});
        let c = ui.button("C", || {});
        let af = a.focused();
        let bf = b.focused();
        let cf = c.focused();
        let pairs = Rc::new(RefCell::new(Vec::new()));
        let output = pairs.clone();
        let _pair = effect(move || output.borrow_mut().push((af.get(), bf.get())));
        let unrelated = Rc::new(Cell::new(0));
        let output = unrelated.clone();
        let _other = effect(move || {
            let _ = cf.get();
            output.set(output.get() + 1);
        });
        assert_eq!(send(&mut ui, a.id, b.id), 1);
        assert_eq!(*pairs.borrow(), [(false, false), (true, true)]);
        assert_eq!(send(&mut ui, b.id, a.id), 1);
        assert_eq!(pairs.borrow().len(), 2);
        assert_eq!(send(&mut ui, a.id, a.id), 1);
        assert_eq!(pairs.borrow().last(), Some(&(true, false)));
        assert_eq!(send(&mut ui, a.id, 0), 1);
        assert_eq!(pairs.borrow().len(), 3);
        assert_eq!(unrelated.get(), 1);
        assert_eq!(send(&mut ui, 0, 0), 1);
        assert_eq!(pairs.borrow().last(), Some(&(false, false)));
    }

    #[test]
    fn malformed_snapshots_do_not_change_state_and_unknown_owners_are_filtered() {
        let mut ui = app();
        let target = ui.button("Target", || {});
        let observed = target.focused();
        assert_eq!(send(&mut ui, target.id, 0), 1);
        for value in [vec![], vec![0; 11], vec![0; 13], bytes(2, 0, 0).to_vec()] {
            assert_eq!(
                unsafe {
                    eidos_ui_focus(
                        &mut ui,
                        Bytes {
                            data: value.as_ptr(),
                            len: value.len(),
                        },
                    )
                },
                0
            );
            assert!(observed.get());
        }
        assert_eq!(
            unsafe {
                eidos_ui_focus(
                    &mut ui,
                    Bytes {
                        data: std::ptr::null(),
                        len: 12,
                    },
                )
            },
            0
        );
        assert!(observed.get());
        assert_eq!(send(&mut ui, u32::MAX, target.id), 1);
        assert!(observed.get());
        assert_eq!(send(&mut ui, u32::MAX, u32::MAX), 1);
        assert!(!observed.get());
    }

    #[test]
    fn conditional_removal_clears_root_observer_and_allows_reentrant_ui_work() {
        let mut ui = app();
        let visible = signal(true);
        let read = visible.clone();
        let target = Rc::new(RefCell::new(None));
        let output = target.clone();
        ui.show_when(
            move || read.get(),
            move |ui| {
                *output.borrow_mut() = Some(ui.input("Conditional", signal(String::new())));
            },
        );
        let target = target.borrow().as_ref().unwrap().clone();
        let observed = target.focused();
        let read = observed.clone();
        let weak = Rc::downgrade(&ui.inner);
        let loss = Rc::new(Cell::new(0));
        let output = loss.clone();
        let was = Cell::new(false);
        let _effect = effect(move || {
            let now = read.get();
            if was.replace(now) && !now {
                let mut ui = Ui::context(weak.upgrade().unwrap(), 0, None);
                ui.text(|| "Focus lost".into());
                output.set(output.get() + 1);
            }
        });
        assert_eq!(send(&mut ui, target.id, 0), 1);
        visible.set(false);
        assert!(!observed.get());
        assert_eq!(loss.get(), 1);
        assert!(ui.inner.borrow().focus.observers.is_empty());
        assert_eq!(send(&mut ui, target.id, 0), 1);
        assert!(!observed.get());
        let commands = ui.inner.borrow().pending.len();
        target.request_focus();
        assert_eq!(ui.inner.borrow().pending.len(), commands);
    }

    #[test]
    fn keyed_and_virtual_removal_clear_surviving_observers() {
        let mut ui = app();
        let items = signal(vec![1u32, 2]);
        let read = items.clone();
        ui.for_each_keyed(
            move || read.get(),
            |value| *value,
            |ui, value| {
                ui.button(format!("Key {}", value.get()), || {});
            },
        );
        let id = ui.inspect().iter().find(|n| n.text == "Key 1").unwrap().id;
        let observed = from_id(&ui, id).focused();
        assert_eq!(send(&mut ui, id, 0), 1);
        items.set(vec![2]);
        assert!(!observed.get());

        let values = signal((0..100usize).collect::<Vec<_>>());
        let list = ui.virtual_list(
            Style::default(),
            VirtualOptions::default(),
            VirtualSource::signal(values.clone(), |value| *value),
            |ui, value| {
                ui.button(format!("Row {}", value.get()), || {});
            },
        );
        let id = ui.inspect().iter().find(|n| n.text == "Row 0").unwrap().id;
        let observed = from_id(&ui, id).focused();
        let read = observed.clone();
        let was = Cell::new(false);
        let remaining = values.clone();
        let _effect = effect(move || {
            let now = read.get();
            if was.replace(now) && !now {
                remaining.set(Vec::new());
            }
        });
        assert_eq!(send(&mut ui, id, 0), 1);
        list.scroll_to_index(90);
        assert!(!observed.get());
        assert!(values.get().is_empty());
    }

    #[test]
    fn scoped_memos_stop_and_closing_clears_surviving_observers() {
        let mut ui = app();
        let target = ui.button("Target", || {});
        let root = target.focused();
        let scope = Scope::new();
        let calls = Rc::new(Cell::new(0));
        let output = calls.clone();
        scope.run(|| {
            let child = target.focused();
            effect(move || {
                let _ = child.get();
                output.set(output.get() + 1);
            });
        });
        assert_eq!(send(&mut ui, target.id, 0), 1);
        assert!(root.get());
        assert_eq!(calls.get(), 2);
        drop(scope);
        ui.column(Style::default(), |_| {});
        assert_eq!(unsafe { eidos_ui_lifecycle(&mut ui, 5) }, 1);
        assert!(!root.get());
        assert_eq!(calls.get(), 2);
        assert_eq!(send(&mut ui, target.id, 0), 1);
        assert!(!root.get());
        let commands = ui.inner.borrow().pending.len();
        target.request_focus();
        assert_eq!(ui.inner.borrow().pending.len(), commands);
    }

    #[test]
    fn owning_ui_destruction_clears_focus_without_retaining_the_tree() {
        let app = create_app(|| {
            let mut ui = app();
            ui.button("Target", || {});
            ui
        });
        assert!(!app.is_null());
        let ui = unsafe { &mut *app };
        let id = ui.inspect().iter().find(|n| n.text == "Target").unwrap().id;
        let observed = from_id(ui, id).focused();
        let weak = Rc::downgrade(&ui.inner);
        assert_eq!(send(ui, id, 0), 1);
        assert!(observed.get());
        unsafe { eidos_ui_destroy(app) };
        assert!(!observed.get());
        assert!(weak.upgrade().is_none());
    }
}
