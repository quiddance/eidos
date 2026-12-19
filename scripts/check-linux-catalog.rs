use eidos::*;

fn app() -> Ui {
    let mut ui = Ui::new("Catalog", "dev.eidos.catalogcheck", 520., 900.);
    let radio = signal(1);
    let checks = signal(vec![1]);
    ui.radio_group("Mode", [(1, "One"), (2, "Two")], radio.clone());
    ui.checkbox_group("tools", [(1, "Pen"), (2, "Brush")], checks.clone());
    ui.text(move || format!("Mode {} tools {}", radio.get(), checks.with(Vec::len)));
    ui.password_field("Password", signal(String::new()));
    let tags = signal(Vec::new());
    ui.tag_input("Labels", tags.clone());
    ui.text(move || format!("Tags {}", tags.with(Vec::len)));
    let step = signal(0);
    ui.progress_steps(ProgressSteps::new(["Review", "Send"], step.clone()));
    ui.button("Advance", move || step.update(|n| *n += 1));
    let active = signal(false);
    let visited = signal(false);
    let saved = signal(false);
    let write = saved.clone();
    ui.button_group(|ui| {
        ui.toggle_button("Bold", active.clone());
        ui.link("Help", visited.clone(), || {});
    });
    ui.split_button(
        "Save",
        move || write.set(true),
        "More",
        || {
            vec![MenuItem::Action {
                key: 1,
                label: "Copy".into(),
                enabled: true,
                checked: None,
            }]
        },
        |_| {},
    );
    ui.text(move || format!("Actions {} {} {}", active.get(), visited.get(), saved.get()));
    let state = signal(AsyncView::Loading);
    let fail = state.clone();
    ui.button("Fail", move || fail.set(AsyncView::Error("Offline")));
    ui.async_view(
        "Loading",
        state.clone(),
        |ui, data: Signal<&str>| {
            ui.text(move || data.get().into());
        },
        |ui| {
            ui.text(|| "Empty".into());
        },
        |ui, error| {
            ui.text(move || error.get().into());
        },
        move || state.set(AsyncView::Success("Recovered")),
    );
    ui
}
eidos::app!(app);
