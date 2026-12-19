//! Interactive overlays built with the same public API as an application.
use eidos::{
    batch, signal, style, Align, ButtonVariant, Icon, ListItem, MenuItem, Overlay, Signal, Toast,
    Ui,
};
use eidos_story::{Collection, StoryProps};
use std::time::Duration;

fn sample<P>(render: fn(&mut Ui, &P)) -> impl Fn(&mut Ui, &P) {
    move |ui, props| {
        ui.column(
            style! { gap: 14, align_self: Align::Center, max_width: 304 },
            |ui| render(ui, props),
        );
    }
}

fn heading(ui: &mut Ui, name: &'static str) {
    ui.text(move || name.into())
        .style(|| style! { font_size: 19, font_weight: 600 });
}

fn caption(ui: &mut Ui, read: impl Fn() -> String + 'static) {
    ui.text(read)
        .style(|| style! { font_size: 13, opacity: 0.8, align_self: Align::Center });
}

fn opener(ui: &mut Ui, label: &'static str, open: &Signal<bool>) -> eidos::Element {
    let show = open.clone();
    ui.button(label, move || show.set(true))
}

#[derive(StoryProps)]
struct Details {
    title: Signal<String>,
    outside_dismiss: Signal<bool>,
}

fn popover(ui: &mut Ui, props: &Details) {
    let open = signal(false);
    let anchor = opener(ui, "Show details", &open);
    let title = props.title.clone();
    let outside = props.outside_dismiss.clone();
    let close = open.clone();
    ui.popover(
        &anchor,
        Overlay::new("File details")
            .width(270.)
            .dismiss_on_outside_when(move || outside.get()),
        open,
        move |ui| {
            let title = title.clone();
            ui.text(move || title.get())
                .style(|| style! {font_weight:600,font_size:17});
            ui.text(|| "PDF document · 2.4 MB".into());
            ui.text(|| "Updated yesterday".into())
                .style(|| style! { font_size: 13, opacity: 0.75 });
            let close = close.clone();
            ui.button("Done", move || close.set(false))
                .style(|| style! {align_self:Align::End});
        },
    );
}

#[derive(StoryProps)]
struct Sorting {
    selected: Signal<String>,
    by_size: Signal<bool>,
}

fn dropdown(ui: &mut Ui, props: &Sorting) {
    let selected = props.selected.clone();
    let write = selected.clone();
    let size = props.by_size.clone();
    ui.dropdown(
        "Sort by",
        move || {
            ["Name", "Date modified", "Size"]
                .into_iter()
                .map(|label| MenuItem::Action {
                    key: label,
                    label: label.into(),
                    enabled: label != "Size" || size.get(),
                    checked: Some(selected.get() == label),
                })
                .collect()
        },
        move |key| write.set(key.into()),
    );
    let read = props.selected.clone();
    caption(ui, move || {
        format!("Sorted by {}", read.get().to_lowercase())
    });
}

#[derive(StoryProps)]
struct File {
    writable: Signal<bool>,
    last_action: Signal<String>,
}

fn context(ui: &mut Ui, props: &File) {
    let primary = props.last_action.clone();
    let secondary = primary.clone();
    let enabled = props.writable.clone();
    let file = ui.list_item(
        ListItem::new("Travel journal")
            .subtitle("12 pages · Updated today")
            .icon(Icon::More),
        move || primary.set("Opened journal".into()),
    );
    ui.context_menu(
        &file,
        move || {
            let action = |key: &'static str, label: &str, enabled| MenuItem::Action {
                key,
                label: label.into(),
                enabled,
                checked: None,
            };
            vec![
                action("Opened journal", "Open", true),
                MenuItem::Submenu {
                    label: "Export".into(),
                    items: vec![
                        action("Exported PDF", "PDF", true),
                        action("Exported text", "Plain text", true),
                    ],
                },
                MenuItem::Separator,
                action("Archived journal", "Archive", enabled.get()),
            ]
        },
        move |key| secondary.set(key.into()),
    );
    let read = props.last_action.clone();
    caption(ui, move || read.get());
}

#[derive(StoryProps)]
struct Rename {
    name: Signal<String>,
    #[story(skip)]
    destructive: bool,
}

fn dialog(ui: &mut Ui, props: &Rename) {
    let open = signal(false);
    let delete = props.destructive;
    let label = if delete {
        "Delete draft"
    } else {
        "Rename draft"
    };
    let anchor = opener(ui, label, &open);
    let name = props.name.clone();
    caption(ui, move || name.get());
    let name = props.name.clone();
    ui.dialog(Overlay::new(label).opener(&anchor).width(360.),open.clone(),move|ui|{
        heading(ui,if delete {"Delete this draft?"}else{"Rename draft"});
        let draft=signal(name.get());
        if delete {
            ui.text(||"The draft will move to Recently Deleted.".into());
        }else{ui.input("Draft name",draft.clone());}
        let close=open.clone();
        let cancel=open.clone();
        let write=name.clone();
        ui.row(style!{gap:10, justify:eidos::Justify::End,align:Align::Center},|ui|{
            ui.button("Cancel",move||cancel.set(false));
            let read=draft.clone();
            ui.button(if delete{"Delete"}else{"Save"},move||batch(||{
                write.set(if delete{"Moved to Recently Deleted".into()}else{draft.get().trim().into()});
                close.set(false);
            })).style(move||style!{
                button_variant:if delete{ButtonVariant::Destructive}else{ButtonVariant::Prominent},
                enabled:delete||!read.get().trim().is_empty()
            });
        });
    });
}

#[derive(StoryProps)]
struct Export {
    cover: Signal<bool>,
    page_numbers: Signal<bool>,
}

fn sheet(ui: &mut Ui, props: &Export) {
    let open = signal(false);
    let anchor = opener(ui, "Export options", &open);
    let cover = props.cover.clone();
    let numbers = props.page_numbers.clone();
    ui.sheet(
        Overlay::new("Export options").opener(&anchor),
        open.clone(),
        move |ui| {
            heading(ui, "Export as PDF");
            ui.text(|| "Travel journal · 12 pages".into());
            for (label, value) in [
                ("Include cover", cover.clone()),
                ("Page numbers", numbers.clone()),
            ] {
                ui.row(style! {gap:12,align:Align::Center}, |ui| {
                    ui.text(move || label.into())
                        .style(|| style! {grow:1,shrink:1});
                    ui.switch(label, value);
                });
            }
            let close = open.clone();
            ui.button("Done", move || close.set(false))
                .style(|| style! {button_variant:ButtonVariant::Prominent});
        },
    );
    let cover = props.cover.clone();
    caption(ui, move || {
        if cover.get() {
            "13 pages with cover".into()
        } else {
            "12 pages".into()
        }
    });
}

#[derive(StoryProps)]
struct Message {
    visible: Signal<bool>,
    #[story(skip)]
    persistent: bool,
}

fn toast(ui: &mut Ui, props: &Message) {
    let open = props.visible.clone();
    let read = open.clone();
    let persistent = props.persistent;
    ui.button("Show toast", move || open.update(|v| *v = !*v))
        .text(move || {
            if read.get() {
                "Dismiss toast".into()
            } else {
                "Show toast".into()
            }
        });
    caption(ui, move || {
        if persistent {
            "Stays until dismissed".into()
        } else {
            "Dismisses after 3 seconds".into()
        }
    });
    let duration = Duration::from_secs(if persistent { 0 } else { 3 });
    ui.toast(
        Toast::new("Journal saved").duration(duration),
        props.visible.clone(),
    );
}

pub fn register(group: &mut Collection) {
    group
        .component("Popover", sample(popover))
        .id("overlay.popover")
        .guide("Anchor short details to their button. Offer Done so touch and keyboard users can dismiss the popover.", r#"let open = signal(false);
let show = open.clone();
let anchor = ui.button("Show details", move || show.set(true));
let options = Overlay::new("File details").width(280.);
ui.popover(&anchor, options, open.clone(), move |ui| {
    ui.text(|| "Travel journal.pdf".into());
    ui.text(|| "PDF document · 2.4 MB".into());
    let close = open.clone();
    ui.button("Done", move || close.set(false));
});"#)
        .variant("File info", || Details {
            title: signal("Travel journal.pdf".into()),
            outside_dismiss: signal(true),
        })
        .variant("Explicit close", || Details {
            title: signal("Field notes.pdf".into()),
            outside_dismiss: signal(false),
        });
    group
        .component("Dropdown", sample(dropdown))
        .id("overlay.dropdown")
        .guide("Let the system present the menu. Mark the active sort option and keep the trigger visible.", r#"let sort = signal("Name");
let read = sort.clone();
ui.dropdown("Sort by", move || {
    ["Name", "Size"].into_iter().map(|key| MenuItem::Action {
        key,
        label: key.into(),
        enabled: true,
        checked: Some(read.get() == key),
    }).collect()
}, move |key| sort.set(key));"#)
        .variant("All options", || Sorting {
            selected: signal("Name".into()),
            by_size: signal(true),
        })
        .variant("Limited", || Sorting {
            selected: signal("Date modified".into()),
            by_size: signal(false),
        });
    group
        .component("Context menu", sample(context))
        .id("overlay.context")
        .guide("Right-click or press and hold the row for more commands. Keep its main action available on a normal click.", r#"let open = || println!("Open");
let archive = |()| println!("Archive");
let row = ui.list_item(ListItem::new("Travel journal"), open);
ui.context_menu(&row, || vec![MenuItem::Action {
    key: (), label: "Archive".into(), enabled: true, checked: None,
}], archive);"#)
        .variant("Editable", || File {
            writable: signal(true),
            last_action: signal("Right-click or press and hold".into()),
        })
        .variant("Read only", || File {
            writable: signal(false),
            last_action: signal("Right-click or press and hold".into()),
        });
    group
        .component("Dialog", sample(dialog))
        .id("overlay.dialog")
        .guide("Edit a draft. Save applies the change and Cancel leaves the original value intact. Return focus to the opener.", r#"let name = signal(String::from("Draft"));
let open = signal(false);
let show = open.clone();
let button = ui.button("Rename", move || show.set(true));
let options = Overlay::new("Rename draft").opener(&button);
ui.dialog(options, open.clone(), move |ui| {
    let draft = signal(name.get());
    ui.input("Draft name", draft.clone());
    let cancel = open.clone();
    let close = open.clone();
    let saved = name.clone();
    ui.row(style! { gap: 8 }, |ui| {
        ui.button("Cancel", move || cancel.set(false));
        ui.button("Save", move || batch(|| {
            saved.set(draft.get());
            close.set(false);
        })).style(|| style! { button_variant: ButtonVariant::Prominent });
    });
});"#)
        .variant("Rename", || Rename {
            name: signal("Field notes".into()),
            destructive: false,
        })
        .variant("Destructive", || Rename {
            name: signal("Field notes".into()),
            destructive: true,
        });
    group
        .component("Sheet", sample(sheet))
        .id("overlay.sheet")
        .guide("Give the sheet one task and a clear exit. Check the layout at phone and desktop widths.", r#"let open = signal(false);
let show = open.clone();
let button = ui.button("Export options", move || show.set(true));
let cover = signal(true);
ui.sheet(Overlay::new("Export options").opener(&button), open.clone(), move |ui| {
    ui.text(|| "Export as PDF".into());
    ui.toggle("Include cover", cover.clone());
    let close = open.clone();
    ui.button("Done", move || close.set(false));
});"#)
        .variant("Full document", || Export {
            cover: signal(true),
            page_numbers: signal(true),
        })
        .variant("Minimal", || Export {
            cover: signal(false),
            page_numbers: signal(false),
        });
    group
        .component("Toast", sample(toast))
        .id("overlay.toast")
        .guide("Use a toast for brief confirmation. Put information that needs a response in a persistent banner.", r#"use std::time::Duration;
let saved = signal(false);
ui.toast(Toast::new("Journal saved").duration(Duration::from_secs(3)), saved.clone());
ui.button("Show confirmation", move || saved.set(true));"#)
        .variant("Timed", || Message {
            visible: signal(false),
            persistent: false,
        })
        .variant("Persistent", || Message {
            visible: signal(false),
            persistent: true,
        });
}
