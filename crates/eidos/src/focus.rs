//! Scoped observation of native input and hardware-navigation focus.
use super::*;

#[derive(Default)]
pub(super) struct State {
    pub(super) selection: Option<u32>,
    pub(super) composing: BTreeSet<u32>,
    current: [u32; 2],
    observers: BTreeMap<u32, Signal<bool>>,
    within: BTreeMap<u32, Signal<bool>>,
    hover: BTreeMap<u32, Signal<bool>>,
    observing: bool,
    closed: bool,
}
fn contains_focus(nodes: &BTreeMap<u32, Node>, owners: [u32; 2], target: u32) -> bool {
    owners.into_iter().any(|mut id| {
        while id != 0 {
            if id == target {
                return true;
            }
            id = nodes.get(&id).and_then(|n| n.parent).unwrap_or_default();
        }
        false
    })
}

impl State {
    pub(super) fn remove(
        &mut self,
        id: u32,
        nodes: &BTreeMap<u32, Node>,
        changes: &mut Vec<Signal<bool>>,
    ) {
        self.composing.remove(&id);
        if self.selection == Some(id) {
            self.selection = None;
        }
        let focused = id != 0 && self.current.contains(&id);
        for owner in &mut self.current {
            if *owner == id {
                *owner = 0;
            }
        }
        changes.extend(self.within.remove(&id));
        changes.extend(self.hover.remove(&id));
        if focused {
            for (&target, signal) in &self.within {
                if !contains_focus(nodes, self.current, target) && untrack(|| signal.get()) {
                    changes.push(signal.clone());
                }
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

pub(super) fn hover(ui: &Ui, id: u32, text: Bytes, checked: u8) -> Result<(), String> {
    if text.len != 0 || checked > 1 {
        return Err("invalid hover event".into());
    }
    let signal = ui.inner.borrow().focus.hover.get(&id).cloned();
    if let Some(signal) = signal {
        signal.set(checked != 0);
    }
    Ok(())
}

fn update_owners(inner: &mut Inner, next: [u32; 2]) -> Vec<(Signal<bool>, bool)> {
    let mut changes = inner.focus.update(next);
    for (&id, signal) in &inner.focus.within {
        let value = contains_focus(&inner.nodes, next, id);
        if value != untrack(|| signal.get()) {
            changes.push((signal.clone(), value));
        }
    }
    changes
}

impl Element {
    /// Gives a grid of direct button children one tab stop on AppKit and WinUI.
    /// Supply the number of columns in row-major order. Navigation moves focus
    /// without selecting an item. Use [Ui::selectable_row] for selected state.
    #[track_caller]
    pub fn icon_grid_navigation(&self, columns: u32) {
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        let mut inner = inner.borrow_mut();
        if inner.focus.closed || inner.dispatcher.is_closing() {
            return;
        }
        let Some(grid) = inner.nodes.get(&self.id) else {
            return;
        };
        assert!(columns > 0, "icon grid requires a positive column count");
        assert!(
            !grid.decorative && grid.layout_kind == layout::Layout::Grid,
            "expected a standalone grid"
        );
        assert!(
            inner
                .tree
                .children(grid.layout)
                .unwrap()
                .into_iter()
                .all(|child| {
                    let id = inner.tree.get_node_context(child).unwrap().0;
                    matches!(inner.nodes[&id].kind, 3 | CONTENT_BUTTON)
                }),
            "icon grid requires direct button children"
        );
        inner.pending.push(OwnedCommand {
            op: 76,
            id: self.id,
            index: columns,
            ..Default::default()
        });
    }

    /// Routes Return and Escape within this container to its default and
    /// cancel buttons on AppKit and WinUI. Bind again if either button is
    /// replaced. Both must belong to this container's subtree.
    #[track_caller]
    pub fn dialog_keys(&self, default: &Element, cancel: &Element) {
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        let mut inner = inner.borrow_mut();
        if inner.focus.closed || inner.dispatcher.is_closing() {
            return;
        }
        let Some(container) = inner.nodes.get(&self.id) else {
            return;
        };
        assert!(
            !container.decorative && matches!(container.kind, 0 | 1 | 10),
            "expected a standalone container"
        );
        for target in [default, cancel] {
            assert!(
                self.inner.ptr_eq(&target.inner),
                "dialog buttons must belong to the same UI"
            );
            let Some(node) = inner.nodes.get(&target.id) else {
                return;
            };
            assert!(
                matches!(node.kind, 3 | CONTENT_BUTTON)
                    && contains_focus(&inner.nodes, [target.id, 0], self.id),
                "expected a descendant button"
            );
        }
        inner.pending.push(OwnedCommand {
            op: 77,
            id: self.id,
            index: default.id,
            kind: cancel.id,
            ..Default::default()
        });
    }

    /// Observe the pointer over a row, column, grid or stack, including its padding and descendants.
    pub fn hovered(&self) -> Memo<bool> {
        self.container_observer(true)
    }

    /// Observe native editing or keyboard focus within this container without adding a tab stop.
    pub fn focus_within(&self) -> Memo<bool> {
        self.container_observer(false)
    }

    fn container_observer(&self, hover: bool) -> Memo<bool> {
        let observed = self.inner.upgrade().and_then(|inner| {
            let mut inner = inner.borrow_mut();
            if inner.focus.closed || inner.dispatcher.is_closing() {
                return None;
            }
            let id = self.id;
            let node = inner.nodes.get(&id)?;
            assert!(
                !node.decorative && matches!(node.kind, 0 | 1 | 10),
                "expected a standalone container"
            );
            if hover {
                if let Some(existing) = inner.focus.hover.get(&id) {
                    return Some(existing.clone());
                }
                let value = signal(false);
                inner.focus.hover.insert(id, value.clone());
                inner.pending.push(OwnedCommand {
                    op: 72,
                    id,
                    ..Default::default()
                });
                Some(value)
            } else {
                if !inner.focus.observing {
                    inner.focus.observing = true;
                    inner.pending.push(OwnedCommand {
                        op: 14,
                        ..Default::default()
                    });
                }
                let initial = contains_focus(&inner.nodes, inner.focus.current, id);
                Some(
                    inner
                        .focus
                        .within
                        .entry(id)
                        .or_insert_with(|| signal(initial))
                        .clone(),
                )
            }
        });
        memo(move || observed.as_ref().is_some_and(Signal::get))
    }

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
                node.decorative || matches!(node.kind, OTP_DISPLAY | ICON | BADGE | SCRIM)
            })
        {
            return;
        }
        inner.focus.selection = None;
        inner.pending.push(OwnedCommand {
            op: 13,
            id: self.id,
            ..Default::default()
        });
    }

    /// Cancels earlier pending focus and select-all requests for this element.
    /// Current focus and text composition are unchanged. When a retained view
    /// starts representing a different item, call this before requesting focus
    /// for the replacement, even within the same batch.
    pub fn cancel_pending_focus(&self) {
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        let mut inner = inner.borrow_mut();
        if inner.focus.closed
            || inner.dispatcher.is_closing()
            || self.id == 0
            || !inner.nodes.contains_key(&self.id)
        {
            return;
        }
        if inner.focus.selection == Some(self.id) {
            inner.focus.selection = None;
        }
        inner.pending.push(OwnedCommand {
            op: 65,
            id: self.id,
            ..Default::default()
        });
    }

    /// Focus an input or search field and select its entire contents, even
    /// when already focused. Requests during composition are ignored.
    pub fn focus_and_select_all(&self) {
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        let mut inner = inner.borrow_mut();
        if !inner.focus.closed
            && !inner.dispatcher.is_closing()
            && inner.focus.composing.is_empty()
            && inner
                .nodes
                .get(&self.id)
                .is_some_and(|n| matches!(n.kind, 4 | 17))
        {
            inner.focus.selection = Some(self.id);
        }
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
                    node.decorative || matches!(node.kind, OTP_DISPLAY | ICON | BADGE | SCRIM)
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

// Resolve after reactive effects so a single snapshot can reveal and select a field.
pub(super) fn flush_selection(inner: &mut Inner) {
    if let Some(id) = inner.focus.selection.take() {
        if !inner.focus.closed
            && !inner.dispatcher.is_closing()
            && inner.focus.composing.is_empty()
            && interactions::enabled(inner, id)
        {
            inner.pending.push(OwnedCommand {
                op: 13,
                id,
                index: 1,
                ..Default::default()
            });
        }
    }
}

pub(super) fn cancel_hidden_input(inner: &mut Inner) {
    if inner.focus.selection.is_some_and(|id| inner.hidden(id)) {
        inner.focus.selection = None;
    }
    // Losing native focus can end composition during a borrowed batch.
    // Retire that session without synthesizing a committed edit.
    let mut composing = std::mem::take(&mut inner.focus.composing);
    composing.retain(|owner| {
        if !inner.hidden(*owner) {
            return true;
        }
        if let Some(ControlBinding::Input {
            committed: Some(edit),
            ..
        }) = inner
            .nodes
            .get(owner)
            .and_then(|node| node.binding.as_ref())
        {
            edit.borrow_mut().before = None;
        }
        false
    });
    inner.focus.composing = composing;
}

pub(super) fn clear_hidden(inner: &mut Inner) -> Vec<(Signal<bool>, bool)> {
    let owners = inner.focus.current;

    let visible = owners.map(|id| if inner.blocked(id) { 0 } else { id });
    let mut changes = update_owners(inner, visible);
    for (&id, signal) in &inner.focus.hover {
        if inner.blocked(id) && untrack(|| signal.get()) {
            changes.push((signal.clone(), false));
        }
    }
    changes
}

pub(super) fn close(inner: &Rc<RefCell<Inner>>) {
    composition::close(inner);
    let (current, observers, within, hover) = {
        let mut inner = inner.borrow_mut();
        inner.focus.closed = true;
        let current = std::mem::take(&mut inner.focus.current);
        (
            current,
            std::mem::take(&mut inner.focus.observers),
            std::mem::take(&mut inner.focus.within),
            std::mem::take(&mut inner.focus.hover),
        )
    };
    batch(|| {
        for signal in within.into_values().chain(hover.into_values()) {
            signal.set(false);
        }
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
            update_owners(&mut inner, next)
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

    fn drain(ui: &mut Ui) -> Vec<(u32, u32, u32)> {
        let mut out = Commands::default();
        assert_eq!(unsafe { eidos_ui_updates(ui, &mut out) }, 1);
        ui.inner
            .borrow()
            .outgoing
            .iter()
            .map(|c| (c.op, c.id, c.index))
            .collect()
    }

    #[test]
    fn cancel_pending_focus_preserves_replacement_order_on_retained_extension() {
        struct Keyed;
        impl NativeExtension for Keyed {
            const NAME: &'static str = "dev.eidos.keyed";
            const VERSION: u32 = 1;
            type Properties = u8;
            type Event = ();
            fn encode(key: &u8) -> Vec<u8> {
                vec![*key]
            }
            fn decode_event(_: &[u8]) -> Result<(), String> {
                Ok(())
            }
        }
        let mut ui = app();
        let key = signal(1u8);
        let read = key.clone();
        let item = ui.native::<Keyed>("Item", move || read.get(), |_| {});
        let id = item.id;
        drain(&mut ui);
        item.request_focus();
        key.set(2);
        item.cancel_pending_focus();
        item.request_focus();
        assert_eq!(
            drain(&mut ui),
            [(13, id, 0), (8, id, 0), (65, id, 0), (13, id, 0)]
        );
        batch(|| {
            item.cancel_pending_focus();
            key.set(3);
            item.request_focus();
        });
        // The property effect runs at batch end, before native focus is applied.
        assert_eq!(drain(&mut ui), [(65, id, 0), (13, id, 0), (8, id, 0)]);
        assert!(drain(&mut ui).is_empty());
    }

    #[test]
    fn cancel_pending_focus_is_scoped_and_leaves_active_editing_intact() {
        let mut ui = app();
        let field = ui.input("Title", signal(String::new()));
        let peer = ui.input("Peer", signal(String::new()));
        let focused = field.focused();
        drain(&mut ui);
        field.focus_and_select_all();
        field.cancel_pending_focus();
        assert_eq!(drain(&mut ui), [(65, field.id, 0)]);
        peer.focus_and_select_all();
        field.cancel_pending_focus();
        assert_eq!(drain(&mut ui), [(65, field.id, 0), (13, peer.id, 1)]);
        assert_eq!(send(&mut ui, field.id, 0), 1);
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, field.id, 1, Bytes::of("語"), 1) },
            1
        );
        field.cancel_pending_focus();
        assert!(focused.get());
        assert!(ui.inner.borrow().focus.composing.contains(&field.id));
    }

    #[test]
    fn cancel_pending_focus_ignores_retired_and_closing_targets() {
        let mut ui = app();
        let mounted = signal(true);
        let show = mounted.clone();
        ui.show_when(
            move || show.get(),
            |ui| {
                ui.button("Item", || {});
            },
        );
        let item = from_id(
            &ui,
            ui.inspect()
                .iter()
                .find(|node| node.text == "Item")
                .unwrap()
                .id,
        );
        let peer = ui.input("Peer", signal(String::new()));
        mounted.set(false);
        drain(&mut ui);
        item.cancel_pending_focus();
        assert!(drain(&mut ui).is_empty());
        assert_eq!(unsafe { eidos_ui_lifecycle(&mut ui, 5) }, 1);
        peer.cancel_pending_focus();
        assert!(!drain(&mut ui).iter().any(|c| c.0 == 65));
        drop(ui);
        peer.cancel_pending_focus();
    }

    #[test]
    fn passive_container_tracks_hover_and_descendant_focus_independently() {
        let mut ui = app();
        let mut a = 0;
        let mut b = 0;
        let shown = signal(true);
        let row = ui.row(Style::default(), |ui| {
            ui.column(Style::default(), |ui| {
                a = ui.input("Title", signal(String::new())).id;
                b = ui.button("Close", || {}).id;
            });
        });
        let read = shown.clone();
        row.visible(move || read.get());
        drain(&mut ui);
        let hover = row.hovered();
        let duplicate = row.hovered();
        let within = row.focus_within();
        let direct = row.focused();
        assert_eq!(drain(&mut ui), [(72, row.id, 0), (14, 0, 0)]);
        let enter = |ui: &mut Ui| unsafe { eidos_ui_event(ui, row.id, 13, Bytes::default(), 1) };
        assert_eq!(enter(&mut ui), 1);
        assert!(hover.get() && duplicate.get() && !within.get());
        assert_eq!(send(&mut ui, a, 0), 1);
        assert!(within.get() && !direct.get());
        assert_eq!(send(&mut ui, 0, b), 1);
        assert!(within.get() && !direct.get());
        shown.set(false);
        assert_eq!(enter(&mut ui), 1);
        assert!(!within.get() && !hover.get());
        shown.set(true);
        assert!(!within.get() && !hover.get());
        assert_eq!(enter(&mut ui), 1);
        assert!(hover.get());
    }

    #[test]
    fn scroll_into_view_coalesces_by_nearest_scroll_without_focus() {
        let mut ui = app();
        let outer = ui.scroll(Style::default(), |ui| {
            ui.button("First", || {}).scroll_into_view();
            let last = ui.button("Last", || {});
            last.style(|| style! { enabled: false });
            last.scroll_into_view();
            ui.scroll(Style::default(), |ui| {
                ui.text(|| "Nested".into()).scroll_into_view();
            });
            ui.virtual_list(
                Style::default(),
                VirtualOptions::default(),
                VirtualSource::signal(signal(vec![1usize]), |value| *value),
                |ui, _| {
                    ui.button("Virtual", || {}).scroll_into_view();
                },
            );
        });
        ui.button("Outside", || {}).scroll_into_view();
        let nodes = ui.inspect();
        let id = |name| nodes.iter().find(|n| n.text == name).unwrap().id;
        let nested = nodes
            .iter()
            .find(|n| n.kind == 6 && n.id != outer.id)
            .unwrap()
            .id;
        let requests = drain(&mut ui)
            .into_iter()
            .filter(|c| matches!(c.0, 13 | 64))
            .collect::<Vec<_>>();
        assert_eq!(
            requests,
            [(64, id("Last"), outer.id), (64, id("Nested"), nested)]
        );
        assert!(!drain(&mut ui).iter().any(|c| c.0 == 64));
    }

    #[test]
    fn scroll_into_view_expires_on_hide_removal_or_close() {
        let mut ui = app();
        let mounted = signal(true);
        let shown = signal(true);
        let read = mounted.clone();
        let visible = shown.clone();
        ui.scroll(Style::default(), |ui| {
            let group = ui.show_when(
                move || read.get(),
                |ui| {
                    ui.button("Row", || {});
                },
            );
            group.visible(move || visible.get());
        });
        let row = |ui: &Ui| {
            from_id(
                ui,
                ui.inspect().iter().find(|n| n.text == "Row").unwrap().id,
            )
        };
        let original = row(&ui);
        drain(&mut ui);
        original.scroll_into_view();
        shown.set(false);
        original.scroll_into_view();
        shown.set(true);
        assert!(!drain(&mut ui).iter().any(|c| c.0 == 64));
        original.scroll_into_view();
        mounted.set(false);
        mounted.set(true);
        original.scroll_into_view();
        assert!(!drain(&mut ui).iter().any(|c| c.0 == 64));
        let replacement = row(&ui);
        replacement.scroll_into_view();
        assert_eq!(unsafe { eidos_ui_lifecycle(&mut ui, 5) }, 1);
        replacement.scroll_into_view();
        assert!(!drain(&mut ui).iter().any(|c| c.0 == 64));
    }

    #[test]
    fn selection_expires_on_hide_unmount_or_close() {
        let mut ui = app();
        let mounted = signal(true);
        let shown = signal(true);
        let read = mounted.clone();
        let visible = shown.clone();
        ui.show_when(
            move || read.get(),
            move |ui| {
                let field = ui.input("Name", signal(String::new()));
                let visible = visible.clone();
                field.visible(move || visible.get());
            },
        );
        let field = from_id(
            &ui,
            ui.inspect()
                .into_iter()
                .find(|n| n.label == "Name")
                .unwrap()
                .id,
        );
        drain(&mut ui);
        field.focus_and_select_all();
        shown.set(false);
        shown.set(true);
        assert!(!drain(&mut ui).iter().any(|c| c.0 == 13));
        field.focus_and_select_all();
        mounted.set(false);
        mounted.set(true);
        field.focus_and_select_all();
        assert!(!drain(&mut ui).iter().any(|c| c.0 == 13));
        let replacement = from_id(
            &ui,
            ui.inspect()
                .into_iter()
                .find(|n| n.label == "Name")
                .unwrap()
                .id,
        );
        replacement.focus_and_select_all();
        assert_eq!(unsafe { eidos_ui_lifecycle(&mut ui, 5) }, 1);
        replacement.focus_and_select_all();
        assert!(!drain(&mut ui).iter().any(|c| c.0 == 13));
    }

    #[test]
    fn reveal_and_reselect_resolves_after_snapshot_and_stays_local() {
        let mut ui = app();
        let mut other = app();
        let shown = signal(false);
        let field = ui.search_field("Search", signal("日本語".to_owned()));
        let id = field.id;
        let show = shown.clone();
        field.visible(move || show.get());
        let focused = field.focused();
        ui.on_snapshot(move |_| {
            shown.set(true);
            field.focus_and_select_all();
            Ok(())
        });
        let peer = other.input("Other", signal(String::new()));
        drain(&mut other);
        drain(&mut ui);
        let reveal = |ui: &mut Ui| {
            assert_eq!(unsafe { eidos_ui_snapshot(ui, Bytes::of("open")) }, 1);
            drain(ui)
        };
        assert_eq!(reveal(&mut ui), [(36, id, 3), (13, id, 1)]);
        assert_eq!(send(&mut ui, id, 0), 1);
        assert!(focused.get());
        assert_eq!(reveal(&mut ui), [(13, id, 1)]);
        assert!(drain(&mut other).is_empty());
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, id, 1, Bytes::of("未"), 1) },
            1
        );
        assert!(!reveal(&mut ui).iter().any(|c| c.0 == 13));
        peer.focus_and_select_all();
        assert_eq!(drain(&mut other), [(13, peer.id, 1)]);
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, id, 1, Bytes::of("未完"), 0) },
            1
        );
        assert!(reveal(&mut ui).contains(&(13, id, 1)));
    }

    #[test]
    fn retained_parent_clears_focus_and_preedit_and_rejects_stale_input() {
        let mut ui = app();
        let shown = signal(true);
        let mut input = None;
        let parent = ui.column(Style::default(), |ui| {
            input = Some(ui.input("Title", signal(String::new())));
        });
        let read = shown.clone();
        parent.visible(move || read.get());
        let field = input.unwrap();
        let focused = field.focused();
        field.on_committed_edit(|_| panic!("hidden edit"));
        let submitted = signal(false);
        let done = submitted.clone();
        field.on_submit(move || done.set(true));
        drain(&mut ui);
        assert_eq!(send(&mut ui, field.id, 0), 1);
        assert!(focused.get());
        let edit = |ui: &mut Ui, phase| {
            assert_eq!(
                unsafe { eidos_ui_event(ui, field.id, 1, Bytes::of("あ"), phase) },
                1
            )
        };
        edit(&mut ui, 1);
        drain(&mut ui);
        shown.set(false);
        edit(&mut ui, 0);
        field.focus_and_select_all();
        assert!(!focused.get());
        assert_eq!(drain(&mut ui), [(36, parent.id, 3)]);
        shown.set(true);
        field.focus_and_select_all();
        assert_eq!(drain(&mut ui), [(36, parent.id, 3), (13, field.id, 1)]);
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, field.id, 3, Bytes::of(""), 0) },
            1
        );
        assert!(submitted.get());
        parent.style(|| style! { enabled:false });
        field.focus_and_select_all();
        assert!(!drain(&mut ui).iter().any(|c| c.0 == 13));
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

#[cfg(test)]
mod picker_tests {
    use super::*;

    #[test]
    fn grid_navigation_preserves_selection_and_scoped_dialog_targets() {
        let mut ui = Ui::new("Picker", "dev.eidos.picker", 300., 160.);
        let selected = signal(false);
        let read = selected.clone();
        let mut buttons = Vec::new();
        let grid = ui.grid(Style::default(), |ui| {
            buttons.push(ui.selectable_row(
                "Sun",
                move || read.get(),
                || {},
                |ui| {
                    ui.icon(Icon::Back);
                },
            ));
            buttons.push(ui.button("Cancel", || {}));
        });
        grid.icon_grid_navigation(2);
        grid.dialog_keys(&buttons[0], &buttons[1]);
        selected.set(true);
        {
            let inner = ui.inner.borrow();
            let mut keys = inner.pending.iter().filter(|c| matches!(c.op, 76 | 77));
            let nav = keys.next().unwrap();
            assert_eq!((nav.op, nav.id, nav.index), (76, grid.id, 2));
            let dialog = keys.next().unwrap();
            assert_eq!(
                (dialog.op, dialog.id, dialog.index, dialog.kind),
                (77, grid.id, buttons[0].id, buttons[1].id)
            );
            assert!(keys.next().is_none());
            assert!(inner
                .pending
                .iter()
                .any(|c| c.op == 35 && c.id == buttons[0].id && c.checked));
        }
        remove_nodes(&ui.inner, buttons[1].id);
        ui.inner.borrow_mut().pending.clear();
        grid.dialog_keys(&buttons[0], &buttons[1]);
        close(&ui.inner);
        grid.icon_grid_navigation(1);
        grid.dialog_keys(&buttons[0], &buttons[0]);
        assert!(ui.inner.borrow().pending.is_empty());
    }

    #[test]
    fn rejects_invalid_keyboard_scopes_before_encoding() {
        use std::panic::{catch_unwind, AssertUnwindSafe};
        let mut ui = Ui::new("Picker", "dev.eidos.picker", 300., 160.);
        let mut peer = Ui::new("Peer", "dev.eidos.peer", 300., 160.);
        let mut items = Vec::new();
        let grid = ui.grid(Style::default(), |ui| {
            items.push(ui.button("OK", || {}));
            items.push(ui.text(|| "Title".into()));
        });
        let outside = ui.button("Outside", || {});
        let foreign = peer.button("Peer", || {});
        ui.inner.borrow_mut().pending.clear();
        for target in [&items[1], &outside, &foreign] {
            assert!(
                catch_unwind(AssertUnwindSafe(|| grid.dialog_keys(&items[0], target))).is_err()
            );
        }
        for columns in [0, 1] {
            assert!(catch_unwind(AssertUnwindSafe(|| grid.icon_grid_navigation(columns))).is_err());
        }
        assert!(catch_unwind(AssertUnwindSafe(|| outside.icon_grid_navigation(1))).is_err());
        assert!(ui.inner.borrow().pending.is_empty());
    }
}
