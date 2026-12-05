use eidos::{signal, style, ui, ColorScheme, Environment, Progress, Ui};

fn palette(environment: Option<Environment>) -> (u32, u32) {
    match environment.and_then(|value| value.preferred_color_scheme) {
        Some(ColorScheme::Dark) => (0x172431ff, 0xf1f5f9ff),
        Some(ColorScheme::Light) => (0xf0f5faff, 0x172431ff),
        None => (0xe5e7ebff, 0x172431ff),
    }
}

fn summary(environment: Option<Environment>) -> String {
    let Some(environment) = environment else {
        return "Waiting for native preferences".into();
    };
    let color = match environment.preferred_color_scheme {
        Some(ColorScheme::Light) => "Light",
        Some(ColorScheme::Dark) => "Dark",
        None => "Unknown",
    };
    let motion = match environment.reduced_motion {
        Some(true) => "Reduce",
        Some(false) => "Allow",
        None => "Unknown",
    };
    format!("Color preference: {color}\nMotion preference: {motion}")
}

fn app() -> Ui {
    let mut app = Ui::new(
        "Eidos Environment Lab",
        "dev.eidos.environmentlab",
        560.,
        640.,
    );
    let environment = app.environment();
    let custom = signal(true);
    let busy = signal(false);
    let clicks = signal(0);
    app.scroll(style! { grow: 1 }, |ui| {
        ui.column(style! { padding: 20, gap: 14 }, |ui| {
            ui.text(|| "Environment Lab".into()).style(|| style! { font_size: 24 });
            let read = environment.clone();
            ui.text(move || summary(read.get()));
            ui.text(|| "Change the native appearance or motion preference to update this preview. Preferences do not recolor every native control.".into());
            ui! { ui,
                toggle("Use custom palette", custom.clone());
                toggle("Show busy preview", busy.clone());
            }
            let output = clicks.clone();
            let counter = clicks.clone();
            let read = environment.clone();
            let enabled = custom.clone();
            let preview = ui.column(style! { padding: 16, gap: 10 }, |ui| {
                ui.button("Preview action", move || output.update(|value| *value += 1));
                ui.text(move || format!("Preview clicks: {}", counter.get()))
                    .style(move || {
                        if enabled.get() {
                            style! { foreground: palette(read.get()).1 }
                        } else {
                            style! {}
                        }
                    });
                let read = environment.clone();
                let active = busy.clone();
                ui.progress("Activity preview", move || {
                    if active.get() && read.get().and_then(|value| value.reduced_motion) == Some(false) {
                        Progress::Indeterminate
                    } else {
                        Progress::Fraction(0.)
                    }
                });
            });
            let read = environment.clone();
            let enabled = custom.clone();
            preview.style(move || {
                if enabled.get() {
                    style! { padding: 16, gap: 10, background: palette(read.get()).0, radius: 8 }
                } else {
                    style! { padding: 16, gap: 10 }
                }
            });
            let read = environment.clone();
            let active = busy.clone();
            ui.text(move || {
                if !active.get() {
                    "Activity preview stopped.".into()
                } else if read.get().and_then(|value| value.reduced_motion) == Some(false) {
                    "Activity preview uses native indeterminate animation.".into()
                } else {
                    "Activity preview stays static because motion is reduced or unknown.".into()
                }
            });
        });
    });
    app
}
eidos::app!(app);
