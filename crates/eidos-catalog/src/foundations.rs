use eidos::{signal, style, ui, Align, AnchorSide, ButtonVariant, Icon, Justify, Signal, Ui, Wrap};
use eidos_story::{Collection, StoryProps};

#[derive(StoryProps)]
struct Action {
    #[story(skip)]
    variant: ButtonVariant,
    enabled: Signal<bool>,
    #[story(label = "Apple Liquid Glass")]
    glass: Signal<bool>,
    activations: Signal<u32>,
}

impl Action {
    fn new(variant: ButtonVariant) -> Self {
        Self {
            variant,
            enabled: signal(true),
            glass: signal(false),
            activations: signal(0),
        }
    }
}

fn button(ui: &mut Ui, action: &Action) {
    let variant = action.variant;
    let (name, icon) = match variant {
        ButtonVariant::Destructive => ("Delete draft", Icon::Delete),
        ButtonVariant::Plain => ("Settings", Icon::Settings),
        _ => ("Add task", Icon::Add),
    };
    let enabled = action.enabled.clone();
    let glass = action.glass.clone();
    let count = action.activations.clone();
    let increment = count.clone();
    ui.column(style! { align: Align::Center, gap: 16 }, |ui| {
        let button = ui.button_content(
            name,
            move || increment.update(|n| *n = n.saturating_add(1)),
            |ui| {
                ui.icon(icon);
                ui.text(move || name.to_owned());
            },
        );
        button.style(move || {
            style! {
                button_variant: variant, enabled: enabled.get(), apple::glass: glass.get()
            }
        });
        let state = button.button_state();
        ui.text(move || {
            let state = state.get();
            let label = if state.disabled {
                "Disabled"
            } else if state.pressed {
                "Pressed"
            } else if state.hovered {
                "Hovered"
            } else if state.focused {
                "Focused"
            } else {
                "Ready"
            };
            format!("{label} · Activations {}", count.get())
        });
    });
}

fn icons(ui: &mut Ui, _: &()) {
    ui.row(
        style! {wrap: Wrap::Wrap, justify: Justify::Center, gap: 12},
        |ui| {
            for (icon, label) in [
                (Icon::Add, "Add"),
                (Icon::Remove, "Remove"),
                (Icon::Close, "Close"),
                (Icon::Search, "Search"),
                (Icon::Settings, "Settings"),
                (Icon::Back, "Back"),
                (Icon::Forward, "Forward"),
                (Icon::Check, "Check"),
                (Icon::Delete, "Delete"),
                (Icon::More, "More"),
            ] {
                ui! { ui,
                    column(align: Align::Center, width: 66, gap: 6) {
                        icon(icon).style(|| style! {width: 22, height: 22});
                        text(move || label.to_owned()).style(|| style! {font_size: 12});
                    }
                }
            }
        },
    );
}

fn placement(ui: &mut Ui, _: &()) {
    let bottom = signal(false);
    let position = bottom.clone();
    ui.column(style! {height: 140, align: Align::Center}, |ui| {
        ui.style(move || {
            style! {height: 140, align: Align::Center,
            justify: if position.get() { Justify::End } else { Justify::Start }}
        });
        let button = ui.button("Move anchor", move || bottom.update(|v| *v = !*v));
        ui.anchored(&button, AnchorSide::Below, 8., |ui| {
            ui! { ui, text("Attached to the button"); }
        });
    });
}

pub fn register(group: &mut Collection) {
    group
        .component("Button", button)
        .id("native.button")
        .guide("Name the action with a verb. Keep that name on the native button when you draw custom content.", r#"let count = signal(0u32);
let add = count.clone();
ui.button_content("Add task", move || add.update(|n| *n += 1), |ui| {
    ui.icon(Icon::Add);
    ui.text(|| "Add task".into());
});
ui.text(move || format!("Tasks {}", count.get()));"#)
        .variant("Automatic", || Action::new(ButtonVariant::Automatic))
        .variant("Prominent", || Action::new(ButtonVariant::Prominent))
        .variant("Plain", || Action::new(ButtonVariant::Plain))
        .variant("Destructive", || Action::new(ButtonVariant::Destructive));
    group
        .component("Icons", icons)
        .id("native.icons")
        .guide(
            "Pair a system symbol with a visible label when its meaning depends on context.",
            r#"ui.row(style! {gap: 8, align: Align::Center}, |ui| {
    ui.icon(Icon::Check);
    ui.text(|| "Saved".into());
});"#,
        )
        .variant("System symbols", || ());
    group
        .component("Anchored layout", placement)
        .id("native.anchored")
        .guide("Attach a hint to its control. Move the control near a window edge to check where the hint fits.", r#"let count = signal(0u32);
let add = count.clone();
let button = ui.button("Add item", move || add.update(|n| *n += 1));
ui.anchored(&button, AnchorSide::Below, 8., |ui| {
    ui.text(move || format!("Items {}", count.get()));
});"#)
        .variant("Flip at edge", || ());
}
