#!/usr/bin/env python3
"""Check range editing, collection layout, timeline updates and grid editing in an isolated Apple app."""
from apple_fixture import run_fixture

SOURCE = r'''
use eidos::*;
fn app() -> Ui {
    let mut ui = Ui::new("Specialized", "dev.eidos.specializedcheck", 360., 600.);
    let day = |day| CivilDate { year: 2028, month: 2, day };
    ui.date_range_picker("Stay", signal(DateRangeState {
        min: day(1), start: day(8), end: day(22), max: day(29)
    }));

    let history = signal(vec![1, 2]);
    let events = history.clone();
    let options = CollectionOptions { min_item_width: 130., gap: 8., ..Default::default() };
    ui.collection_view("Tiles", options, VirtualSource::signal(signal(vec![1, 2]), |v| *v),
        move |ui, value| {
            let events = events.clone();
            ui.button(format!("Show {}", value.get()), move || events.set(vec![value.get()]));
        }).style(|| style! {height: 72});
    ui.timeline("History", VirtualSource::signal(history, |v| *v), |ui, value| {
        let id = value.clone();
        ui.timeline_caption(move || format!("12:0{}", id.get()));
        ui.text(move || format!("Event {}", value.get()));
    }).style(|| style! {height: 150});

    let rows = signal(vec![TableRow::new("a", ["Alpha", "10"]), TableRow::new("b", ["Beta", "2"])]);
    let grid = DataGrid::new("Items", vec![TableColumn::new("Name"), TableColumn::new("Size").numeric()], rows)
        .selection(signal(None)).sort(signal(None)).editable(true);
    ui.data_grid(grid).style(|| style! {height: 180});
    ui
}
eidos::app!(app);
'''

if __name__ == '__main__':
    run_fixture('Specialized', SOURCE, __doc__)
