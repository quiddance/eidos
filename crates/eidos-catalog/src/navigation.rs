//! Interactive navigation examples for compact and wide windows.
use eidos::{
    signal, style, Align, ButtonVariant, Choice, ChoiceState, Icon, ListItem, NavigationPane,
    NavigationSplitView, NavigationStack, Signal, ToolbarAction, Ui,
};
use eidos_story::{Collection, StoryProps};

fn preview<P>(height: f32, render: fn(&mut Ui, &P)) -> impl Fn(&mut Ui, &P) {
    move |ui, props| {
        ui.column(
            style! {height:height, gap:12,justify:eidos::Justify::Center},
            |ui| render(ui, props),
        );
    }
}

#[derive(StoryProps)]
struct Folders {
    expanded: Signal<bool>,
    selected: Signal<String>,
}

fn folders(ui: &mut Ui, props: &Folders) {
    ui.sidebar(|ui| {
        ui.sidebar_section("Library", props.expanded.clone(), |ui| {
            for (name, icon, count) in [
                ("Reading list", Icon::Check, "8"),
                ("Saved searches", Icon::Search, "3"),
                ("Recently deleted", Icon::Delete, "2"),
            ] {
                let read = props.selected.clone();
                let write = read.clone();
                ui.list_item(
                    ListItem::new(name)
                        .icon(icon)
                        .trailing(count)
                        .selected(move || read.get() == name),
                    move || write.set(name.into()),
                );
            }
        });
    });
}

#[derive(StoryProps)]
struct Note {
    selected: Signal<bool>,
    archived: Signal<bool>,
}

fn note(ui: &mut Ui, props: &Note) {
    let selected = props.selected.clone();
    let toggle = selected.clone();
    let archived = props.archived.clone();
    ui.list_item_with_action(
        ListItem::new("Field notes")
            .subtitle("Lake Sevan · May 12")
            .icon(Icon::Check)
            .selected(move || selected.get()),
        move || toggle.update(|v| *v = !*v),
        |ui| {
            ui.icon_button("Toggle archive", Icon::Remove, move || {
                archived.update(|v| *v = !*v)
            })
            .style(|| style! { button_variant: ButtonVariant::Plain });
        },
    );
    let archived = props.archived.clone();
    ui.text(move || {
        if archived.get() {
            "Archived".into()
        } else {
            "In reading list".into()
        }
    })
    .style(|| style! {font_size:13,opacity:0.75,align_self:Align::Center});
}

#[derive(StoryProps)]
struct Notebook {
    #[story(skip)]
    start: &'static str,
    title: Signal<String>,
}

fn notebook(ui: &mut Ui, props: &Notebook) {
    let state = signal(ChoiceState {
        items: ["Notes", "Tasks", "Links"]
            .into_iter()
            .map(|name| Choice {
                key: name.into(),
                label: name.into(),
            })
            .collect(),
        selected: Some(props.start.into()),
    });
    let title = props.title.clone();
    ui.tab_view_with_icons(
        "Notebook",
        state,
        |key| match key {
            "Notes" => Some(Icon::Note),
            "Tasks" => Some(Icon::Checklist),
            "Links" => Some(Icon::Link),
            _ => None,
        },
        move |ui, key| {
            let title = title.clone();
            let name = key.to_owned();
            let draft = signal(
                match key {
                    "Tasks" => "Pick up prints",
                    "Links" => "archive.org",
                    _ => "Trail map",
                }
                .to_owned(),
            );
            ui.column(style! {padding:16,gap:10}, |ui| {
                ui.text(move || format!("{} · {name}", title.get()))
                    .style(|| style! {font_weight:600});
                ui.input(format!("{key} draft"), draft);
            });
        },
    );
}

#[derive(StoryProps)]
struct Commands {
    editing: Signal<bool>,
    last: Signal<String>,
    #[story(skip)]
    count: Signal<u32>,
}

fn commands(ui: &mut Ui, props: &Commands) {
    let editing = props.editing.clone();
    let write = props.last.clone();
    let count = props.count.clone();
    ui.toolbar(
        "Document actions",
        move || {
            let mut actions = vec![
                ToolbarAction::new("New", "New"),
                ToolbarAction::new("Share", "Share"),
            ];
            if editing.get() {
                for label in ["Copy", "Duplicate", "Rename", "Archive"] {
                    actions.push(ToolbarAction::new(label, label).group("Edit"));
                }
            }
            actions
        },
        move |key| {
            count.update(|n| *n += 1);
            write.set(format!("{key} · {}", count.get()));
        },
    );
    let last = props.last.clone();
    ui.text(move || last.get())
        .style(|| style! {align_self:Align::Center,opacity:0.8});
}

#[derive(StoryProps)]
struct Trip {
    destination: Signal<String>,
    #[story(skip)]
    detail: bool,
}

fn trip(ui: &mut Ui, props: &Trip) {
    let city = props.destination.clone();
    let itinerary = signal(false);
    let show = itinerary.clone();
    let path = NavigationStack::new(0u8)
        .title(move |page| match *page {
            0 => "Trip planner".into(),
            1 => format!("Stay in {}", city.get()),
            _ => "Booking details".into(),
        })
        .action("Itinerary", move |_| show.set(true));
    let city = props.destination.clone();
    ui.sheet("Itinerary", itinerary.clone(), move |ui| {
        let city = city.clone();
        ui.text(move || format!("Two nights in {}", city.get()));
        let close = itinerary.clone();
        ui.button("Done", move || close.set(false));
    });
    if props.detail {
        path.push(1);
    }
    let destination = props.destination.clone();
    ui.navigation_stack(path.clone(), move |ui, page| {
        let next = path.clone();
        let page = *page;
        ui.column(style! {gap:12,padding_y:8,padding_x:12}, |ui| {
            if page == 0 {
                ui.input("Destination", destination.clone());
            } else if page == 1 {
                ui.input("Hotel", signal("Old Town Inn".into()));
            } else {
                ui.text(|| "Two nights · Breakfast included".into());
            }
            if page < 2 {
                ui.button(
                    if page == 0 {
                        "Choose a hotel"
                    } else {
                        "View booking"
                    },
                    move || next.push(page + 1),
                )
                .style(|| style! {button_variant:ButtonVariant::Prominent});
            } else {
                ui.button("Return to planner", move || next.pop_to_root());
            }
        });
    });
}

#[derive(StoryProps)]
struct Library {
    #[story(skip)]
    three: bool,
    selected: Signal<String>,
    draft: Signal<String>,
}
fn library(ui: &mut Ui, props: &Library) {
    let view = NavigationSplitView::new()
        .sidebar_width(145.)
        .content_width(135.)
        .breakpoint(if props.three { 506. } else { 396. });
    let chapters = view.clone();
    let list = |ui: &mut Ui| {
        ui.sidebar(|ui| {
            for title in ["Arrivals", "Old town", "The coast"] {
                let read = props.selected.clone();
                let write = read.clone();
                let open = chapters.clone();
                ui.list_item(
                    ListItem::new(title).selected(move || read.get() == title),
                    move || {
                        write.set(title.into());
                        open.show(NavigationPane::Detail);
                    },
                );
            }
        });
    };
    let detail = |ui: &mut Ui| {
        let read = props.selected.clone();
        ui.column(style! {gap:12,padding:10}, |ui| {
            ui.text(move || read.get())
                .style(|| style! {font_size:18,font_weight:600});
            ui.input("Trip note", props.draft.clone());
        });
    };
    if props.three {
        let open = view.clone();
        ui.navigation_split_view_three(
            view,
            move |ui| {
                ui.sidebar(|ui| {
                    ui.list_item(
                        ListItem::new("Travelogue")
                            .subtitle("3 chapters")
                            .selected(|| true),
                        move || open.show(NavigationPane::Content),
                    );
                });
            },
            list,
            detail,
        );
    } else {
        ui.navigation_split_view(view, list, detail);
    }
}

pub fn register(group: &mut Collection) {
    group
        .component("Sidebar", preview(208., folders))
        .id("nav.sidebar")
        .guide(
            "Use a short section title. Activate the header to collapse or expand its contents.",
            r#"ui.sidebar(|ui| {
    ui.sidebar_section("Library", signal(true), |ui| {
        ui.toggle_button("Show archived", signal(false));
    });
});"#,
        )
        .variant("Expanded", || Folders {
            expanded: signal(true),
            selected: signal("Reading list".into()),
        })
        .variant("Collapsed", || Folders {
            expanded: signal(false),
            selected: signal("Saved searches".into()),
        });
    group
        .component("List item", preview(120., note))
        .id("nav.item")
        .guide("Keep the row title distinct from its subtitle. Bind selection to the same signal the row action updates.", r#"let selected = signal(false);
let read = selected.clone();
ui.list_item(
    ListItem::new("Field notes").subtitle("May 12").selected(move || read.get()),
    move || selected.update(|v| *v = !*v),
);"#)
        .variant("Selected", || Note {
            selected: signal(true),
            archived: signal(false),
        })
        .variant("Archived", || Note {
            selected: signal(false),
            archived: signal(true),
        });
    group
        .component("Tabs", preview(224., notebook))
        .id("nav.tabs")
        .guide("Use stable keys for tabs and a distinct label for each editor. Switch tabs after typing to check the draft.", r#"let tabs = signal(ChoiceState {
    items: ["Notes", "Tasks", "Links"].into_iter()
        .map(|s| Choice { key: s.into(), label: s.into() }).collect(),
    selected: Some("Notes".into()),
});
ui.tab_view_with_icons("Notebook", tabs, |key| match key {
    "Notes" => Some(Icon::Note),
    "Tasks" => Some(Icon::Checklist),
    "Links" => Some(Icon::Link),
    _ => None,
}, |ui, key| {
    ui.input(format!("{key} draft"), signal(String::new()));
});"#)
        .variant("Notes", || Notebook {
            start: "Notes",
            title: signal("Travel".into()),
        })
        .variant("Tasks", || Notebook {
            start: "Tasks",
            title: signal("Travel".into()),
        });
    group
        .component("Toolbar", preview(100., commands))
        .id("nav.toolbar")
        .guide("Give each command a clear name. Narrow the window to check which actions move into the overflow menu.", r#"let last = signal(String::new());
let write = last.clone();
ui.toolbar("Document actions", || vec![
    ToolbarAction::new("New", "New"),
    ToolbarAction::new("Share", "Share"),
], move |key| write.set(format!("Selected {key}")));
ui.text(move || last.get());"#)
        .variant("Grouped", || Commands {
            editing: signal(true),
            last: signal("Choose an action".into()),
            count: signal(0),
        })
        .variant("Short", || Commands {
            editing: signal(false),
            last: signal("Choose an action".into()),
            count: signal(0),
        });
    group
        .component("Navigation stack", preview(256., trip))
        .id("nav.stack")
        .guide("Push a page when the user opens a detail. Give the return button a label that names the destination.", r#"let path = NavigationStack::new(false).title(|detail: &bool| {
    if *detail { "Booking".into() } else { "Trips".into() }
});
ui.navigation_stack(path.clone(), move |ui, detail| {
    let next = path.clone();
    if *detail {
        ui.button("Back to trips", move || next.pop_to_root());
    } else {
        ui.button("View booking", move || next.push(true));
    }
});"#)
        .variant("Root", || Trip {
            destination: signal("Tbilisi".into()),
            detail: false,
        })
        .variant("Detail", || Trip {
            destination: signal("Yerevan".into()),
            detail: true,
        });
    group
        .component("Navigation split view", preview(215., library))
        .id("nav.split")
        .guide("Open the detail pane explicitly on selection so the same action works in a narrow window.", r#"let view = NavigationSplitView::new().breakpoint(420.);
let open = view.clone();
ui.navigation_split_view(view, move |ui| {
    ui.list_item(ListItem::new("Trip notes"), move || open.show(NavigationPane::Detail));
}, |ui| {
    ui.input("Trip notes", signal(String::new()));
});"#)
        .variant("Two panes", || Library {
            three: false,
            selected: signal("Arrivals".into()),
            draft: signal("Night train".into()),
        })
        .variant("Three panes", || Library {
            three: true,
            selected: signal("Arrivals".into()),
            draft: signal("Night train".into()),
        });
}
