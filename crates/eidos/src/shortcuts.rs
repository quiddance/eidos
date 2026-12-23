//! Scoped native keyboard commands with reactive availability.
use super::*;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ShortcutKey {
    Character(char),
    Escape,
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ShortcutModifiers {
    None,
    Primary,
    PrimaryShift,
}
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum ShortcutEditing {
    #[default]
    OutsideTextInput,
    AllowInTextInput,
}
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Shortcut {
    pub key: ShortcutKey,
    pub modifiers: ShortcutModifiers,
    pub label: String,
    pub enabled: bool,
    pub editing: ShortcutEditing,
}
impl Shortcut {
    fn normalized(mut self) -> Self {
        assert!(
            !self.label.is_empty()
                && self.label.len() <= 256
                && !self
                    .label
                    .chars()
                    .any(|value| value.is_control() || matches!(value, '\u{2028}' | '\u{2029}')),
            "shortcut label must be nonempty single-line text of at most 256 UTF-8 bytes"
        );
        match &mut self.key {
            ShortcutKey::Character(key) => {
                assert!(
                    (' '..='~').contains(key) && self.modifiers != ShortcutModifiers::None,
                    "shortcut characters must be printable ASCII with Primary or PrimaryShift"
                );
                *key = key.to_ascii_lowercase();
            }
            ShortcutKey::Escape => assert!(
                self.modifiers == ShortcutModifiers::None,
                "Escape shortcut cannot have modifiers"
            ),
        }
        self
    }
}
#[derive(Default)]
pub(super) struct State {
    next: u32,
    entries: BTreeMap<u32, Rc<Registration>>,
    containers: BTreeMap<u32, Vec<u32>>,
    closed: bool,
}
impl State {
    pub(super) fn remove_container(
        &mut self,
        parent: u32,
        pending: &mut Vec<OwnedCommand>,
        retired: &mut Vec<Rc<Registration>>,
    ) {
        let Some(ids) = self.containers.remove(&parent) else {
            return;
        };
        for id in ids {
            if let Some(registration) = self.entries.remove(&id) {
                registration.active.set(false);
                pending.retain(|command| command.op != 15 || command.id != id);
                if !self.closed {
                    pending.push(OwnedCommand {
                        op: 16,
                        id,
                        ..Default::default()
                    });
                }
                retired.push(registration);
            }
        }
    }
}
pub(super) struct Registration {
    parent: u32,
    scope: Scope,
    read: Rc<dyn Fn() -> Shortcut>,
    snapshot: RefCell<Shortcut>,
    revision: Cell<u64>,
    active: Cell<bool>,
    action: RefCell<Box<dyn FnMut()>>,
}
impl Registration {
    pub(super) fn dispose(&self) {
        self.active.set(false);
        self.scope.dispose();
    }
}
fn command(id: u32, registration: &Registration) -> OwnedCommand {
    let value = registration.snapshot.borrow();
    let (kind, key) = match value.key {
        ShortcutKey::Character(key) => (0, key as u32),
        ShortcutKey::Escape => (1, 0),
    };
    let modifiers = match value.modifiers {
        ShortcutModifiers::None => 0,
        ShortcutModifiers::Primary => 1,
        ShortcutModifiers::PrimaryShift => 2,
    };
    let editing = match value.editing {
        ShortcutEditing::OutsideTextInput => 0,
        ShortcutEditing::AllowInTextInput => 1,
    };
    let mut text = registration.revision.get().to_le_bytes().to_vec();
    for value in [kind, key, modifiers, u32::from(value.enabled), editing] {
        text.extend(value.to_le_bytes());
    }
    OwnedCommand {
        op: 15,
        id,
        parent: registration.parent as i32,
        index: 1,
        text,
        label: value.label.clone(),
        ..Default::default()
    }
}
fn retire(inner: &Rc<RefCell<Inner>>, id: u32) {
    let removed = {
        let mut inner = inner.borrow_mut();
        let removed = inner.shortcuts.entries.remove(&id);
        if let Some(registration) = &removed {
            registration.active.set(false);
            if let Some(ids) = inner.shortcuts.containers.get_mut(&registration.parent) {
                ids.retain(|current| *current != id);
                if ids.is_empty() {
                    inner.shortcuts.containers.remove(&registration.parent);
                }
            }
            inner
                .pending
                .retain(|command| command.op != 15 || command.id != id);
            if !inner.shortcuts.closed {
                inner.pending.push(OwnedCommand {
                    op: 16,
                    id,
                    ..Default::default()
                });
            }
        }
        removed
    };
    drop(removed);
}
pub(super) fn close(inner: &Rc<RefCell<Inner>>) {
    let registrations = {
        let mut inner = inner.borrow_mut();
        inner.shortcuts.closed = true;
        inner.shortcuts.containers.clear();
        inner.pending.retain(|command| command.op != 15);
        std::mem::take(&mut inner.shortcuts.entries)
    };
    for registration in registrations.values() {
        registration.active.set(false);
    }
    for registration in registrations.into_values() {
        registration.dispose();
    }
}
impl Ui {
    /// Registers a command in the current container and reactive scope.
    /// Native matching consumes the key synchronously; actions run later.
    pub fn shortcut(
        &mut self,
        read: impl Fn() -> Shortcut + 'static,
        action: impl FnMut() + 'static,
    ) {
        let read: Rc<dyn Fn() -> Shortcut> = Rc::new(read);
        let initial = untrack(|| read()).normalized();
        let id = {
            let mut inner = self.inner.borrow_mut();
            assert!(
                !inner.shortcuts.closed && !inner.dispatcher.is_closing(),
                "shortcut host is closing"
            );
            assert!(
                inner.shortcuts.entries.len() < 1024,
                "shortcut host limit is 1024 registrations"
            );
            inner.shortcuts.next = inner
                .shortcuts
                .next
                .checked_add(1)
                .expect("shortcut identifiers exhausted");
            inner.shortcuts.next
        };
        let registration = Rc::new(Registration {
            parent: self.parent,
            scope: Scope::new(),
            read,
            snapshot: RefCell::new(initial),
            revision: Cell::new(1),
            active: Cell::new(true),
            action: RefCell::new(Box::new(action)),
        });
        let weak = Rc::downgrade(&self.inner);
        registration.scope.run(|| {
            on_cleanup(move || {
                if let Some(inner) = weak.upgrade() {
                    retire(&inner, id);
                }
            })
        });
        {
            let mut inner = self.inner.borrow_mut();
            inner.pending.push(command(id, &registration));
            assert!(
                inner.nodes.contains_key(&self.parent),
                "shortcut container exists"
            );
            inner
                .shortcuts
                .containers
                .entry(self.parent)
                .or_default()
                .push(id);
            inner.shortcuts.entries.insert(id, registration.clone());
        }
        let weak = Rc::downgrade(&self.inner);
        let entry = Rc::downgrade(&registration);
        registration.scope.run(|| {
            effect(move || {
                let Some(registration) = entry.upgrade() else {
                    return;
                };
                let value = (registration.read)().normalized();
                if !registration.active.get() || *registration.snapshot.borrow() == value {
                    return;
                }
                registration.revision.set(
                    registration
                        .revision
                        .get()
                        .checked_add(1)
                        .expect("shortcut revisions exhausted"),
                );
                *registration.snapshot.borrow_mut() = value;
                if let Some(inner) = weak.upgrade() {
                    let mut inner = inner.borrow_mut();
                    if !inner.shortcuts.closed && inner.shortcuts.entries.contains_key(&id) {
                        inner.pending.push(command(id, &registration));
                    }
                }
            });
        });
    }
}
/// # Safety
/// `app` is live and on its owning thread. A non-null invocation pointer must
/// address its declared readable bytes. Deliver outside borrowed native batches.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_shortcut(app: *mut Ui, invocation: Bytes) -> i32 {
    boundary(app, |ui| {
        if invocation.len != 16 || invocation.data.is_null() {
            return Err("shortcut invocation must contain 16 readable bytes".into());
        }
        let bytes = std::slice::from_raw_parts(invocation.data, invocation.len);
        let word = |offset| u32::from_le_bytes(bytes[offset..offset + 4].try_into().unwrap());
        let id = word(4);
        let revision = u64::from_le_bytes(bytes[8..16].try_into().unwrap());
        if word(0) != 1 || id == 0 || revision == 0 {
            return Err("invalid shortcut invocation".into());
        }
        let registration = {
            let inner = ui.inner.borrow();
            if inner.shortcuts.closed || inner.dispatcher.is_closing() {
                return Ok(());
            }
            inner.shortcuts.entries.get(&id).cloned()
        };
        let Some(registration) = registration else {
            return Ok(());
        };
        if !registration.active.get() || registration.revision.get() != revision {
            return Ok(());
        }
        let current = untrack(|| (registration.read)()).normalized();
        if !current.enabled || current != *registration.snapshot.borrow() {
            return Ok(());
        }
        {
            let inner = ui.inner.borrow();
            if inner.shortcuts.closed
                || !registration.active.get()
                || registration.revision.get() != revision
                || !inner.nodes.contains_key(&registration.parent)
                || inner.blocked(registration.parent)
                || !inner
                    .shortcuts
                    .entries
                    .get(&id)
                    .is_some_and(|entry| Rc::ptr_eq(entry, &registration))
            {
                return Ok(());
            }
        }
        if let Ok(mut action) = registration.action.try_borrow_mut() {
            registration.scope.run(&mut **action);
        }
        Ok(())
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    fn app() -> Ui {
        Ui::new("Shortcuts", "dev.eidos.shortcuts", 200., 200.)
    }
    fn descriptor(key: char) -> Shortcut {
        Shortcut {
            key: ShortcutKey::Character(key),
            modifiers: ShortcutModifiers::Primary,
            label: "Command".into(),
            enabled: true,
            editing: ShortcutEditing::OutsideTextInput,
        }
    }
    fn invocation(version: u32, id: u32, revision: u64) -> Vec<u8> {
        let mut bytes = version.to_le_bytes().to_vec();
        bytes.extend(id.to_le_bytes());
        bytes.extend(revision.to_le_bytes());
        bytes
    }
    fn send(ui: &mut Ui, id: u32, revision: u64) -> i32 {
        let bytes = invocation(1, id, revision);
        unsafe {
            eidos_ui_shortcut(
                ui,
                Bytes {
                    data: bytes.as_ptr(),
                    len: bytes.len(),
                },
            )
        }
    }
    fn current(ui: &Ui) -> (u32, u64) {
        let inner = ui.inner.borrow();
        let (&id, registration) = inner.shortcuts.entries.first_key_value().unwrap();
        (id, registration.revision.get())
    }
    #[test]
    fn binary_descriptor_normalizes_keys_and_reactive_fields_change_revision() {
        let mut ui = app();
        let state = signal(descriptor('K'));
        let read = state.clone();
        ui.shortcut(move || read.get(), || {});
        let (id, revision) = current(&ui);
        assert_eq!(revision, 1);
        {
            let inner = ui.inner.borrow();
            let command = inner.pending.iter().find(|c| c.op == 15).unwrap();
            assert_eq!((command.id, command.parent, command.index), (id, 0, 1));
            assert_eq!(command.text.len(), 28);
            assert_eq!(command.label, "Command");
            let words: Vec<_> = command.text[8..]
                .as_chunks::<4>()
                .0
                .iter()
                .copied()
                .map(u32::from_le_bytes)
                .collect();
            assert_eq!(words, [0, u32::from('k'), 1, 1, 0]);
        }
        state.update(|value| value.key = ShortcutKey::Character('k'));
        assert_eq!(current(&ui), (id, 1));
        state.update(|value| {
            value.enabled = false;
            value.editing = ShortcutEditing::AllowInTextInput;
            value.label = "Updated".into();
        });
        assert_eq!(current(&ui), (id, 2));
    }
    #[test]
    fn printable_ascii_punctuation_and_space_keep_logical_values() {
        let mut ui = app();
        let model = signal(descriptor(','));
        let read = model.clone();
        ui.shortcut(move || read.get(), || {});
        let (id, _) = current(&ui);
        for (offset, key) in [',', '[', ']', '-', '=', ' '].into_iter().enumerate() {
            model.update(|value| value.key = ShortcutKey::Character(key));
            let inner = ui.inner.borrow();
            let command = inner
                .pending
                .iter()
                .rev()
                .find(|command| command.id == id && command.op == 15)
                .unwrap();
            assert_eq!(
                u32::from_le_bytes(command.text[12..16].try_into().unwrap()),
                key as u32
            );
            assert_eq!(
                inner.shortcuts.entries[&id].revision.get(),
                offset as u64 + 1
            );
        }
    }
    #[test]
    fn current_descriptor_blocks_stale_before_effect_disabled_and_rebound_invocations() {
        let mut ui = app();
        let model = signal(descriptor('k'));
        let read = model.clone();
        let calls = Rc::new(Cell::new(0));
        let output = calls.clone();
        ui.shortcut(move || read.get(), move || output.set(output.get() + 1));
        let (id, revision) = current(&ui);
        batch(|| {
            model.update(|value| value.key = ShortcutKey::Character('l'));
            assert_eq!(send(&mut ui, id, revision), 1);
            assert_eq!(calls.get(), 0);
        });
        assert_eq!(send(&mut ui, id, revision), 1);
        assert_eq!(calls.get(), 0);
        assert_eq!(send(&mut ui, id, 2), 1);
        assert_eq!(calls.get(), 1);
        model.update(|value| value.enabled = false);
        assert_eq!(send(&mut ui, id, 3), 1);
        assert_eq!(calls.get(), 1);
        model.set(descriptor('k'));
        assert_eq!(send(&mut ui, id, 1), 1);
        assert_eq!(calls.get(), 1);
        assert_eq!(send(&mut ui, id, 4), 1);
        assert_eq!(calls.get(), 2);
    }
    #[test]
    fn malformed_invocations_and_invalid_models_never_run_actions() {
        let mut ui = app();
        let model = signal(descriptor('k'));
        let read = model.clone();
        ui.shortcut(move || read.get(), || panic!("unexpected shortcut action"));
        let (id, revision) = current(&ui);
        for bytes in [
            vec![],
            vec![0; 15],
            vec![0; 17],
            invocation(2, id, revision),
            invocation(1, 0, 1),
            invocation(1, id, 0),
        ] {
            assert_eq!(
                unsafe {
                    eidos_ui_shortcut(
                        &mut ui,
                        Bytes {
                            data: bytes.as_ptr(),
                            len: bytes.len(),
                        },
                    )
                },
                0
            );
        }
        assert_eq!(
            unsafe {
                eidos_ui_shortcut(
                    &mut ui,
                    Bytes {
                        data: std::ptr::null(),
                        len: 16,
                    },
                )
            },
            0
        );
        assert_eq!(send(&mut ui, u32::MAX, 1), 1);
        batch(|| {
            model.update(|value| value.label = "Invalid\nlabel".into());
            assert_eq!(send(&mut ui, id, revision), 0);
            model.set(descriptor('k'));
        });
        for separator in ['\u{2028}', '\u{2029}'] {
            let mut value = descriptor('k');
            value.label = format!("Invalid{separator}label");
            assert!(catch_unwind(AssertUnwindSafe(|| value.normalized())).is_err());
        }
        for mut value in [
            descriptor('é'),
            descriptor('\n'),
            descriptor('k'),
            descriptor('l'),
            descriptor('m'),
        ] {
            match value.key {
                ShortcutKey::Character('k') => value.modifiers = ShortcutModifiers::None,
                ShortcutKey::Character('l') => value.label.clear(),
                ShortcutKey::Character('m') => value.label = "x".repeat(257),
                _ => {}
            }
            assert!(catch_unwind(AssertUnwindSafe(|| value.normalized())).is_err());
        }
    }
    #[test]
    fn scope_and_container_removal_retire_actions_without_borrow_cycles() {
        let mut ui = app();
        let scope = Scope::new();
        let retained = Rc::new(());
        let weak = Rc::downgrade(&retained);
        scope.run(|| {
            ui.shortcut(
                || descriptor('k'),
                move || {
                    let _ = &retained;
                },
            )
        });
        let (id, _) = current(&ui);
        drop(scope);
        assert!(weak.upgrade().is_none());
        assert!(ui.inner.borrow().shortcuts.entries.is_empty());
        assert_eq!(send(&mut ui, id, 1), 1);
        assert!(ui
            .inner
            .borrow()
            .pending
            .iter()
            .any(|c| c.op == 16 && c.id == id));
        let container = ui.column(Style::default(), |ui| {
            ui.shortcut(|| descriptor('l'), || {})
        });
        let (next, _) = current(&ui);
        assert!(next > id);
        remove_nodes(&ui.inner, container.id);
        assert!(ui.inner.borrow().shortcuts.entries.is_empty());
        assert!(ui.inner.borrow().shortcuts.containers.is_empty());
        assert_eq!(send(&mut ui, next, 1), 1);
    }
    #[test]
    fn actions_can_unmount_their_scope_and_native_reentry_is_rejected() {
        let mut ui = app();
        let visible = signal(true);
        let read = visible.clone();
        let write = visible.clone();
        ui.show_when(
            move || read.get(),
            move |ui| {
                let write = write.clone();
                ui.shortcut(|| descriptor('k'), move || write.set(false));
            },
        );
        let (id, revision) = current(&ui);
        assert_eq!(send(&mut ui, id, revision), 1);
        assert!(!visible.get());
        assert!(ui.inner.borrow().shortcuts.entries.is_empty());
        ui.shortcut(|| descriptor('l'), || {});
        let (id, revision) = current(&ui);
        ui.busy.set(true);
        assert_eq!(send(&mut ui, id, revision), 0);
        ui.busy.set(false);
        assert_eq!(unsafe { eidos_ui_lifecycle(&mut ui, 5) }, 1);
        assert!(ui.inner.borrow().shortcuts.entries.is_empty());
        assert_eq!(send(&mut ui, id, revision), 1);
    }
    #[test]
    fn registration_cap_and_child_context_lifetimes_are_bounded() {
        let mut ui = app();
        for _ in 0..1024 {
            ui.shortcut(|| descriptor('k'), || {});
        }
        assert!(catch_unwind(AssertUnwindSafe(|| ui.shortcut(|| descriptor('k'), || {}))).is_err());
        ui.column(Style::default(), |_| {});
        assert_eq!(ui.inner.borrow().shortcuts.entries.len(), 1024);
        assert_eq!(unsafe { eidos_ui_lifecycle(&mut ui, 5) }, 1);
        assert!(ui.inner.borrow().shortcuts.entries.is_empty());
    }
}
