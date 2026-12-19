//! Optional, ready-to-mount stories for Eidos controls.
use eidos_story::Gallery;

pub mod actions;
pub mod advanced;
pub mod everyday;
pub mod feedback;
pub mod forms;
pub mod foundations;
pub mod navigation;
pub mod overlays;
pub mod specialized;

/// Add all built-in collections, or use individual modules' register functions.
pub trait BuiltinCatalog {
    fn builtins(self) -> Self;
}

impl BuiltinCatalog for Gallery {
    fn builtins(self) -> Self {
        self.collection("Foundations", foundations::register)
            .collection("Everyday controls", everyday::register)
            .collection("Application structure", navigation::register)
            .collection("Overlays", overlays::register)
            .collection("Advanced controls", advanced::register)
            .collection("Specialized controls", specialized::register)
            .collection("Actions", actions::register)
            .collection("Forms", forms::register)
            .collection("Feedback", feedback::register)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use eidos::{eidos_ui_event, Bytes, Ui};

    fn click(ui: &mut Ui, label: &str) {
        let button = ui
            .inspect()
            .into_iter()
            .find(|n| n.kind == 3 && n.text == label)
            .unwrap_or_else(|| panic!("missing button {label}"));
        assert_eq!(
            unsafe { eidos_ui_event(ui, button.id, 0, Bytes::default(), 0) },
            1
        );
    }

    #[test]
    fn gallery_can_mix_app_stories_and_builtins_without_a_theme() {
        let mut ui = Ui::new("Components", "dev.eidos.catalog", 960., 720.);
        Gallery::new()
            .collection("App", |group| {
                group
                    .component("Custom", |ui, _: &()| {
                        ui.text(|| "My content".into());
                    })
                    .variant("Default", || ());
            })
            .builtins()
            .mount(&mut ui);
        assert!(ui.inspect().iter().any(|n| n.text == "My content"));
        assert!(!ui.inspect().iter().any(|n| n.text == "Guide"));
        for name in [
            "Button",
            "Number field",
            "Navigation stack",
            "Sheet",
            "Table",
            "Timeline",
            "Split button",
            "Checkbox group",
            "Error state",
        ] {
            click(&mut ui, name);
            click(&mut ui, "Guide");
            assert!(
                ui.inspect()
                    .iter()
                    .any(|n| n.kind == 9 && n.label == "Rust example"),
                "{name}"
            );
            click(&mut ui, "Controls");
        }
        click(&mut ui, "Retry");
        assert!(ui.inspect().iter().any(|n| n.text == "Synced"));
        click(&mut ui, "Guide");
        click(&mut ui, "Tokens");
        assert!(ui.inspect().iter().any(|n| n.text == "Synced"));
    }

    #[test]
    fn a_single_collection_can_be_registered_under_an_app_label() {
        let mut ui = Ui::new("Forms", "dev.eidos.catalog", 920., 700.);
        Gallery::new()
            .collection("Account", forms::register)
            .mount(&mut ui);
        assert!(!ui.inspect().iter().any(|n| n.text == "Banner"));
        click(&mut ui, "Radio group");
        let radio = ui
            .inspect()
            .into_iter()
            .find(|n| n.kind == 20 && n.text == "Express")
            .unwrap();
        click(&mut ui, "Guide");
        click(&mut ui, "Controls");
        assert!(ui.inspect().iter().any(|n| n.id == radio.id));
    }
}
