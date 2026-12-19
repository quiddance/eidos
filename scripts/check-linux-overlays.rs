//! Link this staticlib with the GTK overlay interaction fixture.
use eidos::*;
fn app() -> Ui {
    let mut ui = Ui::new("Overlays", "dev.eidos.overlays", 420., 520.);
    let open = signal(false);
    let show = open.clone();
    let anchor = ui.button("Open", move || show.set(true));
    ui.dialog(
        Overlay::new("Settings").opener(&anchor),
        open.clone(),
        move |ui| {
            let close = open.clone();
            ui.button("Done", move || close.set(false));
        },
    );
    let items = || {
        vec![MenuItem::Action {
            key: 1,
            label: "Save".into(),
            enabled: true,
            checked: None,
        }]
    };
    ui.context_menu(&anchor, items, |_| {});
    ui.dropdown("Actions", items, |_| {});
    let preview = signal(false);
    let show = preview.clone();
    let source = ui.button("Preview", move || show.set(true));
    ui.popover(&source, "Preview", preview, |ui| {
        ui.text(|| "Details".into());
    });
    let sheet = signal(false);
    let show = sheet.clone();
    ui.button("Sheet", move || show.set(true));
    ui.sheet("Sheet", sheet, |ui| {
        ui.text(|| "Document".into());
    });
    let toast = signal(false);
    let show = toast.clone();
    ui.button("Toast", move || show.set(true));
    ui.toast(
        Toast::new("Saved").duration(std::time::Duration::from_millis(250)),
        toast,
    );
    ui
}
eidos::app!(app);
