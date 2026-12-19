use eidos::{
    memo, signal, style, Align, ButtonVariant, CivilDate, CollectionOptions, Color, DataGrid,
    DateRangeState, GridCell, Signal, TableColumn, TableRow, Ui, VirtualSource,
};
use eidos_story::{Collection, StoryProps};

fn caption(ui: &mut Ui, read: impl Fn() -> String + 'static) {
    ui.text(read)
        .style(|| style! {font_size:13,opacity:0.76,align_self:Align::Center});
}

#[derive(StoryProps)]
struct Stock {
    show_total: Signal<bool>,
    #[story(skip)]
    editable: bool,
}

fn stock(ui: &mut Ui, props: &Stock) {
    let rows = signal(vec![
        TableRow::new("paper", ["Paper", "24"]),
        TableRow::new("ink", ["Ink", "8"]),
        TableRow::new("tape", ["Tape", "16"]),
        TableRow::new("clips", ["Clips", "60"]),
        TableRow::new("labels", ["Labels", "12"]),
    ]);
    let grid = DataGrid::new(
        "Studio stock",
        vec![
            TableColumn::new("Supply").weight(1.4),
            TableColumn::new("Units").numeric(),
        ],
        rows.clone(),
    )
    .selection(signal(Some(GridCell::new("ink", 1))))
    .sort(signal(None))
    .editable(props.editable);
    let show = props.show_total.clone();
    let editable = props.editable;
    ui.column(style! {gap:12}, |ui| {
        ui.data_grid(grid).style(|| style! {height:268});
        caption(ui, move || {
            if show.get() {
                let total = rows.with(|rows| {
                    rows.iter()
                        .map(|r| r.cells[1].parse::<u32>().map(u64::from))
                        .sum::<Result<u64, _>>()
                });
                match total {
                    Ok(n) => format!("{n} units in stock"),
                    Err(_) => "Use whole numbers for units".into(),
                }
            } else if editable {
                "Press Return to save an edit".into()
            } else {
                "Read only".into()
            }
        });
    });
}

#[derive(StoryProps)]
struct Stay {
    #[story(label = "Include check-out day")]
    include_checkout: Signal<bool>,
    #[story(skip)]
    end: u32,
}

fn stay(ui: &mut Ui, props: &Stay) {
    let date = |day| CivilDate {
        year: 2028,
        month: 2,
        day,
    };
    let dates = signal(DateRangeState {
        min: date(1),
        start: date(12),
        end: date(props.end),
        max: date(29),
    });
    let inclusive = props.include_checkout.clone();
    ui.column(style! {gap:14}, |ui| {
        ui.date_range_picker_labeled("Check-in", "Check-out", dates.clone());
        caption(ui, move || {
            let range = dates.get();
            let nights = range.end.day - range.start.day;
            let (count, unit) = if inclusive.get() {
                (nights + 1, "day")
            } else {
                (nights, "night")
            };
            format!("{count} {unit}{}", if count == 1 { "" } else { "s" })
        });
    });
}

#[derive(StoryProps)]
struct Palette {
    #[story(label = "Show hex value")]
    show_hex: Signal<bool>,
    #[story(skip)]
    width: f32,
}

fn palette(ui: &mut Ui, props: &Palette) {
    const COLORS: [(&str, u32); 12] = [
        ("Iris", 0x6856cc),
        ("Lagoon", 0x227fa0),
        ("Pine", 0x1c795f),
        ("Mint", 0x76cbaa),
        ("Lime", 0xb4cb58),
        ("Honey", 0xeab549),
        ("Apricot", 0xf39962),
        ("Coral", 0xea6f67),
        ("Berry", 0xbd426e),
        ("Lilac", 0xc8a5df),
        ("Slate", 0x70869c),
        ("Ink", 0x243553),
    ];
    let selected = signal(0usize);
    let active = selected.clone();
    let show = props.show_hex.clone();
    ui.column(style! {gap:12}, |ui| {
        ui.collection_view(
            "Swatches",
            CollectionOptions {
                min_item_width: props.width,
                gap: 10.,
                estimated_height: 72.,
                ..Default::default()
            },
            VirtualSource::new(|| COLORS.len(), |i| i, |i| *i),
            move |ui, index| {
                let i = index.get();
                let (name, rgb) = COLORS[i];
                let write = active.clone();
                let read = active.clone();
                ui.button_content(
                    name,
                    move || write.set(i),
                    |ui| {
                        ui.column(
                            style! {width:16,height:16,radius:8,background:Color::rgb(rgb)},
                            |_| {},
                        );
                        ui.text(move || name.into());
                    },
                )
                .style(move || {
                    let variant = if read.get() == i {
                        ButtonVariant::Prominent
                    } else {
                        ButtonVariant::Automatic
                    };
                    style! {height:56,gap:6,button_variant:variant}
                });
            },
        );
        caption(ui, move || {
            let (name, rgb) = COLORS[selected.get()];
            if show.get() {
                format!("{name} · #{rgb:06X}")
            } else {
                format!("Selected · {name}")
            }
        });
    });
}

#[derive(StoryProps)]
struct Activity {
    newest_first: Signal<bool>,
    #[story(skip)]
    delivered: bool,
}

fn activity(ui: &mut Ui, props: &Activity) {
    const EVENTS: [(&str, &str); 5] = [
        ("08:10", "Order received"),
        ("09:20", "Packed at the studio"),
        ("10:15", "Collected by courier"),
        ("12:40", "Out for delivery"),
        ("14:05", "Delivered"),
    ];
    let count = if props.delivered { 5 } else { 3 };
    let newest = props.newest_first.clone();
    let events = memo(move || {
        let mut items = EVENTS[..count].to_vec();
        if newest.get() {
            items.reverse();
        }
        items
    });
    let source = VirtualSource::memo(events, |event| event.0);
    ui.timeline("Order history", source, |ui, event| {
        let time = event.clone();
        ui.timeline_caption(move || time.get().0.into());
        ui.text(move || event.get().1.into());
    });
}

pub fn register(group: &mut Collection) {
    group
        .component("Data grid", stock)
        .id("specialized.grid")
        .guide("Activate a cell to edit it. Return saves, Escape cancels and arrow keys move between cells. Use a stable key for each row.", r#"let rows = signal(vec![
    TableRow::new("paper", ["Paper", "24"]),
    TableRow::new("ink", ["Ink", "8"]),
]);
let selected = signal(Some(GridCell::new("ink", 1)));
let columns = vec![
    TableColumn::new("Supply").read_only().weight(1.5),
    TableColumn::new("Units").numeric(),
];
ui.data_grid(DataGrid::new("Stock", columns, rows.clone()).selection(selected));
ui.text(move || rows.with(|items| format!("Paper in stock: {}", items[0].cells[1])));"#)
        .variant("Editable", || Stock {
            show_total: signal(true),
            editable: true,
        })
        .variant("Read only", || Stock {
            show_total: signal(false),
            editable: false,
        });
    group
        .component("Date range picker", stay)
        .id("specialized.date-range")
        .guide("Each native date picker limits the other. The fields stack when the current window is too narrow for both.", r#"let date = |day| CivilDate { year: 2028, month: 2, day };
let range = signal(DateRangeState {
    min: date(1), start: date(12), end: date(14), max: date(29),
});
ui.date_range_picker_labeled("Check-in", "Check-out", range);"#)
        .variant("Weekend", || Stay {
            include_checkout: signal(false),
            end: 14,
        })
        .variant("Same day", || Stay {
            include_checkout: signal(true),
            end: 12,
        });
    group
        .component("Collection view", palette)
        .id("specialized.collection")
        .guide("Resize the window to reflow the grid. Keep selection in the model so it survives moves between rows.", r#"let files = VirtualSource::new(|| 100_000, |index| index, |id| *id);
let options = CollectionOptions {
    min_item_width: 144., estimated_height: 56., ..Default::default()
};
ui.collection_view("Files", options, files, |ui, id| {
    ui.text(move || format!("File {}", id.get() + 1));
});"#)
        .variant("Compact", || Palette {
            show_hex: signal(true),
            width: 112.,
        })
        .variant("Spacious", || Palette {
            show_hex: signal(false),
            width: 180.,
        });
    group
        .component("Timeline", activity)
        .id("specialized.timeline")
        .guide("Order the events in the source and give each a stable key. Describe status in text as well as with the marker.", r#"let events = signal(vec![(1, "08:10", "Received"), (2, "09:20", "Packed")]);
ui.timeline("Order history", VirtualSource::signal(events, |e| e.0), |ui, event| {
    let time = event.clone();
    ui.timeline_caption(move || time.get().1.to_owned());
    ui.text(move || event.get().2.to_owned());
});"#)
        .variant("In transit", || Activity {
            newest_first: signal(false),
            delivered: false,
        })
        .variant("Completed", || Activity {
            newest_first: signal(true),
            delivered: true,
        });
}
