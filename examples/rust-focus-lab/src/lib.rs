use eidos::{signal, style, Choice, ChoiceState, Element, SliderState, Ui};

fn focus_controls(ui: &mut Ui, target: &Element, name: &'static str) {
    let observed = target.focused();
    ui.text(move || format!("{name} focused: {}", observed.get()));
    let target = target.clone();
    ui.button(format!("Focus {}", name.to_lowercase()), move || {
        target.request_focus()
    });
}

fn app() -> Ui {
    let mut app = Ui::new("Eidos Focus Lab", "dev.eidos.focuslab", 560., 760.);
    let name = signal(String::new());
    let notes = signal(String::new());
    let enabled = signal(true);
    let visible = signal(true);
    let clicks = signal(0);
    let level = signal(SliderState {
        min: 0.,
        max: 1.,
        value: 0.5,
        step: Some(0.1),
    });
    let mode = signal(ChoiceState {
        items: vec![
            Choice {
                key: "one".into(),
                label: "One".into(),
            },
            Choice {
                key: "two".into(),
                label: "Two".into(),
            },
        ],
        selected: Some("one".into()),
    });
    app.scroll(style! { grow: 1 }, |ui| {
        ui.column(style! { padding: 20, gap: 10 }, |ui| {
            ui.text(|| "Focus Lab".into()).style(|| style! { font_size: 24 });
            ui.text(|| "Focus requests use the current active window. Native input and keyboard-navigation focus can belong to different controls.".into());
            ui.toggle("Enable name field", enabled.clone());
            let field = ui.input("Name", name.clone());
            let read = enabled.clone();
            field.style(move || style! { enabled: read.get() });
            focus_controls(ui, &field, "Name");
            let field = ui.input("Notes", notes.clone());
            focus_controls(ui, &field, "Notes");
            let output = clicks.clone();
            let action = ui.button("Count action", move || output.update(|value| *value += 1));
            focus_controls(ui, &action, "Action");
            ui.text(move || format!("Action clicks: {}", clicks.get()));
            let slider = ui.slider("Level", level.clone());
            focus_controls(ui, &slider, "Level");
            let choice = ui.choice("Mode", mode.clone());
            focus_controls(ui, &choice, "Mode");
            ui.toggle("Show conditional target", visible.clone());
            let show = visible.clone();
            ui.show_when(move || show.get(), |ui| {
                let field = ui.input("Conditional name", signal(String::new()));
                focus_controls(ui, &field, "Conditional");
            });
            let hide = visible.clone();
            ui.button("Remove conditional target", move || hide.set(false));
        });
    });
    app
}
eidos::app!(app);
