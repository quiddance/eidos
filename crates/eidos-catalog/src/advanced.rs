//! Filter options, browse nested folders and sort a virtualized table.
use eidos::{
    signal, style, Align, Choice, ChoiceState, CommandPalette, MultiSelectState, PaletteCommand,
    Signal, Table, TableColumn, TableRow, TableSort, TreeNode, TreeView, Ui,
};
use eidos_story::{Collection, StoryProps};

fn choices(labels: &[&str]) -> Vec<Choice> {
    labels
        .iter()
        .map(|name| Choice {
            key: name.to_string(),
            label: name.to_string(),
        })
        .collect()
}

fn centered(ui: &mut Ui, build: impl FnOnce(&mut Ui)) {
    ui.column(
        style! {align_self:Align::Center,gap:12,max_width:310},
        build,
    );
}

fn caption(ui: &mut Ui, read: impl Fn() -> String + 'static) {
    ui.text(read)
        .style(|| style! {font_size:13,opacity:0.76,align_self:Align::Center});
}

#[derive(StoryProps)]
struct Destination {
    enabled: Signal<bool>,
    #[story(skip)]
    city: Option<&'static str>,
}

fn destination(ui: &mut Ui, props: &Destination) {
    let selected = signal(ChoiceState {
        items: choices(&[
            "Amsterdam",
            "Athens",
            "Berlin",
            "Lisbon",
            "Oslo",
            "Paris",
            "Tallinn",
            "Tbilisi",
            "Vienna",
            "Yerevan",
        ]),
        selected: props.city.map(String::from),
    });
    let enabled = props.enabled.clone();
    centered(ui, |ui| {
        ui.combobox("Destination", selected.clone())
            .style(move || style! {enabled:enabled.get()});
        caption(ui, move || {
            selected.with(|s| {
                s.selected.as_ref().map_or_else(
                    || "Choose a city".into(),
                    |name| format!("Next stop · {name}"),
                )
            })
        });
    });
}

#[derive(StoryProps)]
struct Filters {
    enabled: Signal<bool>,
    #[story(skip)]
    initial: &'static [&'static str],
}

fn filters(ui: &mut Ui, props: &Filters) {
    let tags = signal(MultiSelectState {
        items: choices(&[
            "Design",
            "Engineering",
            "Finance",
            "Operations",
            "Product",
            "Research",
            "Support",
        ]),
        selected: props.initial.iter().map(|s| s.to_string()).collect(),
    });
    let enabled = props.enabled.clone();
    centered(ui, |ui| {
        ui.multi_select("Teams", tags.clone())
            .style(move || style! {enabled:enabled.get()});
        caption(ui, move || {
            tags.with(|s| {
                if s.selected.is_empty() {
                    "All teams".into()
                } else {
                    s.selected.iter().cloned().collect::<Vec<_>>().join(" · ")
                }
            })
        });
    });
}

#[derive(StoryProps)]
struct Folders {
    include_archive: Signal<bool>,
    #[story(skip)]
    expanded: bool,
}

fn folders(ui: &mut Ui, props: &Folders) {
    let selected = signal(None);
    let archive = props.include_archive.clone();
    let expanded = if props.expanded {
        vec!["work".to_owned(), "brand".to_owned()]
    } else {
        vec![]
    };
    let tree = TreeView::new("Workspace", move || {
        let mut roots = vec![
            TreeNode::branch("work", "Projects", || {
                vec![
                    TreeNode::branch("brand", "Brand identity", || {
                        vec![
                            TreeNode::leaf("colors", "Palette"),
                            TreeNode::leaf("fonts", "Typography"),
                        ]
                    }),
                    TreeNode::leaf("brief", "Project brief"),
                ]
            }),
            TreeNode::branch("personal", "Personal", || {
                vec![
                    TreeNode::leaf("travel", "Travel journal"),
                    TreeNode::leaf("plans", "Reading list"),
                ]
            }),
        ];
        if archive.get() {
            roots.push(TreeNode::branch("archive", "Archive", || {
                vec![TreeNode::leaf("old", "Previous releases")]
            }));
        }
        roots
    })
    .expanded(signal(expanded.into_iter().collect()))
    .selection(selected);
    ui.tree_view(tree).style(|| style! {height:222});
}

#[derive(StoryProps)]
struct Records {
    show_archived: Signal<bool>,
    #[story(skip)]
    large: bool,
}
fn records(ui: &mut Ui, props: &Records) {
    let large = props.large;
    let archive = props.show_archived.clone();
    let rows = signal(Vec::new());
    let write = rows.clone();
    // Build the model when the filter changes. Scrolling reuses the same records.
    let _filter = eidos::effect(move || {
        let include = archive.get();
        let mut data = vec![];
        let names = [
            "Field notes",
            "Brand guide",
            "Release plan",
            "Design review",
            "Travel journal",
            "Studio brief",
            "Research",
        ];
        let mut add = |i: usize, name: String| {
            if !include && i % 5 == 4 {
                return;
            }
            data.push(TableRow::new(
                i.to_string(),
                [
                    name,
                    (2 + (i * 31) % 91).to_string(),
                    if i % 5 == 4 { "Filed" } else { "Open" }.to_string(),
                ],
            ));
        };
        if large {
            for i in 0..10_000 {
                add(i, format!("Report {:05}", i + 1));
            }
        } else {
            for (i, name) in names.into_iter().enumerate() {
                add(i, name.into());
            }
        }
        write.set(data);
    });
    let count = rows.clone();
    let selected = signal(None);
    let table = Table::new(
        "Documents",
        vec![
            TableColumn::new("Document").weight(3.2),
            TableColumn::new("Pages").numeric().weight(1.6),
            TableColumn::new("Status").weight(1.2),
        ],
        rows,
    )
    .selection(selected.clone())
    .sort(signal(Some(TableSort {
        column: 0,
        descending: false,
    })));
    ui.table(table).style(|| style! {height:220});
    ui.column(style! {height:10}, |_| {});
    caption(ui, move || {
        let count_rows = count.with(Vec::len);
        let total = if count_rows < 1_000 {
            count_rows.to_string()
        } else {
            format!("{},{:03}", count_rows / 1_000, count_rows % 1_000)
        };
        if selected.with(|v| {
            v.as_ref()
                .is_some_and(|key| count.with(|rows| rows.iter().any(|r| &r.key == key)))
        }) {
            format!("{total} documents · 1 selected")
        } else {
            format!("{total} documents")
        }
    });
}

#[derive(StoryProps)]
struct Commands {
    writable: Signal<bool>,
    last_action: Signal<String>,
}
fn palette(ui: &mut Ui, props: &Commands) {
    let open = signal(false);
    let show = open.clone();
    let last = props.last_action.clone();
    centered(ui, |ui| {
        ui.button("Run a command", move || show.set(true));
        caption(ui, move || last.get());
    });
    let enabled = props.writable.clone();
    let last = props.last_action.clone();
    ui.command_palette(
        CommandPalette::new("Find a command").shortcut('k'),
        open,
        move || {
            vec![
                PaletteCommand::new("new", "New document")
                    .keywords("create blank")
                    .enabled(enabled.get()),
                PaletteCommand::new("open", "Open recent").keywords("history files"),
                PaletteCommand::new("share", "Copy link").keywords("share URL"),
                PaletteCommand::new("export", "Export PDF").keywords("download print"),
                PaletteCommand::new("settings", "Preferences").keywords("settings theme"),
            ]
        },
        move |key| {
            let action = match key.as_str() {
                "new" => "New document",
                "open" => "Open recent",
                "share" => "Copy link",
                "export" => "Export PDF",
                _ => "Preferences",
            };
            last.set(format!("Selected · {action}"));
        },
    );
}

pub fn register(group: &mut Collection) {
    group
        .component("Combobox", destination)
        .id("advanced.combobox")
        .guide("Type to filter, then use the arrow keys and Return to choose a matching item. The model stores its stable key.", r#"let city = signal(ChoiceState {
    items: vec![
        Choice { key: "tbs".into(), label: "Tbilisi".into() },
        Choice { key: "vie".into(), label: "Vienna".into() },
    ],
    selected: None,
});
ui.combobox("Destination", city.clone());
ui.text(move || city.get().selected.unwrap_or_else(|| "Choose a city".into()));"#)
        .variant("Empty", || Destination {
            enabled: signal(true),
            city: None,
        })
        .variant("Selected", || Destination {
            enabled: signal(true),
            city: Some("Tbilisi"),
        });
    group
        .component("Multi-select", filters)
        .id("advanced.multi-select")
        .guide(
            "Keep selections by key while filtering. Press Done to return to the calling view.",
            r#"use std::collections::BTreeSet;
let teams = signal(MultiSelectState {
    items: ["Design", "Product", "Research"].into_iter()
        .map(|name| Choice { key: name.into(), label: name.into() })
        .collect(),
    selected: BTreeSet::from(["Design".into()]),
});
ui.multi_select("Teams", teams.clone());
ui.text(move || format!("{} selected", teams.with(|s| s.selected.len())));"#,
        )
        .variant("Two teams", || Filters {
            enabled: signal(true),
            initial: &["Design", "Product"],
        })
        .variant("Empty", || Filters {
            enabled: signal(true),
            initial: &[],
        });
    group
        .component("Tree view", folders)
        .id("advanced.tree")
        .guide("Use Left and Right to collapse and expand branches. Load children on demand and keep keys unique across the tree.", r#"use std::collections::BTreeSet;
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
ui.text(move || selected.get().unwrap_or_else(|| "No selection".into()));"#)
        .variant("Expanded", || Folders {
            include_archive: signal(true),
            expanded: true,
        })
        .variant("Collapsed", || Folders {
            include_archive: signal(false),
            expanded: false,
        });
    group
        .component("Table", records)
        .id("advanced.table")
        .guide("Activate a heading to sort or drag the divider to resize. Up and Down move the selection in display order.", r#"let rows = signal(vec![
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
ui.text(move || selected.get().unwrap_or_else(|| "Select a document".into()));"#)
        .variant("Documents", || Records {
            show_archived: signal(true),
            large: false,
        })
        .variant("10,000 rows", || Records {
            show_archived: signal(true),
            large: true,
        });
    group
        .component("Command palette", palette)
        .id("advanced.palette")
        .guide("Use Command-K on Apple platforms or Ctrl+K elsewhere. Include a visible trigger for touch and pen input.", r#"let run = |key: String| println!("{key}");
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
);"#)
        .variant("Editor", || Commands {
            writable: signal(true),
            last_action: signal("No command selected".into()),
        })
        .variant("Read only", || Commands {
            writable: signal(false),
            last_action: signal("No command selected".into()),
        });
}
