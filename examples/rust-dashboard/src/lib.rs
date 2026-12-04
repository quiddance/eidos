use eidos::{batch, memo, signal, ui, Memo, Signal, Style, Ui};

#[derive(Clone, PartialEq, Debug)]
struct Account {
    id: u32,
    name: String,
    owner: String,
    monthly: u32,
    active: bool,
}
#[derive(Clone, Copy, PartialEq)]
enum Sort {
    Name,
    Monthly,
}
#[derive(Clone, Copy, PartialEq)]
enum Tab {
    Overview,
    Accounts,
}
#[derive(Clone, PartialEq)]
struct Summary {
    count: usize,
    active: usize,
    monthly: u32,
}

fn seed_accounts() -> Vec<Account> {
    [
        "Alder Studio",
        "Birch Works",
        "Cedar House",
        "Dahlia Labs",
        "Elm Systems",
        "Fern Press",
        "Grove Design",
        "Hazel Tools",
        "Iris Media",
        "Juniper Cloud",
        "Kestrel Data",
        "Linden Books",
    ]
    .into_iter()
    .enumerate()
    .map(|(index, name)| Account {
        id: index as u32 + 1,
        name: name.into(),
        owner: ["Ada", "Grace", "Linus"][index % 3].into(),
        monthly: 120 + index as u32 * 45,
        active: index % 4 != 0,
    })
    .collect()
}
fn visible_accounts(
    records: &[Account],
    query: &str,
    active_only: bool,
    sort: Sort,
) -> Vec<Account> {
    let query = query.trim().to_lowercase();
    let mut visible: Vec<_> = records
        .iter()
        .filter(|account| {
            (!active_only || account.active)
                && (account.name.to_lowercase().contains(&query)
                    || account.owner.to_lowercase().contains(&query))
        })
        .collect();
    visible.sort_by(|a, b| match sort {
        Sort::Name => a.name.cmp(&b.name).then(a.id.cmp(&b.id)),
        Sort::Monthly => b.monthly.cmp(&a.monthly).then(a.id.cmp(&b.id)),
    });
    visible.into_iter().cloned().collect()
}
fn summarize(records: &[Account]) -> Summary {
    Summary {
        count: records.len(),
        active: records.iter().filter(|a| a.active).count(),
        monthly: records.iter().map(|a| a.monthly).sum(),
    }
}

#[derive(Clone)]
struct Dashboard {
    records: Signal<Vec<Account>>,
    query: Signal<String>,
    active_only: Signal<bool>,
    sort: Signal<Sort>,
    tab: Signal<Tab>,
    selected: Signal<Option<u32>>,
    visible: Memo<Vec<Account>>,
    summary: Memo<Summary>,
}
impl Dashboard {
    fn new() -> Self {
        let records = signal(seed_accounts());
        let query = signal(String::new());
        let active_only = signal(false);
        let sort = signal(Sort::Name);
        let rows = records.clone();
        let search = query.clone();
        let only = active_only.clone();
        let order = sort.clone();
        let visible = memo(move || {
            rows.with(|rows| visible_accounts(rows, &search.get(), only.get(), order.get()))
        });
        let rows = records.clone();
        let summary = memo(move || rows.with(|rows| summarize(rows)));
        Self {
            records,
            query,
            active_only,
            sort,
            tab: signal(Tab::Overview),
            selected: signal(None),
            visible,
            summary,
        }
    }
    fn add(&self) {
        self.records.update(|rows| {
            let id = rows.iter().map(|row| row.id).max().unwrap_or(0) + 1;
            rows.push(Account {
                id,
                name: format!("New account {id}"),
                owner: "Unassigned".into(),
                monthly: 100,
                active: true,
            });
        });
    }
    fn refresh(&self) {
        batch(|| {
            self.records.update(|rows| {
                for row in rows {
                    row.monthly += 10;
                }
            });
            self.query.set(String::new());
            self.active_only.set(false);
        });
    }
    fn remove_selected(&self) {
        if let Some(id) = self.selected.get() {
            batch(|| {
                self.records.update(|rows| rows.retain(|row| row.id != id));
                self.selected.set(None);
            });
        }
    }
}

fn overview(ui: &mut Ui, model: Dashboard) {
    let summary = model.summary.clone();
    ui.text(move || {
        let total = summary.get();
        format!(
            "{} accounts / {} active / ${} monthly",
            total.count, total.active, total.monthly
        )
    });
    ui.text(|| "Local sample records. All changes stay in this app instance.".into());
    let update = model.clone();
    ui.button("Apply monthly update (+$10 each)", move || update.refresh());
    ui.button("Reset sample records", move || {
        batch(|| {
            model.records.set(seed_accounts());
            model.selected.set(None);
        })
    });
}

fn account_details(ui: &mut Ui, model: Dashboard) {
    let selection = model.selected.clone();
    let detail = model.clone();
    ui.show_when(
        move || selection.get().is_some(),
        move |ui| {
            let data = detail.clone();
            ui.text(move || {
                data.records.with(|rows| {
                    rows.iter()
                        .find(|row| Some(row.id) == data.selected.get())
                        .map(|row| {
                            format!(
                                "Selected: {} / owner {} / ${} / {}",
                                row.name,
                                row.owner,
                                row.monthly,
                                if row.active { "active" } else { "paused" }
                            )
                        })
                        .unwrap_or_else(|| "Account removed".into())
                })
            });
            ui.column(
                Style {
                    gap: 8.,
                    ..Style::default()
                },
                |ui| {
                    let data = detail.clone();
                    ui.button("Toggle selected status", move || {
                        let selected = data.selected.get();
                        data.records.update(|rows| {
                            if let Some(row) = rows.iter_mut().find(|row| Some(row.id) == selected)
                            {
                                row.active = !row.active;
                            }
                        });
                    });
                    let data = detail.clone();
                    ui.button("Remove selected account", move || data.remove_selected());
                    let selection = detail.selected.clone();
                    ui.button("Close details", move || selection.set(None));
                },
            );
        },
    );
}

fn accounts(ui: &mut Ui, model: Dashboard) {
    ui.input("Search accounts or owners", model.query.clone());
    ui.toggle("Active accounts only", model.active_only.clone());
    ui.column(
        Style {
            gap: 8.,
            ..Style::default()
        },
        |ui| {
            let order = model.sort.clone();
            ui.button("Sort by name", move || order.set(Sort::Name));
            let order = model.sort.clone();
            ui.button("Sort by monthly", move || order.set(Sort::Monthly));
            let data = model.clone();
            ui.button("Add account", move || data.add());
        },
    );
    let rows = model.visible.clone();
    ui.text(move || format!("{} matching accounts", rows.get().len()));
    let rows = model.visible.clone();
    ui.show_when(
        move || rows.get().is_empty(),
        |ui| {
            ui.text(|| "No accounts match this search.".into());
        },
    );
    ui.scroll(
        Style {
            height: Some(330.),
            gap: 8.,
            ..Style::default()
        },
        |ui| {
            let rows = model.visible.clone();
            let data = model.clone();
            ui.for_each_keyed(
                move || rows.get(),
                |account| account.id,
                move |ui, account| {
                    let id = account.get().id;
                    ui.column(
                        Style {
                            gap: 8.,
                            ..Style::default()
                        },
                        |ui| {
                            ui.text(move || {
                                let row = account.get();
                                format!(
                                    "{} / {} / ${} / {}",
                                    row.name,
                                    row.owner,
                                    row.monthly,
                                    if row.active { "active" } else { "paused" }
                                )
                            });
                            let selection = data.selected.clone();
                            ui.button(format!("Details #{id}"), move || selection.set(Some(id)));
                        },
                    );
                },
            );
        },
    );
    account_details(ui, model);
}

pub fn app() -> Ui {
    let mut ui = Ui::new("Eidos Accounts", "dev.eidos.dashboard", 920., 760.);
    let model = Dashboard::new();
    ui!(ui,
        column(padding: 16, gap: 12, grow: 1) {
            text(|| "Accounts dashboard".into());
            row(gap: 8) {
                rust {
                    let tab = model.tab.clone(); ui.button("Overview", move || tab.set(Tab::Overview));
                    let tab = model.tab.clone(); ui.button("Accounts", move || tab.set(Tab::Accounts));
                }
            }
            scroll(grow: 1, gap: 12) {
                rust {
                    let tab = model.tab.clone(); let data = model.clone();
                    ui.show_when(move || tab.get() == Tab::Overview, move |ui| overview(ui, data.clone()));
                    let tab = model.tab.clone(); let data = model.clone();
                    ui.show_when(move || tab.get() == Tab::Accounts, move |ui| accounts(ui, data.clone()));
                }
            }
        }
    );
    ui
}
eidos::app!(app);

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn search_matches_trimmed_case_insensitive_owner_and_name() {
        let rows = seed_accounts();
        assert_eq!(
            visible_accounts(&rows, "  aLdEr ", false, Sort::Name)
                .iter()
                .map(|a| a.id)
                .collect::<Vec<_>>(),
            vec![1]
        );
        assert_eq!(
            visible_accounts(&rows, "GRACE", false, Sort::Name)
                .iter()
                .map(|a| a.id)
                .collect::<Vec<_>>(),
            vec![2, 5, 8, 11]
        );
        assert_eq!(
            visible_accounts(&rows, "missing", false, Sort::Name),
            Vec::<Account>::new()
        );
    }
    #[test]
    fn active_filter_and_sort_are_deterministic() {
        let mut rows = seed_accounts();
        rows[0].monthly = rows[1].monthly;
        let ids: Vec<_> = visible_accounts(&rows, "", true, Sort::Monthly)
            .iter()
            .map(|a| a.id)
            .collect();
        assert_eq!(ids[0], 12);
        assert_eq!(ids.len(), 9);
        assert!(!ids.contains(&1));
        let mut tied = rows[..2].to_vec();
        tied.reverse();
        assert_eq!(
            visible_accounts(&tied, "", false, Sort::Monthly)
                .iter()
                .map(|a| a.id)
                .collect::<Vec<_>>(),
            vec![1, 2]
        );
    }
    #[test]
    fn batched_refresh_and_selection_removal_update_derived_models() {
        let model = Dashboard::new();
        let before = model.summary.get();
        model.query.set("Alder".into());
        model.active_only.set(true);
        model.refresh();
        assert_eq!(model.visible.get().len(), 12);
        assert_eq!(model.summary.get().monthly, before.monthly + 120);
        model.selected.set(Some(2));
        model.remove_selected();
        assert_eq!(model.selected.get(), None);
        assert_eq!(model.records.get().len(), 11);
        model.add();
        assert_eq!(model.records.get().last().unwrap().id, 13);
    }
    #[test]
    fn factory_builds_overview_from_real_state() {
        assert!(app()
            .inspect()
            .iter()
            .any(|node| node.text == "12 accounts / 9 active / $4410 monthly"));
    }
}

#[cfg(test)]
mod interaction_tests {
    use super::*;
    fn click(app: &mut Ui, label: &str) {
        let id = app
            .inspect()
            .into_iter()
            .find(|node| node.kind == 3 && node.text == label)
            .expect(label)
            .id;
        assert_eq!(
            unsafe { eidos::eidos_ui_event(app, id, 0, eidos::Bytes::default(), 0) },
            1
        );
    }
    fn has(app: &Ui, value: &str) {
        assert!(
            app.inspect().iter().any(|node| node.text == value),
            "missing {value}"
        );
    }
    #[test]
    fn native_events_update_rows_tabs_details_and_filters() {
        let mut app = app();
        click(&mut app, "Accounts");
        click(&mut app, "Details #2");
        has(&app, "Selected: Birch Works / owner Grace / $165 / active");
        click(&mut app, "Toggle selected status");
        has(&app, "Birch Works / Grace / $165 / paused");
        click(&mut app, "Sort by monthly");
        has(&app, "Selected: Birch Works / owner Grace / $165 / paused");
        click(&mut app, "Overview");
        click(&mut app, "Apply monthly update (+$10 each)");
        click(&mut app, "Accounts");
        has(&app, "Birch Works / Grace / $175 / paused");
        let input = app
            .inspect()
            .into_iter()
            .find(|node| node.kind == 4)
            .unwrap()
            .id;
        let query = "Grace";
        assert_eq!(
            unsafe {
                eidos::eidos_ui_event(
                    &mut app,
                    input,
                    1,
                    eidos::Bytes {
                        data: query.as_ptr(),
                        len: query.len(),
                    },
                    0,
                )
            },
            1
        );
        has(&app, "4 matching accounts");
        click(&mut app, "Remove selected account");
        has(&app, "3 matching accounts");
    }
}
