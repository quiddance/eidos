//! Opt-in observation of native input sessions, independent of the draft text.
use super::*;

impl Element {
    /// True while a plain input or search field has uncommitted IME text.
    /// Bind this once and check it in both the presentation and action.
    pub fn is_composing(&self) -> Memo<bool> {
        let observed = self.inner.upgrade().and_then(|inner| {
            let mut inner = inner.borrow_mut();
            let id = self.id;
            if inner.dispatcher.is_closing() {
                return None;
            }
            assert!(
                matches!(inner.nodes.get(&id)?.kind, 4 | SEARCH_FIELD),
                "expected ui.input or ui.search_field"
            );
            if let Some(existing) = inner.composition.get(&id) {
                return Some(existing.clone());
            }
            let state = signal(inner.focus.composing.contains(&id));
            inner.composition.insert(id, state.clone());
            inner.pending.push(OwnedCommand {
                op: 75,
                id,
                ..Default::default()
            });
            Some(state)
        });
        memo(move || observed.as_ref().is_some_and(Signal::get))
    }
}

fn clear(inner: &mut Inner, id: u32) {
    inner.focus.composing.remove(&id);
    if let Some(ControlBinding::Input {
        committed: Some(edit),
        ..
    }) = inner.nodes.get(&id).and_then(|n| n.binding.as_ref())
    {
        edit.borrow_mut().before = None;
    }
}

// Native composition can start before the first changed character. GTK also
// maintains a separate preedit string that never enters the bound draft.
pub(super) fn event(ui: &Ui, id: u32, text: Bytes, checked: u8) -> Result<(), String> {
    if text.len != 0 || checked > 1 {
        return Err("invalid composition event".into());
    }
    let mut inner = ui.inner.borrow_mut();
    let Some(state) = inner.composition.get(&id).cloned() else {
        return Ok(());
    };
    if !interactions::enabled(&inner, id) {
        return Ok(());
    }
    if checked == 1 {
        inner.focus.composing.insert(id);
        inner.focus.selection = None;
        if let Some(ControlBinding::Input {
            committed: Some(edit),
            value,
            ..
        }) = inner.nodes[&id].binding.as_ref()
        {
            edit.borrow_mut()
                .before
                .get_or_insert_with(|| untrack(|| value.get()));
        }
    } else {
        clear(&mut inner, id);
    }
    drop(inner);
    state.set(checked == 1);
    Ok(())
}

pub(super) fn cancel_blocked(inner: &mut Inner) -> Vec<(Signal<bool>, bool)> {
    let blocked: Vec<_> = inner
        .composition
        .iter()
        .filter(|(id, state)| untrack(|| state.get()) && !interactions::enabled(inner, **id))
        .map(|(&id, state)| (id, state.clone()))
        .collect();
    blocked
        .into_iter()
        .map(|(id, state)| {
            clear(inner, id);
            (state, false)
        })
        .collect()
}

pub(super) fn close(inner: &Rc<RefCell<Inner>>) {
    let states = std::mem::take(&mut inner.borrow_mut().composition);
    batch(|| {
        for state in states.into_values() {
            state.set(false);
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;
    fn event(ui: &mut Ui, id: u32, kind: u32, text: &str, phase: u8) {
        assert_eq!(
            unsafe { eidos_ui_event(ui, id, kind, Bytes::of(text), phase) },
            1
        );
    }
    #[test]
    fn composition_gates_a_valid_draft_until_final_text_even_when_unchanged() {
        for search in [false, true] {
            let mut ui = Ui::new("Form", "dev.eidos.form", 300., 160.);
            let value = signal("ready".to_owned());
            let field = if search {
                ui.search_field("Query", value.clone())
            } else {
                ui.input("Query", value.clone())
            };
            let composing = field.is_composing();
            let duplicate = field.is_composing();
            let peer = ui.input("Peer", signal(String::new())).is_composing();
            let commits = signal(Vec::new());
            let edits = commits.clone();
            field.on_committed_edit(move |text| edits.update(|v| v.push(text)));
            let submits = signal(0);
            let count = submits.clone();
            field.on_submit(move || count.update(|v| *v += 1));
            let id = field.id;
            assert_eq!(
                ui.inner
                    .borrow()
                    .pending
                    .iter()
                    .filter(|c| c.op == 75 && c.id == id)
                    .count(),
                1
            );
            event(&mut ui, id, 14, "", 1);
            assert!(composing.get() && duplicate.get() && !peer.get());
            event(&mut ui, id, 3, "", 0);
            assert_eq!(submits.get(), 0);
            event(&mut ui, id, 1, "ready", 2);
            assert!(!composing.get() && commits.get().is_empty());
            event(&mut ui, id, 1, "に", 1);
            assert!(composing.get());
            value.set("snapshot".into());
            assert!(composing.get() && commits.get().is_empty());
            event(&mut ui, id, 1, "日本", 2);
            event(&mut ui, id, 1, "日本", 0);
            event(&mut ui, id, 1, "late", 2);
            assert!(!composing.get());
            assert_eq!(value.get(), "日本");
            assert_eq!(commits.get(), ["日本"]);
            event(&mut ui, id, 14, "", 1);
            event(&mut ui, id, 14, "", 0);
            assert!(!composing.get());
            event(&mut ui, id, 3, "", 0);
            assert_eq!(submits.get(), 1);
        }
    }

    #[test]
    fn composition_ends_on_hide_disable_and_close_without_callback() {
        let mut ui = Ui::new("Form", "dev.eidos.form", 300., 160.);
        let value = signal(String::new());
        let field = ui.input("Title", value.clone());
        let composing = field.is_composing();
        let enabled = signal(true);
        let read = enabled.clone();
        field.style(move || style! {enabled:read.get()});
        let visible = signal(true);
        let read = visible.clone();
        field.visible(move || read.get());
        event(&mut ui, field.id, 1, "語", 1);
        event(&mut ui, field.id, 1, "final", 2);
        assert_eq!(value.get(), "final");
        for state in [visible, enabled] {
            event(&mut ui, field.id, 14, "", 1);
            assert!(composing.get());
            state.set(false);
            assert!(!composing.get());
            event(&mut ui, field.id, 14, "", 1);
            state.set(true);
            event(&mut ui, field.id, 1, "stale", 2);
            assert!(!composing.get());
            assert_eq!(value.get(), "final");
        }
        event(&mut ui, field.id, 14, "", 1);
        focus::close(&ui.inner);
        assert!(!composing.get());
    }
}
