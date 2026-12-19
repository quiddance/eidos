use eidos::{signal, style, Align, MenuItem, Signal, Ui};
use eidos_story::{Collection, StoryProps};

#[derive(StoryProps)]
struct Example {
    #[story(skip)]
    alternate: bool,
    show_status: Signal<bool>,
}

fn basic() -> Example {
    Example {
        alternate: false,
        show_status: signal(true),
    }
}
fn alternate() -> Example {
    Example {
        alternate: true,
        ..basic()
    }
}

fn sample(render: fn(&mut Ui, bool) -> Signal<String>) -> impl Fn(&mut Ui, &Example) {
    move |ui, props| {
        let visible = props.show_status.clone();
        ui.column(style! {gap:12, align_self:Align::Center}, |ui| {
            let status = render(ui, props.alternate);
            ui.show_when(
                move || visible.get(),
                move |ui| {
                    let status = status.clone();
                    ui.text(move || status.get())
                        .style(|| style! {font_size:13,opacity:0.8,align_self:Align::Center});
                },
            );
        });
    }
}

fn group_buttons(ui: &mut Ui, alternate: bool) -> Signal<String> {
    let labels: &[&'static str] = if alternate {
        &["Cut", "Copy", "Paste"]
    } else {
        &["Undo", "Redo"]
    };
    let status = signal("Choose an action".into());
    ui.button_group(|ui| {
        for &label in labels {
            let status = status.clone();
            ui.button(label, move || status.set(format!("Selected {label}")))
                .style(|| style! {min_height:44,min_width:68});
        }
    });
    status
}

fn action(label: &'static str) -> MenuItem<&'static str> {
    MenuItem::Action {
        key: label,
        label: label.into(),
        enabled: true,
        checked: None,
    }
}

fn split(ui: &mut Ui, alternate: bool) -> Signal<String> {
    let (label, options) = if alternate {
        ("Send", ["Schedule", "Save draft"])
    } else {
        ("Export", ["Export PDF", "Export PNG"])
    };
    let status = signal("Ready".into());
    let primary = status.clone();
    let other = status.clone();
    ui.split_button(
        label,
        move || primary.set(label.into()),
        "Options",
        move || options.into_iter().map(action).collect(),
        move |choice| other.set(choice.into()),
    );
    status
}

fn menu(ui: &mut Ui, alternate: bool) -> Signal<String> {
    let status = signal("Choose a destination".into());
    let output = status.clone();
    ui.menu_button(
        if alternate { "Copy to" } else { "Move to" },
        || {
            vec![
                action("Inbox"),
                MenuItem::Submenu {
                    label: "Projects".into(),
                    items: vec![action("Studio"), action("Travel")],
                },
            ]
        },
        move |folder| output.set(format!("Destination · {folder}")),
    );
    status
}

fn link(ui: &mut Ui, alternate: bool) -> Signal<String> {
    let visited = signal(alternate);
    let status = signal(
        if alternate {
            "Previously visited"
        } else {
            "Unvisited"
        }
        .into(),
    );
    let output = status.clone();
    ui.link("Keyboard help", visited, move || {
        output.set("Tab moves focus between controls".into())
    });
    status
}

fn toggle(ui: &mut Ui, alternate: bool) -> Signal<String> {
    let selected = signal(alternate);
    ui.toggle_button("Pin note", selected.clone());
    ui.text(move || {
        if selected.get() {
            "Pinned".into()
        } else {
            "Unpinned".into()
        }
    });
    signal("Press again to switch".into())
}

pub fn register(group: &mut Collection) {
    group
        .component("Button group", sample(group_buttons))
        .id("actions.button-group")
        .guide(
            "Group related actions in a row. Each native button keeps its own keyboard focus.",
            r#"ui.button_group(|ui| {
    ui.button("Undo", || println!("Undo"));
    ui.button("Redo", || println!("Redo"));
});"#,
        )
        .variant("History", basic)
        .variant("Clipboard", alternate);
    group.component("Split button",sample(split))
        .id("actions.split-button")
        .guide("Give the common action its own button. Focus Options to open the native menu of alternatives.",r#"ui.split_button(
    "Send", || println!("Send"),
    "Options", || vec![MenuItem::Action {
        key: 1,
        label: "Schedule".into(),
        enabled: true,
        checked: None,
    }],
    |key| println!("{key}"),
);"#)
        .variant("Export",basic).variant("Send",alternate);
    group.component("Toggle button",sample(toggle))
        .id("actions.toggle-button")
        .guide("Bind a boolean to the button. Activate it with the platform’s keyboard or touch controls to switch the highlighted state.",r#"let pinned = signal(false);
ui.toggle_button("Pin note", pinned.clone());"#)
        .variant("Unpinned",basic).variant("Pinned",alternate);
    group.component("Link",sample(link))
        .id("actions.link")
        .guide("Handle navigation in a callback. Keyboard activation runs the same callback as a tap and marks the link visited.",r#"let visited = signal(false);
let help = signal(false);
ui.link("Keyboard help", visited, move || help.set(true));"#)
        .variant("New",basic).variant("Visited",alternate);
    group.component("Menu button",sample(menu))
        .id("actions.menu-button")
        .guide("Nest destinations under a submenu. The platform handles keyboard navigation and dismissal.",r#"ui.menu_button("Move to", || vec![
    MenuItem::Submenu { label: "Projects".into(), items: vec![
        MenuItem::Action { key: 1, label: "Studio".into(), enabled: true, checked: None }
    ] }
], |key| println!("{key}"));"#)
        .variant("Move",basic).variant("Copy",alternate);
}
