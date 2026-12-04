use eidos::{batch, memo, signal, ui, Ui};

#[derive(Clone, PartialEq)]
struct Submission {
    name: String,
    email: String,
    newsletter: bool,
}

fn app() -> Ui {
    let mut ui = Ui::new("Eidos Profile", "dev.eidos.profile", 760., 680.);
    let name = signal(String::new());
    let email = signal(String::new());
    let consent = signal(false);
    let newsletter = signal(false);
    let advanced = signal(false);
    let submitted = signal(None::<Submission>);
    let error = memo({
        let name = name.clone();
        let email = email.clone();
        let consent = consent.clone();
        move || {
            if name.get().trim().is_empty() {
                "Enter your name."
            } else if !email.get().contains('@') {
                "Enter an email address containing @."
            } else if !consent.get() {
                "Accept the terms to continue."
            } else {
                "Ready to submit."
            }
            .to_owned()
        }
    });
    let submit = {
        let name = name.clone();
        let email = email.clone();
        let consent = consent.clone();
        let newsletter = newsletter.clone();
        let submitted = submitted.clone();
        move || {
            if !name.get().trim().is_empty() && email.get().contains('@') && consent.get() {
                submitted.set(Some(Submission {
                    name: name.get(),
                    email: email.get(),
                    newsletter: newsletter.get(),
                }));
            }
        }
    };
    let reset = {
        let name = name.clone();
        let email = email.clone();
        let consent = consent.clone();
        let newsletter = newsletter.clone();
        let advanced = advanced.clone();
        let submitted = submitted.clone();
        move || {
            batch(|| {
                name.set(String::new());
                email.set(String::new());
                consent.set(false);
                newsletter.set(false);
                advanced.set(false);
                submitted.set(None);
            });
        }
    };
    let notes_visible = {
        let advanced = advanced.clone();
        move || advanced.get()
    };
    let submission_visible = {
        let submitted = submitted.clone();
        move || submitted.get().is_some()
    };
    let submission_preview = {
        let submitted = submitted.clone();
        move |ui: &mut Ui| {
            let submitted = submitted.clone();
            ui.text(move || {
                submitted
                    .get()
                    .map(|profile| {
                        format!(
                            "Submitted {} <{}>; newsletter: {}",
                            profile.name, profile.email, profile.newsletter
                        )
                    })
                    .unwrap_or_default()
            });
        }
    };
    ui! { ui,
        scroll(grow: 1) {
            column(gap: 14, padding: 24, grow: 1) {
                text("Profile");
                text("Typed state and conditional sections.");
                input("Name", name.clone());
                input("Email", email.clone());
                toggle("Send me the newsletter", newsletter.clone());
                toggle("I accept the terms", consent.clone());
                toggle("Show additional notes", advanced.clone());
                show_when(notes_visible, |ui: &mut Ui| {
                    let notes = signal(String::new());
                    ui.input("Notes", notes.clone());
                    ui.text(move || format!(
                        "{} characters; closes with this section",
                        notes.get().chars().count()
                    ));
                });
                text(move || error.get());
                row(gap: 10) {
                    button("Submit", submit);
                    button("Reset", reset);
                }
                show_when(submission_visible, submission_preview);
            }
        }
    }
    ui
}
eidos::app!(app);

#[cfg(test)]
mod tests {
    use super::*;
    use eidos::{eidos_ui_event, Bytes};
    fn find(ui: &Ui, label: &str) -> u32 {
        ui.inspect()
            .into_iter()
            .find(|node| node.label == label || node.text == label)
            .unwrap()
            .id
    }
    fn event(ui: &mut Ui, label: &str, kind: u32, text: &str, checked: bool) {
        let id = find(ui, label);
        let bytes = Bytes {
            data: text.as_ptr(),
            len: text.len(),
        };
        assert_eq!(
            unsafe { eidos_ui_event(ui, id, kind, bytes, checked as u8) },
            1
        );
    }
    fn has(ui: &Ui, text: &str) -> bool {
        ui.inspect().iter().any(|node| node.text == text)
    }
    #[test]
    fn validates_submits_disposes_notes_and_resets_through_native_events() {
        let mut ui = app();
        event(&mut ui, "Submit", 0, "", false);
        assert!(!ui
            .inspect()
            .iter()
            .any(|node| node.text.starts_with("Submitted")));
        event(&mut ui, "Name", 1, "Ada", false);
        assert!(has(&ui, "Enter an email address containing @."));
        event(&mut ui, "Email", 1, "ada@example.com", false);
        assert!(has(&ui, "Accept the terms to continue."));
        event(&mut ui, "I accept the terms", 2, "", true);
        assert!(has(&ui, "Ready to submit."));
        event(&mut ui, "Submit", 0, "", false);
        assert!(has(
            &ui,
            "Submitted Ada <ada@example.com>; newsletter: false"
        ));
        event(&mut ui, "Show additional notes", 2, "", true);
        let old = find(&ui, "Notes");
        event(&mut ui, "Notes", 1, "Temporary", false);
        event(&mut ui, "Show additional notes", 2, "", false);
        assert!(!ui.inspect().iter().any(|node| node.id == old));
        event(&mut ui, "Show additional notes", 2, "", true);
        let new = find(&ui, "Notes");
        assert_ne!(old, new);
        assert!(ui
            .inspect()
            .iter()
            .any(|node| node.id == new && node.text.is_empty()));
        event(&mut ui, "Reset", 0, "", false);
        assert!(has(&ui, "Enter your name."));
        assert!(!ui
            .inspect()
            .iter()
            .any(|node| node.text.starts_with("Submitted") || node.label == "Notes"));
        assert!(ui
            .inspect()
            .iter()
            .filter(|node| node.kind == 4)
            .all(|node| node.text.is_empty()));
    }
}
