use eidos::{signal, style, Alert, Confirmation, SystemRequest, Ui};
use std::{cell::RefCell, rc::Rc};

fn app() -> Ui {
    let mut app = Ui::new("Eidos Dialog Lab", "dev.eidos.dialoglab", 560., 720.);
    let system = app.system();
    let title = signal("A native dialog".to_owned());
    let message = signal("This dialog belongs to the current window.".to_owned());
    let status = signal("Ready".to_owned());
    let pending: Rc<RefCell<Option<SystemRequest>>> = Rc::new(RefCell::new(None));
    app.scroll(style! { grow: 1 }, |ui| {
    ui.column(style! { padding: 20, gap: 12 }, |ui| {
        ui.text(|| "Dialog Lab".into()).style(|| style! { font_size: 24 });
        ui.input("Dialog title", title.clone());
        ui.input("Dialog message", message.clone());
        let service = system.clone();
        let read_title = title.clone();
        let read_message = message.clone();
        let output = status.clone();
        let request = pending.clone();
        ui.button("Show alert", move || {
            let completed = output.clone();
            match service.alert(Alert::new(read_title.get(), read_message.get()), move |result| {
                completed.set(match result { Ok(()) => "Alert dismissed".into(), Err(error) => error.to_string() });
            }) {
                Ok(handle) => { *request.borrow_mut() = Some(handle); output.set("Alert requested".into()); }
                Err(error) => output.set(error.to_string()),
            }
        });
        let service = system.clone();
        let output = status.clone();
        let request = pending.clone();
        ui.button("Show confirmation", move || {
            let completed = output.clone();
            match service.confirm(Confirmation::new(title.get(), message.get()), move |result| {
                completed.set(match result { Ok(true) => "Confirmed".into(), Ok(false) => "Cancelled".into(), Err(error) => error.to_string() });
            }) {
                Ok(handle) => { *request.borrow_mut() = Some(handle); output.set("Confirmation requested".into()); }
                Err(error) => output.set(error.to_string()),
            }
        });
        let output = status.clone();
        ui.button("Cancel pending request", move || {
            if let Some(request) = pending.borrow_mut().take() { request.cancel(); output.set("Request cancelled without callback".into()); }
        });
        let service = system.clone();
        let output = status.clone();
        ui.button("Cancel queued dialog", move || {
            let completed = output.clone();
            match service.alert(Alert::new("Cancelled before presentation", "This request is cancelled in the same action."), move |_| {
                completed.set("Unexpected cancelled callback".into());
            }) {
                Ok(request) => {
                    request.cancel();
                    output.set("Queued dialog cancelled without callback".into());
                }
                Err(error) => output.set(error.to_string()),
            }
        });
        let service = system.clone();
        let output = status.clone();
        ui.button("Chain dialogs", move || {
            let next = service.clone();
            let completed = output.clone();
            match service.alert(Alert::new("First dialog", "Dismiss this alert to open a confirmation."), move |result| {
                if let Err(error) = result {
                    completed.set(error.to_string());
                    return;
                }
                let confirmed = completed.clone();
                if let Err(error) = next.confirm(Confirmation::new("Second dialog", "The first dialog has finished."), move |result| {
                    confirmed.set(match result {
                        Ok(true) => "Chain confirmed".into(),
                        Ok(false) => "Chain cancelled".into(),
                        Err(error) => error.to_string(),
                    });
                }) {
                    completed.set(error.to_string());
                }
            }) {
                Ok(_) => output.set("First dialog requested".into()),
                Err(error) => output.set(error.to_string()),
            }
        });
        ui.text(move || format!("Status: {}", status.get()));
        ui.text(|| "Native dialogs use their window's modal behavior. Cancellation from application code suppresses the completion callback.".into());
    });
    });
    app
}
eidos::app!(app);

#[cfg(test)]
mod tests {
    use super::*;
    use eidos::{Bytes, Commands};
    unsafe fn click(app: *mut Ui, label: &str) {
        let id = (*app)
            .inspect()
            .into_iter()
            .find(|node| node.text == label && node.kind == 3)
            .unwrap()
            .id;
        assert_eq!(eidos::eidos_ui_event(app, id, 0, Bytes::default(), 0), 1);
    }
    unsafe fn requests(app: *mut Ui) -> Vec<(u32, u32)> {
        let mut commands = Commands::default();
        assert_eq!(eidos::eidos_ui_updates(app, &mut commands), 1);
        if commands.len == 0 {
            return Vec::new();
        }
        std::slice::from_raw_parts(commands.data, commands.len)
            .iter()
            .filter(|command| command.op == 9)
            .map(|command| (command.id, command.kind))
            .collect()
    }
    #[test]
    fn cancellation_never_dispatches_and_chain_queues_confirmation_after_completion() {
        unsafe {
            let app = eidos::create_app(app);
            requests(app);
            click(app, "Cancel queued dialog");
            assert!(requests(app).is_empty());
            assert!((*app)
                .inspect()
                .iter()
                .any(|node| node.text == "Status: Queued dialog cancelled without callback"));
            click(app, "Chain dialogs");
            let first = requests(app);
            assert_eq!(first.len(), 1);
            assert_eq!(first[0].1, 9);
            assert_eq!(
                eidos::eidos_ui_service_result(app, first[0].0, 0, Bytes::default()),
                1
            );
            let second = requests(app);
            assert_eq!(second.len(), 1);
            assert_eq!(second[0].1, 10);
            let yes = 1u32.to_le_bytes();
            assert_eq!(
                eidos::eidos_ui_service_result(
                    app,
                    second[0].0,
                    0,
                    Bytes {
                        data: yes.as_ptr(),
                        len: yes.len()
                    }
                ),
                1
            );
            assert!((*app)
                .inspect()
                .iter()
                .any(|node| node.text == "Status: Chain confirmed"));
            eidos::eidos_ui_destroy(app);
        }
    }
}
