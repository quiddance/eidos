use super::*;
use WindowsSuggestionEvent::{Chosen, OpenChanged, Submitted};

fn model() -> WindowsSuggestions {
    WindowsSuggestions {
        items: vec![
            Choice {
                key: "alpha".into(),
                label: "京都".into(),
            },
            Choice {
                key: "beta".into(),
                label: "京都".into(),
            },
        ],
        empty_label: Some("空".into()),
        open: true,
    }
}

fn packet(revision: u64, index: u32) -> Vec<u8> {
    let mut bytes = revision.to_le_bytes().to_vec();
    bytes.extend(index.to_le_bytes());
    bytes
}

fn send(ui: &mut Ui, id: u32, kind: u32, payload: &[u8], checked: u8) -> i32 {
    let bytes = Bytes {
        data: payload.as_ptr(),
        len: payload.len(),
    };
    unsafe { eidos_ui_event(ui, id, kind, bytes, checked) }
}

fn updates(ui: &mut Ui, id: u32) -> Vec<(u8, Vec<u8>)> {
    let mut batch = Commands::default();
    assert_eq!(unsafe { eidos_ui_updates(ui, &mut batch) }, 1);
    unsafe { std::slice::from_raw_parts(batch.data, batch.len) }
        .iter()
        .filter(|command| command.op == 56 && command.id == id)
        .map(|command| {
            let text = unsafe { std::slice::from_raw_parts(command.text.data, command.text.len) };
            (command.checked, text.to_vec())
        })
        .collect()
}

#[test]
fn wire_labels_and_revisions_track_the_domain_including_keys() {
    let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
    let field = ui.search_field("Search", signal(String::new()));
    let state = signal(model());
    let read = state.clone();
    let events = Rc::new(RefCell::new(Vec::new()));
    let log = events.clone();
    field.windows_suggestions(move || read.get(), move |e| log.borrow_mut().push(e));

    // Equal labels must resolve to distinct application keys. Only labels cross the ABI.
    let mut expected = packet(1, 2);
    for label in ["空", "京都", "京都"] {
        expected.extend((label.len() as u32).to_le_bytes());
        expected.extend(label.as_bytes());
    }
    assert_eq!(updates(&mut ui, field.id), [(1, expected.clone())]);
    assert_eq!(send(&mut ui, field.id, 10, &packet(1, 0), 0), 1);
    state.update(|s| s.open = false);
    assert_eq!(updates(&mut ui, field.id), [(0, expected.clone())]);
    for kind in [8, 9] {
        assert_eq!(send(&mut ui, field.id, kind, &packet(1, 0), 0), 1);
    }
    assert_eq!(send(&mut ui, field.id, 10, &packet(1, 1), 0), 1);
    state.update(|s| s.open = true);
    assert_eq!(updates(&mut ui, field.id), [(1, expected.clone())]);
    assert_eq!(events.take(), [OpenChanged(false), OpenChanged(true)]);

    state.update(|s| s.items.reverse());
    expected[..8].copy_from_slice(&2u64.to_le_bytes());
    assert_eq!(updates(&mut ui, field.id), [(1, expected.clone())]);
    for kind in [8, 9, 10] {
        assert_eq!(send(&mut ui, field.id, kind, &packet(1, 0), 0), 1);
    }
    assert!(events.borrow().is_empty());
    assert_eq!(send(&mut ui, field.id, 8, &packet(2, 0), 0), 1);
    assert_eq!(events.take(), [Chosen("beta".into())]);

    state.update(|s| s.items.reverse());
    expected[..8].copy_from_slice(&3u64.to_le_bytes());
    assert_eq!(updates(&mut ui, field.id), [(1, expected)]);
    // Restoring the original order must not revive a queued event.
    assert_eq!(send(&mut ui, field.id, 9, &packet(1, 0), 0), 1);
    assert!(events.borrow().is_empty());
    state.update(|s| s.items.clear());
    let mut empty = packet(4, 0);
    empty.extend(3u32.to_le_bytes());
    empty.extend("空".as_bytes());
    assert_eq!(updates(&mut ui, field.id), [(1, empty)]);
    for kind in [8, 9] {
        assert_eq!(send(&mut ui, field.id, kind, &packet(4, 0), 0), 0);
    }
    assert!(events.borrow().is_empty());
    state.update(|s| s.empty_label = None);
    let mut none = packet(5, 0);
    none.extend(0u32.to_le_bytes());
    assert_eq!(updates(&mut ui, field.id), [(1, none)]);
}

#[test]
fn suggestions_are_separate_from_committed_edits_and_bare_submits() {
    let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
    let query = signal("k".to_owned());
    let field = ui.search_field("Search", query.clone());
    let edits = Rc::new(RefCell::new(Vec::new()));
    let log = edits.clone();
    field.on_committed_edit(move |text| log.borrow_mut().push(text));
    let bare = Rc::new(Cell::new(0));
    let count = bare.clone();
    field.on_submit(move || count.set(count.get() + 1));
    let events = Rc::new(RefCell::new(Vec::new()));
    let log = events.clone();
    field.windows_suggestions(model, move |event| log.borrow_mut().push(event));
    let id = field.id;
    assert_eq!(updates(&mut ui, id).len(), 1);
    assert_eq!(send(&mut ui, id, 1, "き".as_bytes(), 1), 1);
    for kind in [8, 9] {
        assert_eq!(send(&mut ui, id, kind, &packet(1, 1), 0), 1);
    }
    assert!(events.borrow().is_empty());
    assert_eq!(query.get(), "き");
    assert_eq!(send(&mut ui, id, 1, "京".as_bytes(), 2), 1);
    assert_eq!(send(&mut ui, id, 8, &packet(1, 1), 0), 1);
    assert_eq!(send(&mut ui, id, 9, &packet(1, 1), 0), 1);
    assert_eq!(
        events.take(),
        [Chosen("beta".into()), Submitted("beta".into())]
    );
    assert_eq!(bare.get(), 0);
    assert_eq!(send(&mut ui, id, 3, &[], 0), 1);
    assert_eq!(bare.get(), 1);
    assert!(events.borrow().is_empty());
    assert_eq!(edits.take(), ["京"]);
    assert_eq!(query.get(), "京");
}

#[test]
fn invalid_and_unmounted_events_do_not_reach_handlers() {
    let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
    let visible = signal(true);
    let show = visible.clone();
    let state = signal(model());
    let read = state.clone();
    let events = Rc::new(RefCell::new(Vec::new()));
    let log = events.clone();
    let id = Rc::new(Cell::new(0));
    let current = id.clone();
    ui.show_when(
        move || show.get(),
        move |ui| {
            let field = ui.search_field("Search", signal(String::new()));
            current.set(field.id);
            let read = read.clone();
            let log = log.clone();
            field.windows_suggestions(move || read.get(), move |e| log.borrow_mut().push(e));
        },
    );
    let first = id.get();
    assert_eq!(updates(&mut ui, first).len(), 1);
    for kind in [8, 9, 10] {
        assert_eq!(send(&mut ui, first, kind, &[0; 11], 0), 0);
        assert_eq!(send(&mut ui, first, kind, &packet(1, 0), 1), 0);
        assert_eq!(send(&mut ui, first, kind, &packet(1, 2), 0), 0);
    }
    visible.set(false);
    state.update(|s| s.items.clear());
    assert!(updates(&mut ui, first).is_empty());
    visible.set(true);
    assert_ne!(id.get(), first);
    for kind in [8, 9, 10] {
        assert_eq!(send(&mut ui, first, kind, &packet(1, 0), 0), 1);
    }
    assert!(events.borrow().is_empty());
}

#[test]
#[should_panic(expected = "requires ui.search_field")]
fn ordinary_input_cannot_register_suggestions() {
    let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
    ui.input("Query", signal(String::new()))
        .windows_suggestions(model, |_| {});
}

#[test]
fn reject_ambiguous_keys_invalid_labels_and_excessive_payloads() {
    let mut state = model();
    assert!(state.validate().is_ok());
    state.items[1].key = "alpha".into();
    assert!(state.validate().is_err());
    state.items[1].key = "beta".into();
    state.empty_label = Some("no\0results".into());
    assert!(state.validate().is_err());
    state.empty_label = None;
    state.items = (0..256)
        .map(|i| Choice {
            key: i.to_string(),
            label: "a".repeat(4096),
        })
        .collect();
    assert!(state.validate().is_err());
    state.items.pop();
    assert!(state.validate().is_ok());
}

#[test]
fn reordered_items_reject_stale_events_before_effects_run() {
    let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
    let field = ui.search_field("Search", signal(String::new()));
    let state = signal(model());
    let read = state.clone();
    let events = Rc::new(RefCell::new(Vec::new()));
    let log = events.clone();
    field.windows_suggestions(move || read.get(), move |e| log.borrow_mut().push(e));
    assert_eq!(updates(&mut ui, field.id).len(), 1);
    batch(|| {
        state.update(|s| s.items.reverse());
        // The domain changed before the effect published the next revision.
        assert_eq!(send(&mut ui, field.id, 9, &packet(1, 0), 0), 1);
        assert!(events.borrow().is_empty());
    });
    assert_eq!(updates(&mut ui, field.id).len(), 1);
    assert_eq!(send(&mut ui, field.id, 9, &packet(2, 0), 0), 1);
    assert_eq!(events.take(), [Submitted("beta".into())]);
}

#[test]
fn composition_blocks_submit_even_without_a_committed_edit_observer() {
    let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
    let field = ui.search_field("Search", signal(String::new()));
    let bare = Rc::new(Cell::new(0));
    let count = bare.clone();
    field.on_submit(move || count.set(count.get() + 1));
    field.windows_suggestions(model, |_| panic!("unexpected suggestion event"));
    assert_eq!(send(&mut ui, field.id, 1, "き".as_bytes(), 1), 1);
    assert_eq!(send(&mut ui, field.id, 3, &[], 0), 1);
    assert_eq!(bare.get(), 0);
    assert_eq!(send(&mut ui, field.id, 1, "京".as_bytes(), 0), 1);
    assert_eq!(send(&mut ui, field.id, 3, &[], 0), 1);
    assert_eq!(bare.get(), 1);
}

#[test]
fn disabled_search_cannot_accept_a_queued_choice() {
    let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
    let field = ui.search_field("Search", signal(String::new()));
    let enabled = signal(true);
    let read = enabled.clone();
    field.style(move || style! {enabled:read.get()});
    field.windows_suggestions(model, |_| panic!("disabled search received an event"));
    assert_eq!(updates(&mut ui, field.id).len(), 1);
    enabled.set(false);
    for kind in [8, 9, 10] {
        assert_eq!(send(&mut ui, field.id, kind, &packet(1, 0), 0), 1);
    }
}

#[test]
fn search_presentation_defaults_and_retained_updates() {
    let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
    let field = ui.search_field("Search", signal(String::new()));
    updates(&mut ui, field.id);
    assert!(!ui
        .inner
        .borrow()
        .outgoing
        .iter()
        .any(|c| matches!(c.op, 57 | 58)));
    assert_eq!(
        unsafe {
            eidos_ui_layout(
                &mut ui,
                400.,
                300.,
                None,
                std::ptr::null_mut(),
                &mut Frames::default(),
            )
        },
        1
    );
    let dirty = || {
        let inner = ui.inner.borrow();
        inner.tree.dirty(inner.nodes[&field.id].layout).unwrap()
    };
    assert!(!dirty());
    field.windows_max_suggestion_list_height(123.25);
    assert!(!dirty());
    let family = "ms-appx:///Icons.ttf#Icônes";
    field.windows_query_icon(family, '🔎', 13.5);
    assert!(dirty());
    updates(&mut ui, field.id);
    let inner = ui.inner.borrow();
    assert_eq!(inner.outgoing.len(), 2);
    let height = inner.outgoing[0].view();
    assert_eq!(
        (height.id, height.kind, height.op, height.index),
        (field.id, SEARCH_FIELD, 58, 123.25f32.to_bits())
    );
    assert_eq!((height.text.len, height.label.len), (0, 0));
    let icon = inner.outgoing[1].view();
    assert_eq!(
        (icon.id, icon.kind, icon.op, icon.index),
        (field.id, SEARCH_FIELD, 57, 13.5f32.to_bits())
    );
    // The outgoing batch owns both buffers.
    unsafe {
        assert_eq!(
            std::slice::from_raw_parts(icon.text.data, icon.text.len),
            family.as_bytes()
        );
        assert_eq!(
            std::slice::from_raw_parts(icon.label.data, icon.label.len),
            "🔎".as_bytes()
        );
    }
}

#[test]
fn search_presentation_rejects_invalid_parameters_and_non_search_targets() {
    fn rejects(search: bool, apply: impl FnOnce(&Element) + std::panic::UnwindSafe) {
        assert!(std::panic::catch_unwind(|| {
            let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
            let target = if search {
                ui.search_field("Search", signal(String::new()))
            } else {
                ui.input("Input", signal(String::new()))
            };
            apply(&target);
        })
        .is_err());
    }
    for size in [0., -1., f32::NAN, f32::INFINITY, f32::NEG_INFINITY] {
        rejects(true, |f| f.windows_query_icon("Icons", 'x', size));
        rejects(true, |f| f.windows_max_suggestion_list_height(size));
    }
    for family in ["", "  ", "x\0", "I\ncons", &"é".repeat(2049)] {
        rejects(true, |f| f.windows_query_icon(family, 'x', 12.));
    }
    for glyph in ['\0', ' ', '\u{2003}', '\u{7f}'] {
        rejects(true, |f| f.windows_query_icon("Icons", glyph, 12.));
    }
    rejects(false, |f| f.windows_query_icon("Icons", 'x', 12.));
    rejects(false, |f| f.windows_max_suggestion_list_height(120.));
}

#[test]
fn shared_suggestions_gate_escape_by_binding_revision_and_composition() {
    use SearchSuggestionEvent as Event;
    let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
    let query = signal(String::new());
    let field = ui.search_field("Search", query.clone());
    let id = field.id;
    let commits = Rc::new(RefCell::new(Vec::new()));
    let committed = commits.clone();
    field.on_committed_edit(move |text| committed.borrow_mut().push(text));
    let state: Signal<SearchSuggestions> = signal(model());
    let read = state.clone();
    let events = Rc::new(RefCell::new(Vec::new()));
    let log = events.clone();
    field.search_suggestions(move || read.get(), move |e| log.borrow_mut().push(e));
    assert_eq!(updates(&mut ui, id).len(), 1);
    for kind in [8, 9, 10, 11] {
        assert_eq!(send(&mut ui, id, kind, &packet(1, 0), 0), 1);
    }
    assert_eq!(
        events.take(),
        [
            Event::Chosen("alpha".into()),
            Event::Submitted("alpha".into()),
            Event::OpenChanged(false),
            Event::Escape,
        ]
    );
    assert_eq!(query.get(), "");
    state.update(|s| {
        s.open = false;
        s.items.clear();
    });
    assert_eq!(updates(&mut ui, id)[0].0, 0);
    assert_eq!(send(&mut ui, id, 11, &packet(1, 0), 0), 1);
    assert_eq!(send(&mut ui, id, 11, &packet(2, 1), 0), 0);
    assert_eq!(send(&mut ui, id, 1, "き".as_bytes(), 1), 1);
    assert_eq!(send(&mut ui, id, 11, &packet(2, 0), 0), 1);
    assert!(events.borrow().is_empty());
    assert!(commits.borrow().is_empty());
    assert_eq!(send(&mut ui, id, 1, "京".as_bytes(), 0), 1);
    assert_eq!(commits.take(), ["京"]);
    assert_eq!(send(&mut ui, id, 11, &packet(2, 0), 0), 1);
    assert_eq!(events.take(), [Event::Escape]);
    assert_eq!(query.get(), "京");

    let legacy = ui.search_field("Legacy", signal(String::new()));
    legacy.windows_suggestions(model, |_| panic!("unexpected legacy event"));
    assert_eq!(send(&mut ui, legacy.id, 11, &packet(1, 0), 0), 0);
}

#[test]
fn shared_escape_retires_only_the_current_search_and_leaves_the_query_alone() {
    let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
    let visible = signal(false);
    let show = visible.clone();
    let retire = visible.clone();
    let query = signal("typed".to_string());
    let read = query.clone();
    let id = Rc::new(Cell::new(0));
    let current = id.clone();
    ui.show_when(
        move || show.get(),
        move |ui| {
            let field = ui.search_field("Search", read.clone());
            current.set(field.id);
            let retire = retire.clone();
            field.search_suggestions(model, move |event| match event {
                SearchSuggestionEvent::Escape => retire.set(false),
                _ => panic!("unexpected stale action"),
            });
        },
    );
    assert_eq!(id.get(), 0);
    visible.set(true);
    let first = id.get();
    assert_eq!(updates(&mut ui, first).len(), 1);
    assert_eq!(send(&mut ui, first, 11, &packet(1, 0), 0), 1);
    assert!(!visible.get());
    assert!(!ui.inner.borrow().nodes.contains_key(&first));
    visible.set(true);
    assert_ne!(id.get(), first);
    for kind in [8, 9, 10, 11] {
        assert_eq!(send(&mut ui, first, kind, &packet(1, 0), 0), 1);
    }
    assert!(visible.get());
    assert_eq!(query.get(), "typed");
}
