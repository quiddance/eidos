#!/usr/bin/env python3
"""Exercise form controls, actions and feedback in an isolated Apple app."""
from apple_fixture import run_fixture

SOURCE = r'''
use eidos::*;
fn app() -> Ui {
    let mut ui = Ui::new("Catalog", "dev.eidos.catalogcheck", 360., 600.);
    ui.radio_group("Delivery", [(1, "Standard"), (2, "Express")], signal(1));
    ui.checkbox_group("channels", [(1, "Email"), (2, "SMS")], signal(vec![1]));
    ui.password_field("Password", signal("sample".to_owned()));
    let pinned = signal(false);
    let visited = signal(false);
    ui.button_group(|ui| {
        ui.toggle_button("Pin", pinned.clone());
        ui.link("Help", visited.clone(), || {});
    });
    ui.text(move || format!("Pinned {} visited {}", pinned.get(), visited.get()));
    let retry = signal(false);
    let send = retry.clone();
    ui.error_state(ErrorState::new("Offline", "No network"), move || send.set(true));
    ui.text(move || if retry.get() { "Retry sent" } else { "Waiting" }.into());
    ui
}
eidos::app!(app);
'''

if __name__ == '__main__':
    run_fixture('Catalog', SOURCE, __doc__)
