//! Reactive native menus. Native tracking and accessibility remain platform-owned.
use super::*;
use std::marker::PhantomData;
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum MenuItem<K> {
    Action {
        key: K,
        label: String,
        enabled: bool,
        checked: Option<bool>,
    },
    Separator,
    Submenu {
        label: String,
        items: Vec<MenuItem<K>>,
    },
}
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum MenuError {
    Closed,
    InvalidInput,
    Unsupported,
    Unavailable,
    Busy,
    Failed,
}
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum MenuState {
    Idle,
    Presented,
    Failed(MenuError),
}
impl std::fmt::Display for MenuError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        write!(f, "{self:?}")
    }
}
impl std::error::Error for MenuError {}
pub struct Menu<K> {
    inner: Weak<RefCell<Inner>>,
    entry: Weak<Entry>,
    id: u32,
    marker: PhantomData<K>,
}
impl<K> Clone for Menu<K> {
    fn clone(&self) -> Self {
        Self {
            inner: self.inner.clone(),
            entry: self.entry.clone(),
            id: self.id,
            marker: PhantomData,
        }
    }
}
#[derive(Default)]
pub(super) struct State {
    next: u32,
    entries: BTreeMap<u32, Rc<Entry>>,
    containers: BTreeMap<u32, Vec<u32>>,
    closed: bool,
}
pub(super) struct Entry {
    parent: u32,
    bar: bool,
    scope: Scope,
    active: Rc<Cell<bool>>,
    revision: Rc<Cell<u64>>,
    serial: Cell<u64>,
    delivered: Cell<u64>,
    presenting: Cell<bool>,
    dispatched: Cell<bool>,
    status: Signal<MenuState>,
    payload: RefCell<Vec<u8>>,
    invoke: RefCell<Box<dyn FnMut(u32, u64) -> bool>>,
}
impl Entry {
    pub(super) fn dispose(&self) {
        self.active.set(false);
        self.scope.dispose();
        if untrack(|| self.status.get()) != MenuState::Idle {
            self.status.set(MenuState::Idle);
        }
    }
}
fn encode<K: Clone + Eq>(items: &[MenuItem<K>], bar: bool) -> Vec<u8> {
    fn visit<K: Clone + Eq>(
        items: &[MenuItem<K>],
        depth: u32,
        keys: &mut Vec<K>,
        records: &mut u32,
        out: &mut Vec<u8>,
    ) {
        assert!(depth <= 8, "menu nesting exceeds eight levels");
        for item in items {
            *records += 1;
            assert!(*records <= 256, "menu exceeds 256 items");
            let (kind, action, flags, label) = match item {
                MenuItem::Action {
                    key,
                    label,
                    enabled,
                    checked,
                } => {
                    assert!(!keys.contains(key), "menu action keys must be unique");
                    keys.push(key.clone());
                    (
                        0,
                        keys.len() as u32,
                        u32::from(*enabled)
                            | if checked.is_some() { 2 } else { 0 }
                            | if *checked == Some(true) { 4 } else { 0 },
                        label.as_str(),
                    )
                }
                MenuItem::Separator => (1, 0, 0, ""),
                MenuItem::Submenu { label, .. } => (2, 0, 1, label.as_str()),
            };
            assert!(
                kind == 1
                    || (!label.is_empty()
                        && label.len() <= 256
                        && !label
                            .chars()
                            .any(|c| c.is_control() || matches!(c, '\u{2028}' | '\u{2029}'))),
                "invalid menu label"
            );
            for value in [kind, action, depth, flags, label.len() as u32] {
                out.extend(value.to_le_bytes());
            }
            out.extend(label.as_bytes());
            if let MenuItem::Submenu { items, .. } = item {
                visit(items, depth + 1, keys, records, out);
            }
        }
    }
    assert!(
        !bar || items
            .iter()
            .all(|item| matches!(item, MenuItem::Submenu { .. })),
        "menu bars require top-level submenus"
    );
    let mut result = vec![0; 4];
    let mut count = 0;
    visit(items, 0, &mut Vec::new(), &mut count, &mut result);
    result[..4].copy_from_slice(&count.to_le_bytes());
    assert!(result.len() + 8 <= 64 * 1024, "menu payload exceeds 64 KiB");
    result
}
fn action<K: Clone>(items: &[MenuItem<K>], wanted: u32, current: &mut u32) -> Option<(K, bool)> {
    for item in items {
        match item {
            MenuItem::Action { key, enabled, .. } => {
                *current += 1;
                if *current == wanted {
                    return Some((key.clone(), *enabled));
                }
            }
            MenuItem::Submenu { items, .. } => {
                if let Some(value) = action(items, wanted, current) {
                    return Some(value);
                }
            }
            MenuItem::Separator => {}
        }
    }
    None
}
fn command(id: u32, entry: &Entry) -> OwnedCommand {
    let mut text = entry.revision.get().to_le_bytes().to_vec();
    text.extend(&*entry.payload.borrow());
    OwnedCommand {
        op: 17,
        id,
        parent: entry.parent as i32,
        kind: u32::from(entry.bar),
        index: 1,
        text,
        ..Default::default()
    }
}
fn enqueue(pending: &mut Vec<OwnedCommand>, next: OwnedCommand) {
    // An upsert retires old tracking; presentation requests follow its latest model.
    // A newer show/dismiss supersedes only earlier presentation requests.
    pending.retain(|command| {
        command.id != next.id
            || match next.op {
                17 => !matches!(command.op, 17..=19),
                18 | 19 => !matches!(command.op, 18 | 19),
                _ => true,
            }
    });
    pending.push(next);
}
fn retire(inner: &Rc<RefCell<Inner>>, id: u32) {
    let entry = {
        let mut inner = inner.borrow_mut();
        let entry = inner.menus.entries.remove(&id);
        if let Some(entry) = &entry {
            entry.active.set(false);
            if let Some(ids) = inner.menus.containers.get_mut(&entry.parent) {
                ids.retain(|value| *value != id);
                if ids.is_empty() {
                    inner.menus.containers.remove(&entry.parent);
                }
            }
            inner
                .pending
                .retain(|command| !matches!(command.op, 17..=19) || command.id != id);
            if !inner.menus.closed && entry.dispatched.get() {
                inner.pending.push(OwnedCommand {
                    op: 20,
                    id,
                    ..Default::default()
                });
            }
        }
        entry
    };
    if let Some(entry) = entry {
        if untrack(|| entry.status.get()) != MenuState::Idle {
            entry.status.set(MenuState::Idle);
        }
    }
}
impl State {
    pub(super) fn remove_container(
        &mut self,
        parent: u32,
        pending: &mut Vec<OwnedCommand>,
        retired: &mut Vec<Rc<Entry>>,
    ) {
        if let Some(ids) = self.containers.remove(&parent) {
            for id in ids {
                if let Some(entry) = self.entries.remove(&id) {
                    entry.active.set(false);
                    pending.retain(|command| !matches!(command.op, 17..=19) || command.id != id);
                    if !self.closed && entry.dispatched.get() {
                        pending.push(OwnedCommand {
                            op: 20,
                            id,
                            ..Default::default()
                        });
                    }
                    retired.push(entry);
                }
            }
        }
    }
}
pub(super) fn dispatched(state: &State, commands: &[OwnedCommand]) {
    for command in commands.iter().filter(|command| command.op == 17) {
        if let Some(entry) = state.entries.get(&command.id) {
            entry.dispatched.set(true);
        }
    }
}
pub(super) fn close(inner: &Rc<RefCell<Inner>>) {
    let entries = {
        let mut inner = inner.borrow_mut();
        inner.menus.closed = true;
        inner.menus.containers.clear();
        inner.pending.retain(|c| !matches!(c.op, 17..=19));
        std::mem::take(&mut inner.menus.entries)
    };
    for entry in entries.values() {
        entry.active.set(false);
    }
    for entry in entries.into_values() {
        entry.dispose();
        if untrack(|| entry.status.get()) != MenuState::Idle {
            entry.status.set(MenuState::Idle);
        }
    }
}
impl Ui {
    pub fn menu<K: Clone + Eq + 'static>(
        &mut self,
        read: impl Fn() -> Vec<MenuItem<K>> + 'static,
        action: impl FnMut(K) + 'static,
    ) -> Menu<K> {
        self.mount_menu(false, read, action)
    }
    pub fn menu_bar<K: Clone + Eq + 'static>(
        &mut self,
        read: impl Fn() -> Vec<MenuItem<K>> + 'static,
        action: impl FnMut(K) + 'static,
    ) -> Menu<K> {
        self.mount_menu(true, read, action)
    }
    fn mount_menu<K: Clone + Eq + 'static>(
        &mut self,
        bar: bool,
        read: impl Fn() -> Vec<MenuItem<K>> + 'static,
        mut handler: impl FnMut(K) + 'static,
    ) -> Menu<K> {
        let read = Rc::new(read);
        let initial = untrack(|| read());
        let payload = encode(&initial, bar);
        let snapshot = Rc::new(RefCell::new(initial));
        let id = {
            let mut inner = self.inner.borrow_mut();
            assert!(
                !inner.menus.closed && !inner.dispatcher.is_closing(),
                "menu host is closed"
            );
            assert!(
                inner.menus.entries.len() < 64,
                "host supports at most 64 live menus"
            );
            assert!(
                !bar || !inner.menus.entries.values().any(|entry| entry.bar),
                "only one live menu bar is allowed per host"
            );
            inner.menus.next = inner
                .menus
                .next
                .checked_add(1)
                .expect("menu identifiers exhausted");
            inner.menus.next
        };
        let current = read.clone();
        let expected = snapshot.clone();
        let active = Rc::new(Cell::new(true));
        let revision = Rc::new(Cell::new(1));
        let alive = active.clone();
        let current_revision = revision.clone();
        let entry = Rc::new(Entry {
            parent: self.parent,
            bar,
            scope: Scope::new(),
            active,
            revision,
            serial: Cell::new(0),
            delivered: Cell::new(0),
            presenting: Cell::new(false),
            dispatched: Cell::new(false),
            status: signal(MenuState::Idle),
            payload: RefCell::new(payload),
            invoke: RefCell::new(Box::new(move |id, captured_revision| {
                let value = untrack(|| current());
                encode(&value, bar);
                if !alive.get()
                    || current_revision.get() != captured_revision
                    || value != *expected.borrow()
                {
                    return false;
                }
                if let Some((key, true)) = action(&value, id, &mut 0) {
                    handler(key);
                    true
                } else {
                    false
                }
            })),
        });
        let weak = Rc::downgrade(&self.inner);
        entry.scope.run(|| {
            on_cleanup(move || {
                if let Some(inner) = weak.upgrade() {
                    retire(&inner, id);
                }
            })
        });
        {
            let mut inner = self.inner.borrow_mut();
            enqueue(&mut inner.pending, command(id, &entry));
            inner
                .menus
                .containers
                .entry(self.parent)
                .or_default()
                .push(id);
            inner.menus.entries.insert(id, entry.clone());
        }
        let weak = Rc::downgrade(&self.inner);
        let observed = Rc::downgrade(&entry);
        entry.scope.run(|| {
            effect(move || {
                let value = read();
                let payload = encode(&value, bar);
                let Some(entry) = observed.upgrade() else {
                    return;
                };
                if !entry.active.get() || value == *snapshot.borrow() {
                    return;
                }
                if !entry.bar {
                    entry.presenting.set(false);
                }
                *snapshot.borrow_mut() = value;
                *entry.payload.borrow_mut() = payload;
                entry.revision.set(
                    entry
                        .revision
                        .get()
                        .checked_add(1)
                        .expect("menu revision exhausted"),
                );
                if let Some(inner) = weak.upgrade() {
                    let mut inner = inner.borrow_mut();
                    if !inner.menus.closed {
                        enqueue(&mut inner.pending, command(id, &entry));
                    }
                }
                if untrack(|| entry.status.get()) != MenuState::Idle {
                    entry.status.set(MenuState::Idle);
                }
            })
        });
        Menu {
            inner: Rc::downgrade(&self.inner),
            entry: Rc::downgrade(&entry),
            id,
            marker: PhantomData,
        }
    }
}
impl<K> Menu<K> {
    pub fn state(&self) -> Memo<MenuState> {
        let entry = self.entry.clone();
        memo(move || {
            entry
                .upgrade()
                .map_or(MenuState::Idle, |entry| entry.status.get())
        })
    }
    pub fn show(&self, anchor: &Element) -> Result<(), MenuError> {
        let inner = self.inner.upgrade().ok_or(MenuError::Closed)?;
        let entry = self
            .entry
            .upgrade()
            .filter(|entry| entry.active.get())
            .ok_or(MenuError::Closed)?;
        if entry.bar {
            return Err(MenuError::InvalidInput);
        }
        if !anchor.inner.ptr_eq(&self.inner) {
            return Err(MenuError::InvalidInput);
        }
        let mut state = inner.borrow_mut();
        if state.menus.closed || state.dispatcher.is_closing() {
            return Err(MenuError::Closed);
        }
        if !state.nodes.contains_key(&anchor.id)
            || state.blocked(anchor.id)
            || state.blocked(entry.parent)
        {
            return Err(MenuError::Unavailable);
        }
        let serial = entry.serial.get().checked_add(1).ok_or(MenuError::Failed)?;
        entry.serial.set(serial);
        entry.presenting.set(true);
        let mut text = entry.revision.get().to_le_bytes().to_vec();
        text.extend(serial.to_le_bytes());
        enqueue(
            &mut state.pending,
            OwnedCommand {
                op: 18,
                id: self.id,
                parent: anchor.id as i32,
                index: 1,
                text,
                ..Default::default()
            },
        );
        drop(state);
        windows::fanout(None);
        Ok(())
    }
    pub fn dismiss(&self) {
        if let (Some(inner), Some(entry)) = (self.inner.upgrade(), self.entry.upgrade()) {
            if entry.active.get() && !entry.bar && entry.presenting.replace(false) {
                enqueue(
                    &mut inner.borrow_mut().pending,
                    OwnedCommand {
                        op: 19,
                        id: self.id,
                        text: entry.serial.get().to_le_bytes().to_vec(),
                        ..Default::default()
                    },
                );
                windows::fanout(None);
            }
        }
    }
}
/// # Safety
/// app and event are valid on the owning thread, outside borrowed native batches.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_menu(app: *mut Ui, event: Bytes) -> i32 {
    boundary(app, |ui| {
        if event.len != 32 || event.data.is_null() {
            return Err("invalid menu event length".into());
        }
        let bytes = std::slice::from_raw_parts(event.data, event.len);
        let word = |n| u32::from_le_bytes(bytes[n..n + 4].try_into().unwrap());
        let wide = |n| u64::from_le_bytes(bytes[n..n + 8].try_into().unwrap());
        let id = word(4);
        let revision = wide(8);
        let serial = wide(16);
        let kind = word(24);
        let value = word(28);
        if word(0) != 1
            || id == 0
            || revision == 0
            || kind > 1
            || (kind == 0 && value > 5)
            || (kind == 1 && !(1..=256).contains(&value))
        {
            return Err("invalid menu event".into());
        }
        let entry = {
            let inner = ui.inner.borrow();
            if inner.menus.closed || inner.dispatcher.is_closing() {
                return Ok(());
            }
            inner.menus.entries.get(&id).cloned()
        };
        let Some(entry) = entry else { return Ok(()) };
        if !entry.active.get() || entry.revision.get() != revision {
            return Ok(());
        }
        if entry.bar {
            if kind == 0 && serial != 0 {
                return Err("invalid menu bar state serial".into());
            }
        } else if serial == 0 || serial != entry.serial.get() {
            return Ok(());
        }
        if kind == 0 {
            if value == 1 && !entry.bar && !entry.presenting.get() {
                return Ok(());
            }
            if entry.bar {
                if value == 1 {
                    entry.presenting.set(true);
                } else if value >= 2 {
                    entry.presenting.set(false);
                }
            } else if value != 1 {
                entry.presenting.set(false);
            }
            let next = match value {
                0 => MenuState::Idle,
                1 => MenuState::Presented,
                2 => MenuState::Failed(MenuError::Unsupported),
                3 => MenuState::Failed(MenuError::Unavailable),
                4 => MenuState::Failed(MenuError::Busy),
                _ => MenuState::Failed(MenuError::Failed),
            };
            if untrack(|| entry.status.get()) != next {
                entry.status.set(next);
            }
        } else {
            if !entry.presenting.get() || serial == 0 || serial <= entry.delivered.get() {
                return Ok(());
            }
            entry.delivered.set(serial);
            if !entry.bar {
                entry.presenting.set(false);
            }
            if ui.inner.borrow().blocked(entry.parent) {
                return Ok(());
            }
            if let Ok(mut invoke) = entry.invoke.try_borrow_mut() {
                entry.scope.run(|| invoke(value, revision));
            }
            if !entry.bar && untrack(|| entry.status.get()) != MenuState::Idle {
                entry.status.set(MenuState::Idle);
            }
        }
        Ok(())
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    fn app() -> Ui {
        Ui::new("Menus", "dev.eidos.menus", 320., 240.)
    }
    fn item(key: u32, enabled: bool) -> MenuItem<u32> {
        MenuItem::Action {
            key,
            label: format!("Action {key}"),
            enabled,
            checked: None,
        }
    }
    fn event(
        ui: &mut Ui,
        menu: &Menu<u32>,
        revision: u64,
        serial: u64,
        kind: u32,
        value: u32,
    ) -> i32 {
        let mut bytes = 1u32.to_le_bytes().to_vec();
        bytes.extend(menu.id.to_le_bytes());
        bytes.extend(revision.to_le_bytes());
        bytes.extend(serial.to_le_bytes());
        bytes.extend(kind.to_le_bytes());
        bytes.extend(value.to_le_bytes());
        unsafe {
            eidos_ui_menu(
                ui,
                Bytes {
                    data: bytes.as_ptr(),
                    len: bytes.len(),
                },
            )
        }
    }
    #[test]
    fn stale_before_effect_and_dismissed_actions_never_dispatch() {
        let mut ui = app();
        let model = signal(vec![item(1, true)]);
        let read = model.clone();
        let calls = signal(Vec::new());
        let write = calls.clone();
        let menu = ui.menu(
            move || read.get(),
            move |key| write.update(|values| values.push(key)),
        );
        let anchor = ui.button("Menu", || {});
        menu.show(&anchor).unwrap();
        batch(|| {
            model.set(vec![item(2, true)]);
            assert_eq!(event(&mut ui, &menu, 1, 1, 1, 1), 1);
        });
        assert!(calls.get().is_empty());
        menu.show(&anchor).unwrap();
        assert_eq!(event(&mut ui, &menu, 2, 2, 1, 1), 1);
        assert_eq!(calls.get(), vec![2]);
        event(&mut ui, &menu, 2, 2, 1, 1);
        assert_eq!(calls.get(), vec![2]);
        menu.show(&anchor).unwrap();
        menu.dismiss();
        event(&mut ui, &menu, 2, 3, 1, 1);
        assert_eq!(calls.get(), vec![2]);
    }
    #[test]
    fn bar_serials_allow_repeated_clicks_but_not_replay_and_only_one_bar() {
        let mut ui = app();
        let calls = signal(0);
        let count = calls.clone();
        let menu = ui.menu_bar(
            || {
                vec![MenuItem::Submenu {
                    label: "File".into(),
                    items: vec![item(1, true)],
                }]
            },
            move |_| count.update(|value| *value += 1),
        );
        assert!(catch_unwind(AssertUnwindSafe(|| ui.menu_bar::<u32>(Vec::new, |_| {}))).is_err());
        event(&mut ui, &menu, 1, 0, 0, 1);
        for serial in [1, 1, 2, 1] {
            event(&mut ui, &menu, 1, serial, 1, 1);
        }
        assert_eq!(calls.get(), 2);
        event(&mut ui, &menu, 1, 0, 0, 2);
        event(&mut ui, &menu, 1, 3, 1, 1);
        assert_eq!(calls.get(), 2);
    }
    #[test]
    fn scope_container_close_and_foreign_anchor_are_safe() {
        let mut ui = app();
        let other = app();
        let scope = Scope::detached();
        let calls = signal(0);
        let write = calls.clone();
        let menu =
            scope.run(|| ui.menu(|| vec![item(1, true)], move |_| write.update(|v| *v += 1)));
        let anchor = Element {
            inner: Rc::downgrade(&other.inner),
            id: 0,
        };
        assert_eq!(menu.show(&anchor), Err(MenuError::InvalidInput));
        scope.dispose();
        assert_eq!(menu.show(&anchor), Err(MenuError::Closed));
        event(&mut ui, &menu, 1, 1, 1, 1);
        assert_eq!(calls.get(), 0);
        let container = ui.column(Style::default(), |ui| {
            ui.menu(|| vec![item(2, true)], |_| {});
        });
        remove_nodes(&ui.inner, container.id);
        assert!(ui.inner.borrow().menus.entries.is_empty());
        unsafe {
            assert_eq!(eidos_ui_menu(&mut ui, Bytes::default()), 0);
        }
    }
    #[test]
    fn menu_tree_rejects_duplicate_keys_invalid_labels_and_wrong_bar_shape() {
        assert!(catch_unwind(|| encode(&[item(1, true), item(1, false)], false)).is_err());
        assert!(catch_unwind(|| encode(&[item(1, true)], true)).is_err());
        let mut items = vec![item(1, true)];
        for _ in 0..10 {
            items = vec![MenuItem::Submenu {
                label: "Nested".into(),
                items,
            }];
        }
        assert!(catch_unwind(|| encode(&items, false)).is_err());
    }
}

#[cfg(test)]
#[path = "menu_queue_tests.rs"]
mod queue_tests;
