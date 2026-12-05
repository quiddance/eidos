use eidos::{signal, style, DragData, DropOptions, SelectedFile, Signal, Ui, WindowOptions};

fn content(ui: &mut Ui, shared: Signal<String>) {
    let windows = ui.windows();
    let capabilities = ui.capabilities();
    let system = ui.system();
    let outgoing = signal(None::<SelectedFile>);
    let received = signal(None::<SelectedFile>);
    let status = signal("Drop text or up to 16 files on the target.".to_owned());
    let file_mode = signal(false);
    let mounted = signal(true);
    let small_limit = signal(false);
    ui.scroll(style! { grow: 1 }, |ui| {
        ui.column(style! { padding: 16, gap: 12 }, |ui| {
            ui.text(|| "Transfer Lab".into());
            ui.input("Outgoing text", shared.clone());
            ui.toggle("Drag generated file", file_mode.clone());
            let picked = outgoing.clone();
            let mode = file_mode.clone();
            let output = status.clone();
            ui.button("Choose file to share", move || {
                let picked = picked.clone();
                let mode = mode.clone();
                let result_status = output.clone();
                if let Err(error) = system.open_file(16 * 1024 * 1024, move |result| match result {
                    Ok(file) => { result_status.set(format!("Sharing {} ({} bytes)", file.name, file.bytes.len())); picked.set(Some(file)); mode.set(true); }
                    Err(error) => result_status.set(error.to_string()),
                }) { output.set(error.to_string()); }
            });
            let picked = outgoing.clone();
            let mode = file_mode.clone();
            ui.button("Use generated file", move || { picked.set(None); mode.set(true); });
            let picked = outgoing.clone();
            let mode = file_mode.clone();
            let last_received = received.clone();
            let output = status.clone();
            ui.button("Share received file", move || {
                if let Some(file) = last_received.get() { picked.set(Some(file)); mode.set(true); }
                else { output.set("No received file to share".into()); }
            });
            ui.toggle("Drop target mounted", mounted.clone());
            ui.toggle("Small limit on next mount", small_limit.clone());
            let source = ui.text(|| "Drag this labeled surface".into());
            source.style(|| style! { padding: 20, background: eidos::Color(0xdceefaff) });
            let text = shared.clone();
            let picked = outgoing.clone();
            let source_handle = source.drag_source(move || {
                if file_mode.get() {
                    DragData::Files(vec![picked.get().unwrap_or_else(|| SelectedFile { name: "eidos-note.txt".into(), bytes: text.get().into_bytes() })])
                } else { DragData::Text(text.get()) }
            }).expect("transfer source");
            let availability = source_handle.availability();
            ui.text(move || format!("Source availability: {:?}", availability.get()));
            let visible = mounted.clone();
            let output = status.clone();
            let destination = shared.clone();
            ui.show_when(move || visible.get(), move |ui| {
                let target = ui.text(|| "Drop text or files here".into());
                target.style(|| style! { padding: 28, background: eidos::Color(0xe2f4e8ff) });
                let output = output.clone();
                let destination = destination.clone();
                let received = received.clone();
                let target = target.drop_target(DropOptions { max_bytes: if small_limit.get() { 32 } else { 16 * 1024 * 1024 }, ..Default::default() }, move |result| {
                    match result {
                        Ok(DragData::Text(text)) => { output.set(format!("Received {} text bytes", text.len())); destination.set(text); }
                        Ok(DragData::Files(files)) => {
                            let first = files.first().cloned();
                            let preview = first.as_ref().map(|file| String::from_utf8_lossy(&file.bytes[..file.bytes.len().min(256)]).into_owned()).unwrap_or_default();
                            output.set(format!("Received files: {}\nPreview: {}", files.iter().map(|f| format!("{} ({} bytes)", f.name, f.bytes.len())).collect::<Vec<_>>().join(", "), preview));
                            received.set(first);
                        },
                        Err(error) => output.set(format!("Drop failed: {error}")),
                    }
                }).expect("drop target");
                let state = target.state();
                let availability = target.availability();
                ui.text(move || format!("Target availability: {:?}; state: {:?}", availability.get(), state.get()));
                ui.button("Cancel pending drop", move || target.cancel());
            });
            let output = status.clone();
            ui.text(move || status.get());
            let native_capabilities = capabilities.clone();
            ui.text(move || format!("Window capabilities: {:?}", native_capabilities.get()));
            ui.button("Open transfer window", move || {
                let shared = shared.clone();
                match windows.open(WindowOptions::new("Eidos transfer window", 640., 720.), move |ui| content(ui, shared)) {
                    Ok(_) => output.set("Transfer window requested".into()),
                    Err(error) => output.set(format!("Cannot open transfer window: {error}")),
                }
            }).style(move || style! { enabled: capabilities.get().is_some_and(|caps| caps.multiple_windows) });
        });
    });
}
fn app() -> Ui {
    let mut ui = Ui::new("Eidos Transfer Lab", "dev.eidos.transferlab", 640., 800.);
    content(&mut ui, signal("A native copy transfer from Eidos".into()));
    ui
}
eidos::app!(app);
