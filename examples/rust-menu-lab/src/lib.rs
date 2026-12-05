use eidos::{signal, style, MenuItem, Signal, Ui};
#[derive(Clone, PartialEq, Eq)]
enum Action {
    Count,
    Check,
    Extra,
}
fn items(
    enabled: &Signal<bool>,
    checked: &Signal<bool>,
    extra: &Signal<bool>,
) -> Vec<MenuItem<Action>> {
    let mut result = vec![
        MenuItem::Action {
            key: Action::Count,
            label: "Count action".into(),
            enabled: enabled.get(),
            checked: None,
        },
        MenuItem::Separator,
        MenuItem::Submenu {
            label: "Options".into(),
            items: vec![MenuItem::Action {
                key: Action::Check,
                label: "Checked option".into(),
                enabled: true,
                checked: Some(checked.get()),
            }],
        },
    ];
    if extra.get() {
        result.push(MenuItem::Submenu {
            label: "More actions".into(),
            items: vec![MenuItem::Action {
                key: Action::Extra,
                label: "Count extra action".into(),
                enabled: true,
                checked: None,
            }],
        });
    }
    result
}
fn app() -> Ui {
    let mut app = Ui::new("Eidos Menu Lab", "dev.eidos.menulab", 560., 720.);
    let enabled = signal(true);
    let checked = signal(false);
    let extra = signal(false);
    let count = signal(0);
    let status = signal("Ready".to_owned());
    let read_enabled = enabled.clone();
    let read_checked = checked.clone();
    let read_extra = extra.clone();
    let output_count = count.clone();
    let output_checked = checked.clone();
    let menu = app.menu(
        move || items(&read_enabled, &read_checked, &read_extra),
        move |action| match action {
            Action::Count | Action::Extra => output_count.update(|value| *value += 1),
            Action::Check => output_checked.update(|value| *value = !*value),
        },
    );
    let read_enabled = enabled.clone();
    let read_checked = checked.clone();
    let read_extra = extra.clone();
    let output_count = count.clone();
    let output_checked = checked.clone();
    let bar = app.menu_bar(
        move || {
            vec![MenuItem::Submenu {
                label: "Actions".into(),
                items: items(&read_enabled, &read_checked, &read_extra),
            }]
        },
        move |action| match action {
            Action::Count | Action::Extra => output_count.update(|value| *value += 1),
            Action::Check => output_checked.update(|value| *value = !*value),
        },
    );
    let menu_state = menu.state();
    let bar_state = bar.state();
    let capabilities = app.capabilities();
    app.scroll(style! { grow: 1 }, |ui| {
        ui.column(style! { padding: 20, gap: 12 }, |ui| {
            ui.text(|| "Menu Lab".into())
                .style(|| style! { font_size: 24 });
            ui.toggle("Enable count action", enabled);
            ui.toggle("Checked option", checked);
            ui.toggle("Show extra submenu", extra);
            let anchor = ui.text(|| "Menu anchor".into());
            let open = menu.clone();
            let output = status.clone();
            ui.button("Show anchored menu", move || {
                output.set(match open.show(&anchor) {
                    Ok(()) => "Menu requested".into(),
                    Err(error) => error.to_string(),
                });
            });
            ui.button("Dismiss menu", move || menu.dismiss());
            ui.text(move || format!("Action count: {}", count.get()));
            ui.text(move || {
                format!(
                    "Menu: {:?}; menu bar: {:?}",
                    menu_state.get(),
                    bar_state.get()
                )
            });
            ui.text(move || format!("Capabilities: {:?}", capabilities.get()));
            ui.text(move || status.get());
        });
    });
    app
}
eidos::app!(app);
