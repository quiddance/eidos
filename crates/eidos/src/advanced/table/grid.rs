use super::*;

/// A stable row key and a zero-based column in declaration order.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct GridCell {
    pub row: String,
    pub column: usize,
}
impl GridCell {
    pub fn new(row: impl Into<String>, column: usize) -> Self {
        Self {
            row: row.into(),
            column,
        }
    }
    fn key(&self) -> String {
        format!("{}:{}", self.column, self.row)
    }
}

/// A virtual table with cell selection and single-line native editors.
pub struct DataGrid {
    table: Table,
    options: Options,
}
pub(super) struct Options {
    selection: Signal<Option<GridCell>>,
    editable: bool,
}
impl DataGrid {
    pub fn new(
        label: impl Into<String>,
        columns: Vec<TableColumn>,
        rows: Signal<Vec<TableRow>>,
    ) -> Self {
        Self {
            table: Table::new(label, columns, rows),
            options: Options {
                selection: signal(None),
                editable: true,
            },
        }
    }
    pub fn selection(mut self, selection: Signal<Option<GridCell>>) -> Self {
        self.options.selection = selection;
        self
    }
    pub fn sort(mut self, sort: Signal<Option<TableSort>>) -> Self {
        self.table.sort = sort;
        self
    }
    pub fn editable(mut self, editable: bool) -> Self {
        self.options.editable = editable;
        self
    }
}

impl Ui {
    /// Activate a cell to edit it. Return and focus loss save the draft, Escape discards it.
    pub fn data_grid(&mut self, grid: DataGrid) -> Element {
        self.mount_table(grid.table, Some(grid.options))
    }
}

pub(super) struct Session {
    options: Options,
    columns: Rc<Columns>,
    rows: Signal<Vec<TableRow>>,
    order: Memo<Order>,
    nav: RowFocus,
    focused: Signal<Option<GridCell>>,
    editing: Signal<Option<GridCell>>,
    draft: Signal<String>,
    original: RefCell<String>,
    revision: Cell<u64>,
}

impl Session {
    pub(super) fn mount(
        ui: &mut Ui,
        options: Options,
        columns: Rc<Columns>,
        rows: Signal<Vec<TableRow>>,
        order: Memo<Order>,
        nav: RowFocus,
    ) -> Rc<Self> {
        let grid = Rc::new(Self {
            options,
            columns,
            rows,
            order,
            nav,
            focused: signal(None),
            editing: signal(None),
            draft: signal(String::new()),
            original: RefCell::default(),
            revision: Cell::new(0),
        });
        let owner = Element {
            inner: Rc::downgrade(&ui.inner),
            id: ui.parent,
        };
        let model = grid.clone();
        owner.retain(effect(move || {
            model.order.with(|order| {
                untrack(|| {
                    // An offscreen draft may survive virtualization, but must never
                    // be applied to a new record reusing a removed row's key.
                    if model.editing.with(|v| {
                        v.as_ref()
                            .is_some_and(|cell| !order.positions.contains_key(&cell.row))
                    }) {
                        model.editing.set(None);
                    }
                })
            });
        }));
        // The live device receiver owns its clipboard. Its remote app process
        // cannot issue system requests on behalf of the device.
        if option_env!("EIDOS_PREVIEW_PLATFORM").is_none() {
            grid.clipboard(ui, &owner);
        }
        grid
    }
    fn editable(&self, column: usize) -> bool {
        self.options.editable && self.columns.specs.get(column).is_some_and(|c| !c.read_only)
    }
    fn position(&self, cell: &GridCell) -> Option<usize> {
        self.order.with(|o| o.positions.get(&cell.row).copied())
    }
    fn source(&self, cell: &GridCell) -> Option<usize> {
        self.order
            .with(|o| Some(o.indices[*o.positions.get(&cell.row)?]))
    }
    fn navigate(&self, cell: &GridCell, direction: u8) {
        let Some(mut index) = self.position(cell) else {
            return;
        };
        let mut column = cell.column;
        match direction {
            UP if index > 0 => index -= 1,
            DOWN => index += 1,
            LEFT if column > 0 => column -= 1,
            RIGHT if column + 1 < self.columns.specs.len() => column += 1,
            _ => return,
        }
        let Some(source) = self.order.with(|o| o.indices.get(index).copied()) else {
            return;
        };
        let next = self
            .rows
            .with(|rows| GridCell::new(rows[source].key.clone(), column));
        self.options.selection.set(Some(next.clone()));
        self.nav.go(index, &next.key());
    }
    fn activate(&self, cell: &GridCell) {
        batch(|| {
            self.finish(true, false);
            self.options.selection.set(Some(cell.clone()));
            if self.editable(cell.column) {
                let Some(i) = self.source(cell) else { return };
                let value = self.rows.with(|rows| rows[i].cells[cell.column].clone());
                self.original.replace(value.clone());
                self.draft.set(value);
                self.editing.set(Some(cell.clone()));
            } else if let Some(index) = self.position(cell) {
                self.nav.go(index, &cell.key());
            }
        });
    }
    fn finish(&self, save: bool, restore: bool) {
        let Some(cell) = self.editing.get() else {
            return;
        };
        batch(|| {
            self.editing.set(None);
            if save {
                let Some(i) = self.source(&cell) else { return };
                let draft = self.draft.get();
                let original = self.original.borrow();
                if draft != *original
                    && !draft.contains('\0')
                    && self
                        .rows
                        .with(|rows| rows[i].cells[cell.column] == *original)
                {
                    self.rows.update(|rows| rows[i].cells[cell.column] = draft);
                }
            }
        });
        if restore {
            // A commit can move this row outside the mounted window.
            if let Some(index) = self.position(&cell) {
                self.nav.go(index, &cell.key());
            }
        }
    }
    pub(super) fn row(self: &Rc<Self>, ui: &mut Ui, data: Signal<TableRow>) {
        let key = data.with(|r| r.key.clone());
        self.columns.cells(ui, 0, &|ui, column| {
            let cell = GridCell::new(key.clone(), column);
            if !self.editable(column) {
                self.button(ui, cell, data.clone());
                return;
            }
            let editing = self.editing.clone();
            let target = cell.clone();
            let active = memo(move || editing.with(|v| v.as_ref() == Some(&target)));
            let read = active.clone();
            let grid = self.clone();
            let row = data.clone();
            let target = cell.clone();
            ui.show_when(
                move || !read.get(),
                move |ui| grid.button(ui, target.clone(), row.clone()),
            );
            let grid = self.clone();
            ui.show_when(
                move || active.get(),
                move |ui| grid.editor(ui, cell.clone()),
            );
        });
    }
    fn button(self: &Rc<Self>, ui: &mut Ui, cell: GridCell, data: Signal<TableRow>) {
        let column = cell.column;
        let name = self.columns.specs[column].label.clone();
        let read = data.clone();
        let label = move || read.with(|r| format!("{name}: {}", r.cells[column]));
        let selected = self.options.selection.clone();
        let target = cell.clone();
        let click = self.clone();
        let current = cell.clone();
        let button = ui.selectable_row(
            label(),
            move || selected.with(|v| v.as_ref() == Some(&target)),
            move || click.activate(&current),
            |ui| self.columns.cell(ui, column, &data),
        );
        let tokens = ui.tokens();
        button.style(move || {
            style! {min_height:layout::button_target(), padding_x:0, padding_y:tokens.number("table/row-padding").unwrap_or(7.).max(0.), min_width:0, button_variant:ButtonVariant::Plain}
        });
        button.item_info(move || (label(), 3, false));
        self.nav.register(cell.key(), &button);
        let grid = self.clone();
        let target = cell.clone();
        button.navigation_keys(UP | DOWN | LEFT | RIGHT, move |direction| {
            grid.navigate(&target, direction)
        });
        let focused = button.focused();
        let grid = self.clone();
        let target = cell.clone();
        button.retain(effect(move || {
            let has_focus = focused.get();
            untrack(|| {
                if has_focus {
                    grid.focused.set(Some(target.clone()));
                } else if grid.focused.with(|v| v.as_ref() == Some(&target)) {
                    grid.focused.set(None);
                }
            });
        }));
        let owner = self.focused.clone();
        let target = cell.clone();
        on_cleanup(move || {
            untrack(|| {
                if owner.with(|v| v.as_ref() == Some(&target)) {
                    owner.set(None)
                }
            })
        });
    }
    fn editor(self: &Rc<Self>, ui: &mut Ui, cell: GridCell) {
        let input = ui.input(
            self.columns.specs[cell.column].label.clone(),
            self.draft.clone(),
        );
        input.style(|| style! {min_width:0, min_height:layout::button_target()});
        let save = self.clone();
        input.on_submit(move || save.finish(true, true));
        let focused = input.focused();
        let read = focused.clone();
        let grid = self.clone();
        ui.shortcut(
            move || Shortcut {
                key: ShortcutKey::Escape,
                modifiers: ShortcutModifiers::None,
                label: "Cancel edit".into(),
                enabled: read.get(),
                editing: ShortcutEditing::AllowInTextInput,
            },
            move || grid.finish(false, true),
        );
        let grid = self.clone();
        let mut acquired = false;
        input.retain(effect(move || {
            if focused.get() {
                acquired = true;
            } else if acquired {
                untrack(|| {
                    if grid.editing.with(|v| v.as_ref() == Some(&cell)) {
                        grid.finish(true, false)
                    }
                });
            }
        }));
        input.request_focus();
    }
    fn clipboard(self: &Rc<Self>, ui: &mut Ui, owner: &Element) {
        let system = ui.system();
        let grid = self.clone();
        owner.retain(effect(move || {
            grid.rows.with(|_| ());
            grid.columns.sort.get();
            grid.options.selection.with(|_| ());
            grid.focused.with(|_| ());
            grid.editing.with(|_| ());
            grid.revision.set(grid.revision.get().wrapping_add(1));
        }));
        for (key, label) in [('c', "Copy cell"), ('v', "Paste cells")] {
            let grid = self.clone();
            let action = self.clone();
            let system = system.clone();
            ui.shortcut(
                move || Shortcut {
                    key: ShortcutKey::Character(key),
                    modifiers: ShortcutModifiers::Primary,
                    label: label.into(),
                    editing: ShortcutEditing::OutsideTextInput,
                    enabled: grid.editing.with(Option::is_none)
                        && grid.focused.with(|cell| {
                            cell.as_ref()
                                .is_some_and(|c| key == 'c' || grid.editable(c.column))
                        }),
                },
                move || {
                    let Some(cell) = action.focused.get() else {
                        return;
                    };
                    if key == 'c' {
                        if let Some(index) = action.source(&cell) {
                            let text = action
                                .rows
                                .with(|rows| rows[index].cells[cell.column].clone());
                            let _ = system.write_clipboard_text(text, |_| {});
                        }
                    } else {
                        let revision = action.revision.get();
                        let target = action.clone();
                        let _ = system.read_clipboard_text(move |result| {
                            if let Ok(Some(text)) = result {
                                if target.revision.get() == revision {
                                    target.paste(&cell, &text);
                                }
                            }
                        });
                    }
                },
            );
        }
    }

    // Resolve all destinations in display order before changing any sort keys.
    fn paste(&self, cell: &GridCell, text: &str) {
        let Some(first) = self.position(cell) else {
            return;
        };
        if text.contains('\0') {
            return;
        }
        let text = text.strip_suffix('\n').unwrap_or(text);
        let lines = text.split('\n').map(|s| s.strip_suffix('\r').unwrap_or(s));
        let width = lines.clone().next().unwrap().split('\t').count();
        if width > self.columns.specs.len().saturating_sub(cell.column)
            || !(cell.column..cell.column + width).all(|i| self.editable(i))
        {
            return;
        }
        let mut writes = Vec::new();
        for (i, line) in lines.enumerate() {
            let Some(index) = self.order.with(|o| o.indices.get(first + i).copied()) else {
                return;
            };
            if line.contains('\r') || line.split('\t').count() != width {
                return;
            }
            writes.push((index, line));
        }
        self.rows.update(|rows| {
            for (index, line) in writes {
                for (offset, value) in line.split('\t').enumerate() {
                    rows[index].cells[cell.column + offset] = value.to_owned();
                }
            }
        });
    }
}
