use eidos::{signal, style, Align, Choice, ChoiceState, Overlay, Signal, Ui};

const ID: &str = "dev.eidos.swiftuitrial";
const TABS: [&str; 3] = ["Notes", "Tasks", "Links"];
const DRAFTS: [&str; 3] = ["Trail map", "Pick up prints", "archive.org"];

fn choices(labels: &[&str], selection: &str) -> Signal<ChoiceState> {
    signal(ChoiceState {
        items: labels
            .iter()
            .map(|label| Choice {
                key: label.to_string(),
                label: label.to_string(),
            })
            .collect(),
        selected: Some(selection.to_owned()),
    })
}

// Both containers use this exact Rust page. Each mounted page owns its draft.
fn page(ui: &mut Ui, index: usize, host_chrome: bool) {
    let name = TABS[index];
    let draft = signal(DRAFTS[index].to_owned());
    let period = choices(&["Day", "Week", "Month"], "Week");
    let sort = choices(&["Name", "Date"], "Name");
    ui.column(style! {padding: 20, gap: 16}, |ui| {
        if !host_chrome {
            ui.row(style! {align: Align::Center, gap: 8}, |ui| {
                ui.text(move || name.into())
                    .style(|| style! {grow: 1, font_size: 24, font_weight: 700});
                let open = signal(false);
                let show = open.clone();
                let button = ui.button("Details", move || show.set(true));
                ui.sheet(
                    Overlay::new("Details").opener(&button),
                    open.clone(),
                    move |ui| {
                        ui.text(|| "Travel journal".into())
                            .style(|| style! {font_weight: 600});
                        let close = open.clone();
                        ui.button("Done", move || close.set(false));
                    },
                );
            });
        }
        ui.segmented_control("Range", period.clone());
        ui.input(format!("{name} draft"), draft);
        ui.row(style! {align:Align::Center, gap:12}, |ui| {
            ui.text(|| "Sort by".into()).style(|| style! {grow:1});
            ui.choice("Order", sort.clone());
        });
        ui.text(move || {
            let period = period.get().selected.unwrap();
            let sort = sort.get().selected.unwrap();
            format!("{name} · {period} · {sort}")
        });
    });
}

// The SwiftUI container owns separate Eidos surfaces. Keep their creation
// independent from the parent factory and reject unknown routes at the ABI.
#[no_mangle]
pub extern "C" fn trial_page_create(index: u32) -> *mut Ui {
    let index = index as usize;
    if index >= TABS.len() {
        return std::ptr::null_mut();
    }
    eidos::create_app(move || {
        let mut ui = Ui::new(TABS[index], ID, 520., 360.);
        page(&mut ui, index, true);
        ui
    })
}

fn app() -> Ui {
    let mut ui = Ui::new("Travel journal", ID, 560., 480.);
    let tabs = choices(&TABS, TABS[0]);
    if std::env::var("EIDOS_TRIAL").as_deref() == Ok("shell") {
        ui.tabs("Notebook", tabs)
            .style(|| style! { grow: 1, shrink: 1, min_height: 0 });
    } else {
        ui.tab_view("Notebook", tabs, |ui, key| {
            let index = TABS.iter().position(|name| *name == key).unwrap();
            page(ui, index, false);
        });
    }
    ui
}

eidos::app!(app);

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn unknown_page_cannot_cross_the_bridge() {
        assert!(trial_page_create(TABS.len() as u32).is_null());
    }
}
