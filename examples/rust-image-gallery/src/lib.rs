use eidos::{signal, style, Image, ImageFit, ImageSource, ImageStatus, Ui};

fn describe(status: ImageStatus) -> String {
    match status {
        ImageStatus::Loading => "Loading".into(),
        ImageStatus::Ready { width, height } => format!("Ready: {width} × {height} pixels"),
        ImageStatus::Failed(error) => format!("Failed: {error}"),
    }
}
fn app() -> Ui {
    let mut app = Ui::new("Eidos Image Gallery", "dev.eidos.imagegallery", 640., 720.);
    let png = ImageSource::from_static(include_bytes!("../assets/landscape.png")).unwrap();
    let jpeg = ImageSource::from_static(include_bytes!("../assets/landscape.jpg")).unwrap();
    let selected = signal(png.clone());
    let fit = signal(ImageFit::Contain);
    let visible = signal(true);
    let decorative = signal(false);
    let file_status = signal("Built-in PNG and JPEG share the same original artwork.".to_string());
    app.scroll(style! { grow: 1 }, |ui| {
        ui.column(style! { padding: 20, gap: 12 }, |ui| {
            ui.text(|| "Image Gallery".into()).style(|| style! { font_size: 24 });
            ui.text(|| "Both image views bind the same immutable source. Fit and description changes keep that binding.".into());
            ui.toggle("Mount images", visible.clone());
            ui.toggle("Decorative images", decorative.clone());
            let current = selected.clone();
            ui.button("Use PNG", move || current.set(png.clone()));
            let current = selected.clone();
            ui.button("Use JPEG", move || current.set(jpeg.clone()));
            let current = selected.clone();
            ui.button("Use corrupt PNG", move || {
                current.set(ImageSource::from_static(b"\x89PNG\r\n\x1a\n").unwrap());
            });
            for (label, mode) in [
                ("Contain", ImageFit::Contain),
                ("Cover", ImageFit::Cover),
                ("Stretch", ImageFit::Stretch),
            ] {
                let fit = fit.clone();
                ui.button(label, move || fit.set(mode));
            }
            let mounted = visible.clone();
            let source = selected.clone();
            ui.show_when(move || mounted.get(), move |ui| {
                for number in 1..=2 {
                    let status = signal("Waiting for native status".to_string());
                    let output = status.clone();
                    let source = source.clone();
                    let fit = fit.clone();
                    let decorative = decorative.clone();
                    ui.image(
                        move || Image {
                            source: source.get(),
                            fit: fit.get(),
                            description: if decorative.get() {
                                None
                            } else {
                                Some(format!("Original color study, view {number}"))
                            },
                        },
                        move |state| output.set(describe(state)),
                    )
                    .style(|| style! { width: 240, height: 120, border_width: 1, border_color: 0x888888ffu32 });
                    ui.text(move || status.get());
                }
            });
            let service = ui.system();
            let current = selected.clone();
            let output = file_status.clone();
            ui.button("Open PNG or JPEG", move || {
                let current = current.clone();
                let done = output.clone();
                match service.open_file(16 * 1024 * 1024, move |result| match result {
                    Ok(file) => match ImageSource::from_bytes(file.bytes) {
                        Ok(source) => {
                            current.set(source);
                            done.set(format!("Opened {}", file.name));
                        }
                        Err(error) => done.set(format!("Cannot use file: {error}")),
                    },
                    Err(error) => done.set(error.to_string()),
                }) {
                    Ok(_) => output.set("Choose an image in the system picker.".into()),
                    Err(error) => output.set(error.to_string()),
                }
            });
            ui.text(move || file_status.get());
        });
    });
    app
}
eidos::app!(app);
