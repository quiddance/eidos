//! Build this fixture as a staticlib and link it with check-linux-button.c.
use eidos::{signal, style, ButtonVariant, Icon, Ui};

fn app() -> Ui {
    let mut ui = Ui::new("Buttons", "dev.eidos.buttoncheck", 420., 260.);
    let variant = signal(ButtonVariant::Prominent);
    let enabled = signal(true);
    let count = signal(0);
    let edit = count.clone();
    let button = ui.button_content(
        "Add task",
        move || edit.update(|n| *n += 1),
        |ui| {
            ui.icon(Icon::Add);
            ui.text(|| "Add task".into());
        },
    );
    let state = button.button_state();
    let role = variant.clone();
    let active = enabled.clone();
    button.style(move || {
        style! { button_variant: role.get(), enabled: active.get(),
        width: 280, height: 54, padding: 12, gap: 8 }
    });
    ui.text(move || format!("Clicks {}", count.get()));
    ui.text(move || {
        let s = state.get();
        format!("State {} {} {}", s.hovered, s.pressed, s.disabled)
    });
    ui.button("Enable", move || enabled.update(|v| *v = !*v));
    ui.button("Variant", move || {
        variant.update(|v| {
            *v = match *v {
                ButtonVariant::Prominent => ButtonVariant::Plain,
                ButtonVariant::Plain => ButtonVariant::Destructive,
                _ => ButtonVariant::Automatic,
            }
        });
    });
    ui
}

eidos::app!(app);
