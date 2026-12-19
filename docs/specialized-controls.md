# Specialized controls

Open **Specialized controls** in [Gallery](../examples/rust-gallery/README.md) to try the [examples](../crates/eidos-catalog/src/specialized.rs). Each example has two starting states. Use the Controls tab to change the preview while it runs.

## Data grid

Use a data grid when people edit individual cells. For a read-only list with row selection, use a [table](advanced-controls.md#table).

```rust
use eidos::{signal, DataGrid, GridCell, TableColumn, TableRow, Ui};

fn stock(ui: &mut Ui) {
    let rows = signal(vec![
        TableRow::new("paper", ["Paper", "24"]),
        TableRow::new("ink", ["Ink", "8"]),
    ]);
    let selected = signal(Some(GridCell::new("ink", 1)));
    let columns = vec![
        TableColumn::new("Supply").read_only().weight(1.5),
        TableColumn::new("Units").numeric(),
    ];
    ui.data_grid(DataGrid::new("Stock", columns, rows.clone()).selection(selected));
    ui.text(move || rows.with(|items| format!("Paper in stock: {}", items[0].cells[1])));
}
```

Give each row a unique, nonempty key and one string per column. The first column is zero. Headers sort the display without rearranging the source vector. Drag the dividers to resize columns. Use `.sort(signal)` to share the sort state. The `.numeric()` option changes comparison only. Validate edited numbers in your app.

Arrow keys move between cells in display order. Activate an editable cell to open its native text field. Return or moving focus away saves the draft. Escape cancels it. If another update changes that cell during editing, the external value wins. Use `.editable(false)` for a grid that allows cell selection and copying only.

With a cell focused, press Command-C or Command-V on Apple platforms and Ctrl+C or Ctrl+V elsewhere. Copy takes one cell. Paste accepts a rectangle of tab-separated values with one line per row. It starts at the focused cell and uses the current sort order. If the rectangle crosses a protected column, extends past the grid or has uneven rows, the whole paste is ignored. Inside the editor, native text selection and clipboard commands apply. Live device previews support the device’s text editing menu. Whole-cell clipboard commands require a local build.

## Date range picker

Keep both endpoints and their inclusive limits in one signal. A single day is valid. Civil dates have no time zone.

```rust
use eidos::{signal, CivilDate, DateRangeState, Ui};

fn stay(ui: &mut Ui) {
    let date = |day| CivilDate { year: 2028, month: 2, day };
    let range = signal(DateRangeState {
        min: date(1), start: date(12), end: date(14), max: date(29),
    });
    ui.date_range_picker_labeled("Check-in", "Check-out", range);
}
```

Use `ui.date_range_picker("Stay", range)` for the default Start and End labels. Each picker limits its choices using the other endpoint. The fields stack when two 200-unit fields and the gap no longer fit. When loading dates from another source, call `DateRangeState::validate` before setting the signal. It checks the calendar dates and `min <= start <= end <= max`.

## Collection view

Choose a minimum tile width. The collection uses its own available width to fit as many equal columns as possible, with at least one column. Only visible rows and a small margin above and below them are mounted.

```rust
use eidos::{CollectionOptions, Ui, VirtualSource};

fn files(ui: &mut Ui) {
    let files = VirtualSource::new(|| 100_000, |index| index, |id| *id);
    let options = CollectionOptions {
        min_item_width: 144., estimated_height: 56., ..Default::default()
    };
    ui.collection_view("Files", options, files, |ui, id| {
        ui.text(move || format!("File {}", id.get() + 1));
    });
}
```

Keep selection and drafts in your model, keyed by item. Resizing can move an item into another row and recreate its controls. The height estimate, overscan, `scroll_to_index` and `reveal` all use rows. For a changing dataset, use `VirtualSource::signal` or supply a key lookup with `.with_locator(...)` so the top item stays in view after a reorder. A lazy source without a lookup uses the item’s previous index.

## Timeline

Supply events in the order you want to show them. Format timestamps in the app’s locale. Use a stable event ID even when two events have the same time.

```rust
use eidos::{signal, Ui, VirtualSource};

fn history(ui: &mut Ui) {
    let events = signal(vec![(1, "08:10", "Received"), (2, "09:20", "Packed")]);
    ui.timeline("Order history", VirtualSource::signal(events, |e| e.0), |ui, event| {
        let time = event.clone();
        ui.timeline_caption(move || time.get().1.to_owned());
        ui.text(move || event.get().2.to_owned());
    });
}
```

An event can contain buttons, status text or other controls. The timeline measures each row and scrolls through the events using the same [virtual list](../crates/eidos/README.md#variable-height-virtual-lists) as the collection. Put the status in the event text so readers can understand it without seeing the marker.

## Appearance and platform behavior

Set the height of a grid, collection or timeline with `.style(|| style! {height: 320})`. Each defaults to 260 logical units. Design tokens take precedence over the corresponding options.

| Control | Tokens and defaults |
| --- | --- |
| Data grid | `table/cell-inset` 10, `table/row-padding` 7 |
| Date range | `date-range/gap` 12 |
| Collection | `collection/min-item-width` 140, `collection/gap` 12 |
| Timeline | `timeline/gap` 18, `timeline/marker` blue, `timeline/track` translucent gray, `timeline/caption` secondary text |

Eidos composes native controls inside these layouts. Keep the system focus indicator, date formatting and text editing menu available. On Apple platforms, reserve glass for [navigation and controls](platform-design.md) above the content. Keep rows, tiles and event text on a readable background.

| Platform | Checks for your app |
| --- | --- |
| macOS | Check column resizing and keyboard focus against Apple’s [lists and tables](https://developer.apple.com/design/human-interface-guidelines/lists-and-tables) guidance. Verify that text editing commands stay in the field. |
| iOS | Give each [picker](https://developer.apple.com/design/human-interface-guidelines/pickers) a distinct label. Check larger text and the software keyboard in a narrow window. |
| iPadOS | Resize a [collection](https://developer.apple.com/design/human-interface-guidelines/collections) in Split View and check [keyboard navigation](https://developer.apple.com/design/human-interface-guidelines/keyboards) with an external keyboard. |
| Android | Check the bounds in each [date dialog](https://developer.android.com/develop/ui/views/components/pickers). Test scrolling and TalkBack on recycled [list items](https://developer.android.com/develop/ui/views/layout/recyclerview). |
| Windows | Follow the [list and grid](https://learn.microsoft.com/en-us/windows/apps/develop/ui/controls/listview-and-gridview) guidance. Check focus, Narrator and contrast themes in the grid and the calendar flyouts. |
| Linux | Check GTK keyboard focus and theme contrast. Use GNOME’s [grid views](https://developer.gnome.org/hig/patterns/containers/grid-views.html) for visual choices and [list and column views](https://developer.gnome.org/hig/patterns/containers/list-column-views.html) for comparisons. |
