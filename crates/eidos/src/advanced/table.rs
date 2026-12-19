use super::*;
use std::collections::HashMap;
mod grid;
pub use grid::*;

#[derive(Clone, Debug, PartialEq)]
pub struct TableColumn {
    label: String,
    numeric: bool,
    weight: f64,
    read_only: bool,
}
impl TableColumn {
    pub fn new(label: impl Into<String>) -> Self {
        let label = label.into();
        assert!(
            !label.trim().is_empty() && !label.contains('\0'),
            "table columns need names"
        );
        Self {
            label,
            numeric: false,
            weight: 1.,
            read_only: false,
        }
    }
    /// Compares finite numbers by value. Non-numeric text sorts after numbers in ascending order.
    pub fn numeric(mut self) -> Self {
        self.numeric = true;
        self
    }
    /// Prevents editing and pasting into this column in a data grid.
    pub fn read_only(mut self) -> Self {
        self.read_only = true;
        self
    }
    /// The initial share of the available width relative to other columns.
    pub fn weight(mut self, value: f64) -> Self {
        assert!(value.is_finite() && value > 0.);
        self.weight = value;
        self
    }
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct TableRow {
    pub key: String,
    pub cells: Vec<String>,
}
impl TableRow {
    pub fn new(key: impl Into<String>, cells: impl IntoIterator<Item = impl Into<String>>) -> Self {
        Self {
            key: key.into(),
            cells: cells.into_iter().map(Into::into).collect(),
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct TableSort {
    pub column: usize,
    pub descending: bool,
}
/// A read-only table with native drag handles and a virtualized body.
pub struct Table {
    label: String,
    columns: Vec<TableColumn>,
    rows: Signal<Vec<TableRow>>,
    selected: Signal<Option<String>>,
    sort: Signal<Option<TableSort>>,
}
impl Table {
    pub fn new(
        label: impl Into<String>,
        columns: Vec<TableColumn>,
        rows: Signal<Vec<TableRow>>,
    ) -> Self {
        assert!(!columns.is_empty(), "a table needs columns");
        Self {
            label: label.into(),
            columns,
            rows,
            selected: signal(None),
            sort: signal(None),
        }
    }
    pub fn selection(mut self, selected: Signal<Option<String>>) -> Self {
        self.selected = selected;
        self
    }
    pub fn sort(mut self, sort: Signal<Option<TableSort>>) -> Self {
        self.sort = sort;
        self
    }
}

#[derive(PartialEq, Clone)]
struct Order {
    indices: Vec<usize>,
    positions: HashMap<String, usize>,
}
impl Order {
    fn new(columns: &[TableColumn], rows: &[TableRow], sort: Option<TableSort>) -> Self {
        for row in rows {
            assert!(
                valid_key(&row.key)
                    && row.cells.len() == columns.len()
                    && row.cells.iter().all(|c| !c.contains('\0')),
                "each row needs a key and one value per column"
            );
        }
        let mut indices: Vec<_> = (0..rows.len()).collect();
        if let Some(TableSort { column, descending }) = sort {
            let numeric = columns[column].numeric;
            let numbers = numeric.then(|| {
                rows.iter()
                    .map(|r| {
                        r.cells[column]
                            .trim()
                            .parse::<f64>()
                            .ok()
                            .filter(|v| v.is_finite())
                    })
                    .collect::<Vec<_>>()
            });
            indices.sort_by(|&a, &b| {
                let text = || rows[a].cells[column].cmp(&rows[b].cells[column]);
                let order = if let Some(values) = &numbers {
                    match (values[a], values[b]) {
                        (Some(a), Some(b)) => a.total_cmp(&b),
                        (Some(_), None) => std::cmp::Ordering::Less,
                        (None, Some(_)) => std::cmp::Ordering::Greater,
                        _ => text(),
                    }
                } else {
                    text()
                };
                if descending {
                    order.reverse()
                } else {
                    order
                }
            });
        }
        let positions: HashMap<_, _> = indices
            .iter()
            .enumerate()
            .map(|(pos, i)| (rows[*i].key.clone(), pos))
            .collect();
        assert_eq!(positions.len(), rows.len(), "table keys must be unique");
        Self { indices, positions }
    }
}

struct Columns {
    specs: Vec<TableColumn>,
    splits: Vec<Signal<SplitState>>,
    sort: Signal<Option<TableSort>>,
}
impl Columns {
    fn new(specs: Vec<TableColumn>, sort: Signal<Option<TableSort>>) -> Self {
        let splits = (0..specs.len() - 1)
            .map(|i| {
                let rest = specs.len() - i - 1;
                let weight = specs[i..].iter().map(|s| s.weight).sum::<f64>();
                signal(SplitState {
                    position: specs[i].weight / weight,
                    min_first: 48.,
                    min_second: 48. * rest as f64 + 8. * (rest - 1) as f64,
                    collapsed: None,
                })
            })
            .collect();
        Self {
            specs,
            splits,
            sort,
        }
    }
    fn heading(&self, ui: &mut Ui, index: usize) {
        let name = self.specs[index].label.clone();
        let read = self.sort.clone();
        let write = read.clone();
        let title = move || match read.get() {
            Some(order) if order.column == index => {
                format!("{name}  {}", if order.descending { "↓" } else { "↑" })
            }
            _ => name.clone(),
        };
        let button = ui.button(untrack(&title), move || {
            write.update(|current| {
                let descending = current.is_some_and(|s| s.column == index && !s.descending);
                *current = Some(TableSort {
                    column: index,
                    descending,
                });
            });
        });
        button.text(title);
        let numeric = self.specs[index].numeric;
        button.style(move || {
            style! {
                button_variant: ButtonVariant::Plain, button_leading: !numeric, button_trailing: numeric,
                font_weight: 600, min_height: layout::button_target()
            }
        });
    }
    fn header(&self, ui: &mut Ui, index: usize) {
        if let Some(split) = self.splits.get(index) {
            ui.split(
                SplitAxis::Horizontal,
                split.clone(),
                Style::default(),
                |ui| self.heading(ui, index),
                |ui| self.header(ui, index + 1),
            );
        } else {
            self.heading(ui, index);
        }
    }
    fn cell(&self, ui: &mut Ui, index: usize, data: &Signal<TableRow>) {
        let read = data.clone();
        let numeric = self.specs[index].numeric;
        let tokens = ui.tokens();
        ui.column(Style::default(), |ui| {
            ui.text(move || read.with(|v| v.cells[index].clone()));
        })
        .style(move || {
            style! {padding_x:tokens.number("table/cell-inset").unwrap_or(10.).max(0.),
            align:if numeric{Align::End}else{Align::Stretch},justify:Justify::Center,grow:1}
        });
    }
    fn cells(&self, ui: &mut Ui, index: usize, render: &impl Fn(&mut Ui, usize)) {
        if let Some(split) = self.splits.get(index) {
            let first = split.clone();
            let second = split.clone();
            ui.row(style! {grow:1,shrink:1,gap:8}, |ui| {
                ui.column(Style::default(), |ui| render(ui, index))
                    .style(move || {
                        let state = first.get();
                        style! {width:state.min_first,grow:state.position,shrink:1}
                    });
                ui.column(Style::default(), |ui| self.cells(ui, index + 1, render))
                    .style(move || {
                        let state = second.get();
                        style! {width:state.min_second,grow:1.-state.position,shrink:1}
                    });
            });
        } else {
            render(ui, index);
        }
    }
    fn description(&self, row: &TableRow) -> String {
        self.specs
            .iter()
            .zip(&row.cells)
            .map(|(spec, value)| format!("{} {value}", spec.label))
            .collect::<Vec<_>>()
            .join(", ")
    }
}

impl Ui {
    /// Retains selection by row key when rows are reordered or a sort changes.
    pub fn table(&mut self, table: Table) -> Element {
        self.mount_table(table, None)
    }
    fn mount_table(&mut self, table: Table, grid: Option<grid::Options>) -> Element {
        let Table {
            label,
            columns,
            rows,
            sort,
            selected,
        } = table;
        let specs = Rc::new(Columns::new(columns, sort.clone()));
        let sort_changes = sort.clone();
        let cols = specs.clone();
        let read = rows.clone();
        let order = memo(move || read.with(|data| Order::new(&cols.specs, data, sort.get())));
        let count = rows.clone();
        let positions = order.clone();
        let lookup = order.clone();
        let at = order.clone();
        let data = rows.clone();
        let source = VirtualSource::new(
            move || {
                count.with(|_| ());
                positions.with(|v| v.indices.len())
            },
            move |i| data.with(|data| at.with(|v| data[v.indices[i]].clone())),
            |row: &TableRow| row.key.clone(),
        )
        .with_locator(move |key| lookup.with(|v| v.positions.get(key).copied()));
        let focus = RowFocus::default();
        let nav = focus.clone();
        let reset = focus.clone();
        let table = self.column(style! {height:260,min_width:0}, move |ui| {
            specs.header(ui, 0);
            let grid = grid.map(|options| {
                grid::Session::mount(
                    ui,
                    options,
                    specs.clone(),
                    rows.clone(),
                    order.clone(),
                    nav.clone(),
                )
            });
            let list = ui.named_virtual_list(
                label,
                style! {grow:1,shrink:1,min_height:0},
                VirtualOptions::default(),
                source,
                move |ui, data| {
                    if let Some(grid) = &grid {
                        grid.row(ui, data);
                        return;
                    }
                    let key = data.with(|row| row.key.clone());
                    let current = key.clone();
                    let click = key.clone();
                    let read = selected.clone();
                    let write = selected.clone();
                    let row = ui.selectable_row(
                        data.with(|row| specs.description(row)),
                        move || read.with(|v| v.as_ref() == Some(&current)),
                        move || write.set(Some(click.clone())),
                        |ui| specs.cells(ui, 0, &|ui, i| specs.cell(ui, i, &data)),
                    );
                    let tokens = ui.tokens();
                    row.style(move || {
                        let padding = tokens.number("table/row-padding").unwrap_or(7.).max(0.);
                        style! {
                            padding_x: 0, padding_y: padding, gap_x: 0, min_width: 0,
                            button_variant: ButtonVariant::Plain
                        }
                    });
                    let info = specs.clone();
                    row.item_info(move || (data.with(|v| info.description(v)), 3, false));
                    nav.register(key.clone(), &row);
                    let focus = nav.clone();
                    let order = order.clone();
                    let rows = rows.clone();
                    let selected = selected.clone();
                    row.navigation_keys(UP | DOWN, move |direction| {
                        let next = order.with(|order| {
                            let index = *order.positions.get(&key)?;
                            let next = if direction == UP {
                                index.checked_sub(1)?
                            } else {
                                index + 1
                            };
                            let source = *order.indices.get(next)?;
                            Some((next, rows.with(|data| data[source].key.clone())))
                        });
                        if let Some((index, key)) = next {
                            selected.set(Some(key.clone()));
                            focus.go(index, &key);
                        }
                    });
                },
            );

            let _ = focus.list.set(list);
        });
        let mut previous = untrack(|| sort_changes.get());
        table.retain(effect(move || {
            let next = sort_changes.get();
            if next != previous {
                previous = next;
                if let Some(list) = reset.list.get() {
                    list.scroll_to_index(0);
                }
            }
        }));
        table
    }
}
