# Advanced controls

Open **Advanced controls** in [Gallery](../examples/rust-gallery/README.md) to try the [examples](../crates/eidos-catalog/src/advanced.rs). In **Table**, choose **10,000 rows**, select a document, then click **Pages** twice to reverse the sort. Drag a divider in the header to change the column widths.

All five controls use stable keys. Keep a record’s key when its name or position changes. Use a different key when you replace the record. Keys must be nonempty and unique within each control.

## Combobox

Use a combobox when the user needs to find one option in a list. The button opens a [popover](overlays.md#show-details-beside-a-control) with a native search field. Typing narrows the list. The Up and Down arrows move the highlight, and Return chooses the highlighted item. A search with no matches leaves the current value alone.

```rust
use eidos::{signal, Choice, ChoiceState, Ui};

fn cities(ui: &mut Ui) {
    let city = signal(ChoiceState {
        items: vec![
            Choice { key: "tbs".into(), label: "Tbilisi".into() },
            Choice { key: "vie".into(), label: "Vienna".into() },
        ],
        selected: None,
    });
    ui.combobox("Destination", city.clone());
    ui.text(move || city.get().selected.unwrap_or_else(|| "Choose a city".into()));
}
```

The search text is temporary. The value is always an option key. For free-form text, use a [search field](controls.md#search-fields). For a short list that needs no filtering, use [choice](controls.md#single-choice). If you remove the selected item, clear or change the selection in the same signal update.

## Multi-select

Use `MultiSelectState` to hold a set of selected keys. Each activation toggles one key immediately. The popover stays open so the user can filter again and add another option. Done and outside presses close the list and keep the selections.

```rust
use eidos::{signal, Choice, MultiSelectState, Ui};
use std::collections::BTreeSet;

fn teams(ui: &mut Ui) {
    let teams = signal(MultiSelectState {
        items: ["Design", "Product", "Research"].into_iter()
            .map(|name| Choice { key: name.into(), label: name.into() })
            .collect(),
        selected: BTreeSet::from(["Design".into()]),
    });
    ui.multi_select("Teams", teams.clone());
    ui.text(move || format!("{} selected", teams.with(|s| s.selected.len())));
}
```

Filtering preserves checked items hidden by the query. If the application removes an option from the underlying dataset, remove its key from the selection as well.

## Tree view

Store selection and expansion separately. A branch can stay selected when expanded, and collapsing a folder keeps the selection of a child for the next visit.

```rust
use eidos::{signal, style, TreeNode, TreeView, Ui};
use std::collections::BTreeSet;

fn workspace(ui: &mut Ui) {
    let selected = signal(None);
    let expanded = signal(BTreeSet::from(["docs".into()]));
    let tree = TreeView::new("Workspace", || vec![
        TreeNode::branch("docs", "Documents", || vec![
            TreeNode::leaf("brief", "Project brief"),
            TreeNode::leaf("notes", "Meeting notes"),
        ]),
        TreeNode::leaf("readme", "Readme"),
    ]).selection(selected.clone()).expanded(expanded);
    ui.tree_view(tree).style(|| style! { height: 280 });
    ui.text(move || selected.get().unwrap_or_else(|| "No selection".into()));
}
```

A branch calls its child builder the first time it opens. The node caches those children across collapse and expansion. Read a revision signal in the root builder and return fresh branches when the source data changes. Child builders run on the UI thread. For file or network access, [send results from a worker](../crates/eidos/README.md) and build nodes from the available data.

Click a disclosure control to toggle a branch or click a row to select it. With a row focused, Up and Down move through visible entries. Right expands a closed branch or moves to its first child. Left collapses an open branch or moves to its parent.

## Table

Each row needs one string per column. By default, sorting compares strings. Use `numeric()` for numbers so 2 comes before 10. Equal values retain their source order. Clicking a heading sorts ascending, then reverses the order with each subsequent click. The source vector stays in its original order.

```rust
use eidos::{signal, style, Table, TableColumn, TableRow, TableSort, Ui};

fn documents(ui: &mut Ui) {
    let rows = signal(vec![
        TableRow::new("brief", ["Brief", "10"]),
        TableRow::new("notes", ["Notes", "2"]),
    ]);
    let sort = signal(Some(TableSort { column: 1, descending: false }));
    let selected = signal(None);
    let table = Table::new("Documents", vec![
        TableColumn::new("Name").weight(2.),
        TableColumn::new("Pages").numeric(),
    ], rows).sort(sort).selection(selected.clone());
    ui.table(table).style(|| style! { height: 240 });
    ui.text(move || selected.get().unwrap_or_else(|| "Select a document".into()));
}
```

Column indices start at zero. Set the sort signal to `None` to return to source order. Weight divides the space left after the minimum column widths and dividers. A native divider moves the header and corresponding cells together. Up and Down follow the displayed sort order.

The table is read-only. Choose a few columns that fit the available width. For narrow layouts, put secondary fields in a [detail pane](navigation.md#split-views). Sorting builds an index over all records. The tree flattens expanded branches. Both use [virtual lists](../crates/eidos/README.md#variable-height-virtual-lists) to mount visible rows and a small buffer. Give each viewport a height or room to grow.

## Command palette

Use a command palette to make actions searchable by name and by terms people associate with them. For example, typing “print” can find **Export PDF**. Every word in the query must match the title or keywords. Results retain their declared order. Disabled commands stay visible and keyboard navigation skips them.

```rust
use eidos::{signal, CommandPalette, PaletteCommand, Ui};

fn commands(ui: &mut Ui, run: impl FnMut(String) + 'static) {
    let open = signal(false);
    let show = open.clone();
    ui.button("Run a command", move || show.set(true));
    let writable = signal(true);
    ui.command_palette(
        CommandPalette::new("Find a command").shortcut('k'),
        open,
        move || vec![
            PaletteCommand::new("new", "New document").enabled(writable.get()),
            PaletteCommand::new("export", "Export PDF").keywords("print download"),
        ],
        run,
    );
}
```

The callback receives the chosen key. Closing without a selection does not invoke a command. The optional shortcut uses Command on Apple platforms and Control elsewhere. Register the palette at the root for window-wide access, or put it inside a pane to limit the [shortcut scope](shortcuts.md). Keep a visible way to open it for touch users.

## Appearance and platform behavior

The pickers and palette combine native text editing, buttons and scrolling inside Eidos overlays. Tree and table rows use selectable content buttons. The host handles keyboard events, focus and accessibility. The controls share the [overlay tokens](overlays.md#design-tokens) and read these optional numeric tokens.

| Token | Default | Use |
| --- | ---: | --- |
| `search/results-height` | 260 | Maximum height of a results list, also limited by the viewport |
| `tree/indent` | 16 | Indent for each visible level, capped at ten steps |
| `table/cell-inset` | 10 | Horizontal space inside a cell |
| `table/row-padding` | 7 | Vertical space above and below the row content |

| Platform | Design checks |
| --- | --- |
| macOS | Follow Apple’s [combo box](https://developer.apple.com/design/human-interface-guidelines/combo-boxes) and [list and table](https://developer.apple.com/design/human-interface-guidelines/lists-and-tables) guidance. Check keyboard traversal, column resizing and Return while the search field has focus. |
| iOS | Use short labels and keep the current choice visible. Test the [search field](https://developer.apple.com/design/human-interface-guidelines/search-fields) with the software keyboard and larger text. |
| iPadOS | Check [hardware keyboard commands](https://developer.apple.com/design/human-interface-guidelines/keyboards), pointer interaction and selection at different window widths. |
| Android | Check [search](https://developer.android.com/develop/ui/views/search) and system Back. Keep list rows easy to tap and verify selection with TalkBack. |
| Windows | Use the [combo box](https://learn.microsoft.com/en-us/windows/apps/develop/ui/controls/combo-box) and [tree view](https://learn.microsoft.com/en-us/windows/apps/develop/ui/controls/tree-view) conventions. Check focus indicators, arrow traversal and Narrator. |
| Linux | Follow GNOME’s [search](https://developer.gnome.org/hig/patterns/nav/search.html) and [list and column view](https://developer.gnome.org/hig/patterns/containers/list-column-views.html) guidance. Check GTK focus, keyboard activation and theme contrast. |
