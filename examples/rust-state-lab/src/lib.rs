use eidos::{batch, memo, on_cleanup, signal, ui, Memo, Signal, Style, Ui};
use std::{cell::Cell, rc::Rc};

#[derive(Clone)]
struct Counter {
    value: Signal<i32>,
}
impl Counter {
    fn new() -> Self {
        Self { value: signal(0) }
    }
    fn increment(&self) {
        self.value.update(|value| *value += 1);
    }
}

#[derive(Clone, PartialEq)]
struct SharedState {
    project: String,
    revisions: u32,
}

#[derive(Clone)]
struct Name {
    first: Signal<String>,
    last: Signal<String>,
    full: Memo<String>,
}
impl Name {
    fn new() -> Self {
        let first = signal("Ada".to_owned());
        let last = signal("Lovelace".to_owned());
        let f = first.clone();
        let l = last.clone();
        let full = memo(move || format!("{} {}", f.get().trim(), l.get().trim()));
        Self { first, last, full }
    }
    fn load_grace(&self) {
        batch(|| {
            self.first.set("Grace".into());
            self.last.set("Hopper".into());
        });
    }
}

fn counter_card(ui: &mut Ui, name: &'static str, counter: Counter, wide: Signal<bool>) {
    let card = ui.column(
        Style {
            gap: 6.,
            padding: 8.,
            ..Style::default()
        },
        |ui| {
            let read = counter.value.clone();
            ui.text(move || format!("{name}: {}", read.get()));
            ui.column(
                Style {
                    gap: 8.,
                    ..Style::default()
                },
                |ui| {
                    let increment = counter.clone();
                    ui.button(format!("Increment {name}"), move || increment.increment());
                    ui.button(format!("Reset {name}"), move || counter.value.set(0));
                },
            );
        },
    );
    card.style(move || Style {
        padding: if wide.get() { 16. } else { 8. },
        gap: if wide.get() { 12. } else { 6. },
        ..Style::default()
    });
}

fn counters(ui: &mut Ui) {
    let left = Counter::new();
    let right = Counter::new();
    let wide = signal(false);
    ui.toggle("Roomy counter cards", wide.clone());
    counter_card(ui, "Left", left.clone(), wide.clone());
    counter_card(ui, "Right", right.clone(), wide);
    let choose_left = signal(true);
    ui.toggle("Observe Left counter", choose_left.clone());
    let selected = memo(move || {
        if choose_left.get() {
            format!("Left = {}", left.value.get())
        } else {
            format!("Right = {}", right.value.get())
        }
    });
    ui.text(move || format!("Dynamic dependency: {}", selected.get()));
}

fn shared_model(ui: &mut Ui) {
    let state = signal(SharedState {
        project: "Native state".into(),
        revisions: 0,
    });
    let read = state.clone();
    ui.text(move || {
        read.with(|state| {
            format!(
                "Shared model: {} / revision {}",
                state.project, state.revisions
            )
        })
    });
    ui.button("Revise shared model", move || {
        state.update(|state| {
            state.revisions += 1;
            state.project = format!("Draft {}", state.revisions);
        })
    });
    let name = Name::new();
    ui.input("First name", name.first.clone());
    ui.input("Last name", name.last.clone());
    let full = name.full.clone();
    ui.text(move || format!("Batched name: {}", full.get()));
    ui.button("Load Grace Hopper in one batch", move || name.load_grace());
}

fn conditional_panel(ui: &mut Ui) {
    let visible = signal(false);
    let cleaned = signal(0usize);
    ui.toggle("Mount local panel", visible.clone());
    let read = cleaned.clone();
    ui.text(move || format!("Panel cleanups: {}", read.get()));
    ui.show_when(
        move || visible.get(),
        move |ui| {
            let cleanups = cleaned.clone();
            on_cleanup(move || cleanups.update(|count| *count += 1));
            let local = signal(0);
            let read = local.clone();
            ui.text(move || format!("Mounted local count: {}", read.get()));
            ui.button("Increment mounted panel", move || {
                local.update(|count| *count += 1)
            });
        },
    );
}

fn keyed_counters(ui: &mut Ui) {
    let rows = signal(vec![1u64, 2]);
    let next = Rc::new(Cell::new(3u64));
    ui.text(|| "Keyed counters keep local values when reordered".into());
    ui.column(
        Style {
            gap: 8.,
            ..Style::default()
        },
        |ui| {
            let items = rows.clone();
            let next = next.clone();
            ui.button("Add keyed counter", move || {
                let id = next.get();
                next.set(id + 1);
                items.update(|items| items.push(id));
            });
            let items = rows.clone();
            ui.button("Reverse keyed counters", move || {
                items.update(|items| items.reverse())
            });
        },
    );
    let items = rows.clone();
    ui.for_each_keyed(
        move || items.get(),
        |id| *id,
        move |ui, id| {
            let id = id.get();
            let local = signal(0);
            ui.column(
                Style {
                    gap: 8.,
                    ..Style::default()
                },
                |ui| {
                    let read = local.clone();
                    ui.text(move || format!("Row {id}: {}", read.get()));
                    ui.button(format!("Increment row {id}"), move || {
                        local.update(|count| *count += 1)
                    });
                    let items = rows.clone();
                    ui.button(format!("Remove row {id}"), move || {
                        items.update(|items| items.retain(|key| *key != id))
                    });
                },
            );
        },
    );
}

pub fn app() -> Ui {
    let mut ui = Ui::new("Eidos State Lab", "dev.eidos.statelab", 780., 760.);
    ui!(ui,
        column(padding: 16, gap: 12, grow: 1) {
            text(|| "Typed state, ordinary Rust composition".into());
            scroll(grow: 1, gap: 12) {
                rust {
                    counters(ui);
                    shared_model(ui);
                    conditional_panel(ui);
                    keyed_counters(ui);
                }
            }
        }
    );
    ui
}
eidos::app!(app);

#[cfg(test)]
mod tests {
    use super::*;
    use eidos::effect;
    use std::cell::RefCell;
    #[test]
    fn counters_are_independent() {
        let left = Counter::new();
        let right = Counter::new();
        left.increment();
        left.increment();
        right.increment();
        assert_eq!((left.value.get(), right.value.get()), (2, 1));
    }
    #[test]
    fn name_batch_has_no_intermediate_combination() {
        let name = Name::new();
        let full = name.full.clone();
        let seen = Rc::new(RefCell::new(Vec::new()));
        let output = seen.clone();
        let _effect = effect(move || output.borrow_mut().push(full.get()));
        name.load_grace();
        assert_eq!(*seen.borrow(), ["Ada Lovelace", "Grace Hopper"]);
    }
    #[test]
    fn factory_mounts_real_reactive_controls() {
        let app = app();
        let nodes = app.inspect();
        assert!(nodes
            .iter()
            .any(|node| node.text == "Dynamic dependency: Left = 0"));
        assert!(nodes.iter().any(|node| node.text == "Row 1: 0"));
        assert!(!nodes
            .iter()
            .any(|node| node.text.starts_with("Mounted local count:")));
    }
}

#[cfg(test)]
mod interaction_tests {
    use super::*;
    fn event(app: &mut Ui, label: &str, checked: Option<bool>) {
        let node = app
            .inspect()
            .into_iter()
            .find(|node| node.text == label)
            .expect("control exists");
        assert_eq!(
            unsafe {
                eidos::eidos_ui_event(
                    app,
                    node.id,
                    if checked.is_some() { 2 } else { 0 },
                    eidos::Bytes::default(),
                    checked.unwrap_or(false) as u8,
                )
            },
            1
        );
    }
    fn text(app: &Ui, value: &str) -> u32 {
        app.inspect()
            .into_iter()
            .find(|node| node.text == value)
            .expect(value)
            .id
    }
    #[test]
    fn keyed_state_and_conditional_cleanup_follow_native_events() {
        let mut app = app();
        event(&mut app, "Increment row 1", None);
        let row = text(&app, "Row 1: 1");
        event(&mut app, "Reverse keyed counters", None);
        assert_eq!(text(&app, "Row 1: 1"), row);
        event(&mut app, "Remove row 2", None);
        event(&mut app, "Add keyed counter", None);
        text(&app, "Row 3: 0");
        event(&mut app, "Mount local panel", Some(true));
        event(&mut app, "Increment mounted panel", None);
        text(&app, "Mounted local count: 1");
        event(&mut app, "Mount local panel", Some(false));
        text(&app, "Panel cleanups: 1");
        event(&mut app, "Mount local panel", Some(true));
        text(&app, "Mounted local count: 0");
    }
}
