use eidos::{signal, style, ui, MacosBezelStyle, Signal, Style, Ui};

fn paint(custom: Signal<bool>) -> impl Fn() -> Style {
    move || {
        if custom.get() {
            style! {
                background: 0x173247ffu32,
                foreground: 0xf1f6faffu32,
                font_size: 18,
                border_color: 0x4a90b8ffu32,
                border_width: 1,
                radius: 8,
                opacity: 0.95,
            }
        } else {
            Style::default()
        }
    }
}
fn surface(custom: &Signal<bool>) -> Style {
    if custom.get() {
        style! {
            background: 0x173247ffu32,
            border_color: 0x4a90b8ffu32,
            border_width: 1,
            radius: 8,
            opacity: 0.95,
        }
    } else {
        Style::default()
    }
}
fn app() -> Ui {
    let mut ui = Ui::new("Eidos Appearance", "dev.eidos.appearance", 760., 780.);
    let custom = signal(true);
    let enabled = signal(true);
    let name = signal("Native controls".to_string());
    let checked = signal(false);
    let clicks = signal(0);
    let reset_theme = {
        let custom = custom.clone();
        move || custom.set(false)
    };
    let click = {
        let clicks = clicks.clone();
        move || clicks.update(|count| *count += 1)
    };
    let click_status = {
        let clicks = clicks.clone();
        move || format!("Preview clicks: {}", clicks.get())
    };
    let preview_style = {
        let custom = custom.clone();
        let enabled = enabled.clone();
        move || {
            if custom.get() {
                style! {
                    background: 0x28628affu32,
                    foreground: 0xffffffffu32,
                    font_size: 20,
                    border_color: 0x76b4d8ffu32,
                    border_width: 2,
                    radius: 10,
                    opacity: 0.9,
                    enabled: enabled.get(),
                    android::elevation: 4,
                    macos::bezel_style: MacosBezelStyle::Rounded,
                }
            } else {
                style! { enabled: enabled.get() }
            }
        }
    };
    let summary = {
        let name = name.clone();
        let checked = checked.clone();
        move || format!("{} · updates: {}", name.get(), checked.get())
    };
    ui! { ui,
        scroll(grow: 1) {
            column(gap: 12, padding: 20) {
                text("Shared styles, native controls");
                toggle("Custom theme", custom.clone());
                toggle("Enable preview button", enabled.clone());
                button("Use native defaults", reset_theme);
                text(click_status).style(paint(custom.clone()));
                input("Preview name", name.clone()).style(paint(custom.clone()));
                toggle("Receive updates", checked.clone()).style(paint(custom.clone()));
                button("Preview action", click).style(preview_style);
                rust {
                    let card = ui.column(style! { gap: 8, padding: 8 }, |ui| {
                        let row = ui.row(style! { gap: 8 }, |ui| {
                            ui.text(|| "Styled row".into()).style(paint(custom.clone()));
                            ui.text(|| "Another label".into()).style(paint(custom.clone()));
                        });
                        row.style({
                            let custom = custom.clone();
                            move || { let mut value = surface(&custom); value.gap = 8.; value }
                        });
                    });
                    card.style({
                        let custom = custom.clone();
                        move || {
                            let mut value = surface(&custom);
                            value.gap = 8.; value.padding = 8.; value
                        }
                    });
                    let scroll = ui.scroll(style! { height: 150 }, |ui| {
                        for index in 1..=8 {
                            ui.text(move || format!("Scrollable item {index}"))
                                .style(paint(custom.clone()));
                        }
                    });
                    scroll.style({
                        let custom = custom.clone();
                        move || { let mut value = surface(&custom); value.height = Some(150.); value }
                    });
                }
                text(summary);
            }
        }
    }
    ui
}
eidos::app!(app);

#[cfg(test)]
mod tests {
    use super::*;
    use eidos::{eidos_ui_event, eidos_ui_updates, Bytes, Commands};
    fn find(ui: &Ui, label: &str) -> u32 {
        ui.inspect()
            .into_iter()
            .find(|n| n.text == label || n.label == label)
            .unwrap()
            .id
    }
    fn send(ui: &mut Ui, id: u32, kind: u32, text: &str, checked: bool) -> i32 {
        unsafe {
            eidos_ui_event(
                ui,
                id,
                kind,
                Bytes {
                    data: text.as_ptr(),
                    len: text.len(),
                },
                checked as u8,
            )
        }
    }
    fn styles(ui: &mut Ui) -> Vec<(u32, u32)> {
        let mut out = Commands::default();
        assert_eq!(unsafe { eidos_ui_updates(ui, &mut out) }, 1);
        unsafe { std::slice::from_raw_parts(out.data, out.len) }
            .iter()
            .filter(|c| c.op == 5)
            .map(|c| (c.id, c.appearance.mask))
            .collect()
    }
    #[test]
    fn native_events_reset_styles_preserve_values_and_block_disabled_button() {
        let mut ui = app();
        let button = find(&ui, "Preview action");
        let input = find(&ui, "Preview name");
        assert!(styles(&mut ui)
            .iter()
            .any(|(id, mask)| *id == button && *mask == 1023));
        assert_eq!(send(&mut ui, input, 1, "Edited", false), 1);
        assert_eq!(send(&mut ui, button, 0, "", false), 1);
        let enabled = find(&ui, "Enable preview button");
        assert_eq!(send(&mut ui, enabled, 2, "", false), 1);
        assert_eq!(send(&mut ui, button, 0, "", false), 0);
        assert!(ui.inspect().iter().any(|n| n.text == "Preview clicks: 1"));
        styles(&mut ui);
        let reset = find(&ui, "Use native defaults");
        assert_eq!(send(&mut ui, reset, 0, "", false), 1);
        let changes = styles(&mut ui);
        assert!(changes.iter().any(|(id, mask)| *id == input && *mask == 0));
        assert!(changes
            .iter()
            .any(|(id, mask)| *id == button && *mask == 128));
        assert!(ui
            .inspect()
            .iter()
            .any(|n| n.id == input && n.text == "Edited"));
    }
}
