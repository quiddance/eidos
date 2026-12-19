use eidos::*;

fn app() -> Ui {
    let mut ui = Ui::new("Specialized", "dev.eidos.specialized", 680., 960.);
    ui.data_grid(DataGrid::new(
        "Stock",
        vec![
            TableColumn::new("Material"),
            TableColumn::new("Units").numeric(),
        ],
        signal(vec![TableRow::new("ink", ["Ink", "18"])]),
    ))
    .style(|| style! {height:120});
    let source = VirtualSource::new(|| 6, |i| i, |i| *i);
    ui.collection_view(
        "Tiles",
        CollectionOptions {
            min_item_width: 190.,
            estimated_height: 36.,
            ..Default::default()
        },
        source,
        |ui, i| {
            ui.text(move || format!("Tile {}", i.get()));
        },
    );
    let events = VirtualSource::new(|| 2, |i| i, |i| *i);
    ui.timeline("Delivery", events, |ui, i| {
        let time = i.clone();
        ui.timeline_caption(move || format!("10:0{}", time.get()));
        ui.text(move || ["Packed", "Shipped"][i.get()].into());
    });
    let date = |day| CivilDate {
        year: 2028,
        month: 2,
        day,
    };
    let dates = signal(DateRangeState {
        min: date(1),
        start: date(5),
        end: date(22),
        max: date(29),
    });
    ui.date_range_picker("Stay", dates.clone());
    ui.text(move || format!("Days {}–{}", dates.get().start.day, dates.get().end.day));
    ui
}
eidos::app!(app);
