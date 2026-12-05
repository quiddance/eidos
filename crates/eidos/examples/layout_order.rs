use eidos::{signal, style, Layout, Ui};
fn app() -> Ui {
    let mut ui = Ui::new("Layout order fixture", "dev.eidos.layoutorder", 640., 480.);
    let layers = signal(vec![1u32, 2, 3]);
    let rows = layers.clone();
    ui.button("Reverse layers", move || rows.update(|rows| rows.reverse()));
    ui.row(style! {gap:8}, |ui| {
        ui.button("First ordinary", || {});
        ui.button("Second ordinary", || {});
    });
    ui.stack(style! {width:200,height:80}, |ui| {
        ui.button("Base layer", || {})
            .style(|| style! {width:100,height:40});
        ui.button("Top layer", || {})
            .style(|| style! {width:100,height:40});
    });
    ui.for_each_keyed_layout(
        Layout::Stack,
        style! {width:200,height:80},
        move || layers.get(),
        |id| *id,
        |ui, item| {
            let id = item.get();
            ui.button(format!("Keyed layer {id}"), || {})
                .style(|| style! {width:100,height:40});
        },
    );
    let viewport = ui.viewport();
    ui.show_when(
        move || viewport.get().width < 500.,
        |ui| {
            ui.button("Narrow viewport control", || {});
        },
    );
    ui
}
eidos::app!(app);
