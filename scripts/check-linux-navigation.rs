use eidos::{signal, Choice, ChoiceState, ListItem, NavigationStack, ToolbarAction, Ui};

fn app() -> Ui {
    let mut ui = Ui::new("Navigation", "dev.eidos.navigationcheck", 420., 520.);
    let state = signal(ChoiceState {
        items: ["One", "Two"]
            .into_iter()
            .map(|key| Choice {
                key: key.into(),
                label: key.into(),
            })
            .collect(),
        selected: Some("One".into()),
    });
    ui.tabs("Views", state.clone());
    let calls = signal(String::new());
    let events = calls.clone();
    ui.toolbar(
        "Actions",
        || {
            vec![
                ToolbarAction::new("a", "Add"),
                ToolbarAction::new("b", "Delete").group("edit"),
            ]
        },
        move |key| events.set(events.get() + &key),
    );
    let selected = state.clone();
    ui.badge(move || format!("{} {}", state.get().selected.unwrap(), calls.get()));
    let stack = NavigationStack::new(0_u32);
    let push = stack.clone();
    ui.navigation_stack(stack, move |ui, route| {
        let next = push.clone();
        let destination = route + 1;
        let active = selected.clone();
        ui.list_item(
            ListItem::new("Next").selected(move || active.get().selected.as_deref() == Some("Two")),
            move || {
                next.push(destination);
            },
        );
    });
    ui
}
eidos::app!(app);
