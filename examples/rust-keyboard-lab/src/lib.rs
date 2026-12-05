use eidos::{
    signal, style, Element, Shortcut, ShortcutEditing, ShortcutKey, ShortcutModifiers, Ui,
};

fn focus_button(ui: &mut Ui, target: &Element, label: &str) {
    let target = target.clone();
    ui.button(label, move || target.request_focus());
}

fn app() -> Ui {
    let mut app = Ui::new("Eidos Keyboard Lab", "dev.eidos.keyboardlab", 560., 760.);
    let enabled = signal(true);
    let allow_editing = signal(false);
    let use_l = signal(false);
    let visible = signal(true);
    let root_actions = signal(0);
    let nested_actions = signal(0);
    let comma_actions = signal(0);
    let count = comma_actions.clone();
    app.shortcut(
        || Shortcut {
            key: ShortcutKey::Character(','),
            modifiers: ShortcutModifiers::Primary,
            label: "Run comma command".into(),
            enabled: true,
            editing: ShortcutEditing::AllowInTextInput,
        },
        move || count.update(|value| *value += 1),
    );
    let read_enabled = enabled.clone();
    let read_editing = allow_editing.clone();
    let read_key = use_l.clone();
    let count = root_actions.clone();
    app.shortcut(
        move || Shortcut {
            key: ShortcutKey::Character(if read_key.get() { 'l' } else { 'k' }),
            modifiers: ShortcutModifiers::Primary,
            label: "Run root command".into(),
            enabled: read_enabled.get(),
            editing: if read_editing.get() {
                ShortcutEditing::AllowInTextInput
            } else {
                ShortcutEditing::OutsideTextInput
            },
        },
        move || count.update(|value| *value += 1),
    );
    app.scroll(style! { grow: 1 }, |ui| {
        ui.column(style! { padding: 20, gap: 10 }, |ui| {
            ui.text(|| "Keyboard Lab".into()).style(|| style! { font_size: 24 });
            ui.text(|| "Use Command on Apple platforms and Control elsewhere. Focus a target before trying the shortcut.".into());
            ui.text(move || format!("Comma actions: {}", comma_actions.get()));
            ui.text(|| "Primary+comma runs the punctuation command, including while editing.".into());
            ui.toggle("Enable root shortcut", enabled.clone());
            ui.toggle("Allow shortcut in text input", allow_editing.clone());
            ui.toggle("Use L instead of K", use_l.clone());
            ui.text(move || format!("Root chord: Primary+{}", if use_l.get() { "L" } else { "K" }));
            ui.text(move || format!("Root actions: {}", root_actions.get()));
            let editor = ui.input("Root editor", signal(String::new()));
            focus_button(ui, &editor, "Focus root editor");
            let target = ui.button("Root target", || {});
            focus_button(ui, &target, "Focus root target");
            ui.toggle("Show nested scope", visible.clone());
            let show = visible.clone();
            ui.show_when(move || show.get(), move |ui| {
                ui.column(style! { padding: 12, gap: 8 }, |ui| {
                    let count = nested_actions.clone();
                    let editing = allow_editing.clone();
                    ui.shortcut(move || Shortcut {
                        key: ShortcutKey::Character('k'),
                        modifiers: ShortcutModifiers::Primary,
                        label: "Run nested command".into(),
                        enabled: true,
                        editing: if editing.get() { ShortcutEditing::AllowInTextInput } else { ShortcutEditing::OutsideTextInput },
                    }, move || count.update(|value| *value += 1));
                    let hide = visible.clone();
                    let editing = allow_editing.clone();
                    ui.shortcut(move || Shortcut {
                        key: ShortcutKey::Escape,
                        modifiers: ShortcutModifiers::None,
                        label: "Dismiss nested scope".into(),
                        enabled: true,
                        editing: if editing.get() { ShortcutEditing::AllowInTextInput } else { ShortcutEditing::OutsideTextInput },
                    }, move || hide.set(false));
                    let count = nested_actions.clone();
                    ui.text(move || format!("Nested actions: {}", count.get()));
                    let editor = ui.input("Nested editor", signal(String::new()));
                    focus_button(ui, &editor, "Focus nested editor");
                    let target = ui.button("Nested target", || {});
                    focus_button(ui, &target, "Focus nested target");
                    ui.text(|| "Primary+K belongs to this scope while focus is inside it. Escape dismisses it; the editing toggle applies to both commands.".into());
                });
            });
        });
    });
    app
}
eidos::app!(app);
