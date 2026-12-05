use eidos::{signal, style, ui, Signal, SystemError, SystemOperation, SystemRequest, Ui};

fn report_error(status: &Signal<String>, error: SystemError) {
    status.set(format!("{:?}: {}", error.kind, error.message));
}
fn queued(status: &Signal<String>, result: Result<SystemRequest, SystemError>) {
    match result {
        Ok(_) => status.set("Waiting for the system…".into()),
        Err(error) => report_error(status, error),
    }
}
fn completed(status: Signal<String>, result: Result<(), SystemError>, message: &str) {
    match result {
        Ok(()) => status.set(message.into()),
        Err(error) => report_error(&status, error),
    }
}
fn controls(ui: &mut Ui) {
    let system = ui.system();
    let text = signal("Hello from Eidos".to_string());
    let key = signal("greeting".to_string());
    let value = signal("Saved by Eidos".to_string());
    let url = signal("https://example.com".to_string());
    let status =
        signal("Choose an action. Clipboard reads happen only when requested.".to_string());
    ui! {ui,text("System services");}
    let (service, state) = (system.clone(), status.clone());
    ui.button("Check capabilities", move || {
        let out = state.clone();
        queued(
            &state,
            service.capabilities(move |result| match result {
                Ok(caps) => {
                    let operations = [
                        SystemOperation::ReadClipboardText,
                        SystemOperation::WriteClipboardText,
                        SystemOperation::OpenUrl,
                        SystemOperation::ReadPreference,
                        SystemOperation::WritePreference,
                        SystemOperation::RemovePreference,
                    ];
                    out.set(
                        operations
                            .iter()
                            .map(|op| format!("{op:?}: {}", caps.supports(*op)))
                            .collect::<Vec<_>>()
                            .join("; "),
                    );
                }
                Err(error) => report_error(&out, error),
            }),
        );
    });
    ui.input("Clipboard text", text.clone());
    let (service, state, input) = (system.clone(), status.clone(), text.clone());
    ui.button("Copy text", move || {
        let out = state.clone();
        queued(
            &state,
            service.write_clipboard_text(input.get(), move |r| completed(out, r, "Text copied.")),
        );
    });
    let (service, state) = (system.clone(), status.clone());
    ui.button("Paste text", move || {
        let (out, input) = (state.clone(), text.clone());
        queued(
            &state,
            service.read_clipboard_text(move |result| match result {
                Ok(Some(value)) => {
                    input.set(value);
                    out.set("Text pasted.".into());
                }
                Ok(None) => out.set("Clipboard has no text.".into()),
                Err(error) => report_error(&out, error),
            }),
        );
    });
    ui.input("Preference key", key.clone());
    ui.input("Preference value", value.clone());
    let (service, state, k, v) = (system.clone(), status.clone(), key.clone(), value.clone());
    ui.button("Save preference", move || {
        let out = state.clone();
        queued(
            &state,
            service.write_preference(k.get(), v.get(), move |r| {
                completed(
                    out,
                    r,
                    "Preference saved. Close and reopen the app, then load it.",
                )
            }),
        );
    });
    let (service, state, k) = (system.clone(), status.clone(), key.clone());
    ui.button("Load preference", move || {
        let (out, input) = (state.clone(), value.clone());
        queued(
            &state,
            service.read_preference(k.get(), move |result| match result {
                Ok(Some(value)) => {
                    input.set(value);
                    out.set("Preference loaded.".into());
                }
                Ok(None) => out.set("Preference is absent.".into()),
                Err(error) => report_error(&out, error),
            }),
        );
    });
    let (service, state) = (system.clone(), status.clone());
    ui.button("Remove preference", move || {
        let out = state.clone();
        queued(
            &state,
            service.remove_preference(key.get(), move |r| completed(out, r, "Preference removed.")),
        );
    });
    ui.input("URL", url.clone());
    let (service, state) = (system, status.clone());
    ui.button("Open URL", move || {
        let out = state.clone();
        queued(
            &state,
            service.open_url(url.get(), move |r| {
                completed(out, r, "URL handed to the system.")
            }),
        );
    });
    ui.text(move || status.get());
    let mounted = signal(true);
    let cancellation = signal("The cancellation demo is ready.".to_string());
    ui.toggle("Mount cancellation demo", mounted.clone());
    let visible = mounted.clone();
    let cancellation_output = cancellation.clone();
    ui.show_when(
        move || visible.get(),
        move |ui| {
            let service = ui.system();
            let (visible, state) = (mounted.clone(), cancellation.clone());
            ui.button("Read then unmount demo", move || {
                let out = state.clone();
                match service.read_clipboard_text(move |_| out.set("Read completed.".into())) {
                    Ok(_) => {
                        visible.set(false);
                        state.set(
                            "Demo unmounted; its queued read and callback were cancelled.".into(),
                        );
                    }
                    Err(error) => report_error(&state, error),
                }
            });
        },
    );
    ui.text(move || cancellation_output.get());
}
fn app() -> Ui {
    let mut app = Ui::new(
        "Eidos System Services",
        "dev.eidos.systemservices",
        560.,
        800.,
    );
    app.scroll(style! {grow:1}, |ui| {
        ui.column(style! {padding:20,gap:10,grow:1}, controls);
    });
    app
}
eidos::app!(app);

#[cfg(test)]
mod tests {
    use super::*;
    use eidos::{eidos_ui_destroy, eidos_ui_event, eidos_ui_updates, Bytes, Commands};
    #[test]
    fn queued_read_is_removed_when_its_panel_unmounts() {
        let app = eidos::create_app(app);
        unsafe {
            let id = (*app)
                .inspect()
                .iter()
                .find(|n| n.text == "Read then unmount demo")
                .unwrap()
                .id;
            assert_eq!(eidos_ui_event(app, id, 0, Bytes::default(), 0), 1);
            let mut commands = Commands::default();
            assert_eq!(eidos_ui_updates(app, &mut commands), 1);
            assert!(!std::slice::from_raw_parts(commands.data, commands.len)
                .iter()
                .any(|c| c.op == 9));
            assert!((*app)
                .inspect()
                .iter()
                .any(|n| n.text == "Demo unmounted; its queued read and callback were cancelled."));
            eidos_ui_destroy(app);
        }
    }
}
