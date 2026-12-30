use eidos::{signal, style, ui, Align, Ui};

fn details(title: &'static str) -> Ui {
    let mut ui = Ui::new(title, "dev.eidos.embedded", 360., 160.);
    let message = signal(String::new());
    let incoming = message.clone();
    ui.on_snapshot(move |bytes| {
        let text = std::str::from_utf8(bytes).map_err(|error| error.to_string())?;
        if text.contains('\0') {
            return Err("A label cannot contain NUL".into());
        }
        incoming.set(text.to_owned());
        Ok(())
    });
    let visible = message.clone();
    let status = message.clone();
    let intents = ui.host_intents();
    ui! { ui,
        column(padding: 12, gap: 8) {
            rust {
                let heading = ui.text(move || title.to_owned());
                heading.style(|| style! {
                    inset_free_text:true, character_ellipsis:true, align_self:Align::Start
                });
                heading.text_accessible_label(move || {
                    if status.get().is_empty() {
                        String::new()
                    } else {
                        format!("{title}, message available")
                    }
                });
            }
            show_when(move || !visible.get().is_empty(), move |ui: &mut Ui| {
                let message = message.clone();
                ui.text(move || message.get()).automation_id("details.message");
            });
            rust {
                ui.button("Refresh", move || { intents.send(b"refresh"); })
                    .automation_id("details.refresh");
            }
        }
    }
    ui
}
fn app() -> Ui {
    details("Overview")
}
eidos::app!(app);

#[no_mangle]
pub extern "C" fn details_create() -> *mut Ui {
    eidos::create_app(|| details("Details"))
}
