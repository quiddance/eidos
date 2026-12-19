//! Native GTK test catalog.
use eidos::{signal, Choice, ChoiceState, Field, Ui};
fn app() -> Ui {
    let mut ui = Ui::new("Fields", "dev.eidos.fieldscheck", 420., 520.);
    let search = signal(String::new());
    let sent = signal(false);
    let query = search.clone();
    let input = ui.field(
        Field::new("Find")
            .description("Hint")
            .required(true)
            .error(move || query.get().is_empty().then(|| "Invalid".to_owned())),
        |ui, label| ui.search_field(label, search.clone()),
    );
    input.tooltip(|| "Search now".into());
    let submit = sent.clone();
    input.on_submit(move || submit.set(true));
    let n = signal(3_i32);
    ui.number_field("Count", n.clone());
    let state = signal(ChoiceState {
        items: ["One", "Two"]
            .into_iter()
            .map(|name| Choice {
                key: name.into(),
                label: name.into(),
            })
            .collect(),
        selected: Some("One".into()),
    });
    ui.segmented_control("Mode", state.clone());
    ui.badge(move || {
        format!(
            "{} {} {} {}",
            search.get(),
            n.get(),
            state.get().selected.unwrap(),
            sent.get()
        )
    });
    ui
}
eidos::app!(app);
