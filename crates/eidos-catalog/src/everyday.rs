//! Small interactive examples of the controls used by the Gallery inspector.
use eidos::{
    signal, style, Align, ButtonVariant, Choice, ChoiceState, Field, Icon, Justify, NumberField,
    Signal, Ui,
};
use eidos_story::{Collection, StoryProps};

#[derive(StoryProps)]
struct Email {
    address: Signal<String>,
    required: Signal<bool>,
}

fn email(ui: &mut Ui, props: &Email) {
    let address = props.address.clone();
    let value = address.clone();
    let required = props.required.clone();
    let mark = required.clone();
    let field = Field::new("Email address")
        .description("We’ll send your receipt here.")
        .required_when(move || mark.get())
        .error(move || {
            let text = value.get();
            if text.trim().is_empty() {
                return required.get().then(|| "Enter your email address.".into());
            }
            (!text
                .split_once('@')
                .is_some_and(|(a, b)| !a.is_empty() && !b.is_empty()))
            .then(|| "Include a name and domain, like alex@example.com.".into())
        });
    ui.field(field, |ui, name| ui.input(name, address));
}

#[derive(StoryProps)]
struct Quantity {
    #[story(min = 0, max = 12, step = 1)]
    tickets: Signal<u32>,
    enabled: Signal<bool>,
}

fn quantity(ui: &mut Ui, props: &Quantity) {
    let enabled = props.enabled.clone();
    let tickets = props.tickets.clone();
    ui.field(
        Field::new("Tickets").description("Up to 12 per order."),
        |ui, name| {
            let input = ui.number_field(name, NumberField::new(tickets).range(0, 12).step(1));
            input.style(move || style! {enabled: enabled.get()});
            input
        },
    );
}

#[derive(StoryProps)]
struct Search {
    query: Signal<String>,
}

fn search(ui: &mut Ui, props: &Search) {
    let query = props.query.clone();
    ui.search_field("Search cities", query.clone());
    ui.text(move || {
        let needle = query.get().trim().to_lowercase();
        let matches: Vec<_> = ["Berlin", "Lisbon", "Oslo", "Tbilisi"]
            .into_iter()
            .filter(|name| name.to_lowercase().contains(&needle))
            .collect();
        if matches.is_empty() {
            "No cities found.".into()
        } else {
            matches.join(" · ")
        }
    });
}

#[derive(StoryProps)]
struct Action {
    enabled: Signal<bool>,
    count: Signal<u32>,
}

fn add(ui: &mut Ui, props: &Action) {
    let enabled = props.enabled.clone();
    let count = props.count.clone();
    let write = count.clone();
    ui.row(
        style! {gap: 12, align: Align::Center, justify: Justify::Center},
        |ui| {
            let button = ui.icon_button("Add item", Icon::Add, move || {
                write.update(|n| *n = n.saturating_add(1))
            });
            button.style(
                move || style! {enabled: enabled.get(), button_variant: ButtonVariant::Prominent},
            );
            button.tooltip(|| "Add one item".into());
            ui.text(move || format!("Items in basket · {}", count.get()));
        },
    );
}

#[derive(StoryProps)]
struct Period {
    #[story(skip)]
    start: Option<&'static str>,
    enabled: Signal<bool>,
}

fn period(ui: &mut Ui, props: &Period) {
    let state = signal(ChoiceState {
        items: ["Day", "Week", "Month"]
            .into_iter()
            .map(|name| Choice {
                key: name.into(),
                label: name.into(),
            })
            .collect(),
        selected: props.start.map(String::from),
    });
    let enabled = props.enabled.clone();
    ui.segmented_control("Time period", state.clone())
        .style(move || style! {enabled: enabled.get()});
    ui.text(move || match state.get().selected {
        Some(period) => format!("Showing totals by {}", period.to_lowercase()),
        None => "Choose a time period".into(),
    });
}

#[derive(StoryProps)]
struct Help {
    message: Signal<String>,
}

fn tooltip(ui: &mut Ui, props: &Help) {
    let message = props.message.clone();
    let opened = signal(false);
    let toggle = opened.clone();
    let button = ui.icon_button("Settings", Icon::Settings, move || {
        toggle.update(|v| *v = !*v)
    });
    button.style(|| style! {align_self: Align::Center});
    button.tooltip(move || message.get());
    ui.text(move || {
        if opened.get() {
            "Settings open".into()
        } else {
            "Settings closed".into()
        }
    })
    .style(|| style! {align_self: Align::Center});
}

#[derive(StoryProps)]
struct Inbox {
    #[story(min = 0, max = 150, step = 1)]
    unread: Signal<u32>,
}

fn inbox(ui: &mut Ui, props: &Inbox) {
    let unread = props.unread.clone();
    ui.row(
        style! {gap: 8, align: Align::Center, justify: Justify::Center},
        |ui| {
            ui.text(|| "Inbox".into());
            ui.labeled_badge("Unread messages", move || unread.get().to_string());
        },
    );
    let clear = props.unread.clone();
    let available = clear.clone();
    ui.button("Mark all read", move || clear.set(0))
        .style(move || style! {enabled: available.get() != 0});
}

fn sample<P>(render: fn(&mut Ui, &P)) -> impl Fn(&mut Ui, &P) {
    move |ui, props| {
        let viewport = ui.viewport();
        ui.column(Default::default(), |ui| render(ui, props))
            .style(move || {
                style! {
                    width: (viewport.get().width - 48.).clamp(0., 360.),
                    align_self: Align::Center, gap: 12
                }
            });
    }
}

pub fn register(group: &mut Collection) {
    group
        .component("Field", sample(email))
        .id("native.field")
        .guide("Pass the field name to the input so assistive technology can identify it. Give a concrete correction when validation fails.", r#"let name = signal(String::new());
let read = name.clone();
let field = Field::new("Display name").error(move || {
    read.get().trim().is_empty().then(|| "Enter a display name.".into())
});
ui.field(field, |ui, label| ui.input(label, name));"#)
        .variant("Filled", || Email {
            address: signal("alex@example.com".into()),
            required: signal(true),
        })
        .variant("Invalid", || Email {
            address: signal("alex".into()),
            required: signal(true),
        });
    group
        .component("Number field", sample(quantity))
        .id("native.number")
        .guide("Set the step and range in the same units as the label. Try typing a value and stepping at both limits.", r#"let tickets = signal(2u32);
ui.number_field("Tickets", NumberField::new(tickets).range(0, 12).step(1));"#)
        .variant("Stepper", || Quantity {
            tickets: signal(2),
            enabled: signal(true),
        })
        .variant("At maximum", || Quantity {
            tickets: signal(12),
            enabled: signal(true),
        });
    group
        .component("Search field", sample(search))
        .id("native.search")
        .guide(
            "Name the collection in the search label. Clear the query to restore the full list.",
            r#"let query = signal(String::new());
ui.search_field("Search cities", query.clone());
ui.text(move || {
    let term = query.get().trim().to_lowercase();
    ["Berlin", "Oslo"].into_iter()
        .filter(|city| city.to_lowercase().contains(&term))
        .collect::<Vec<_>>().join(", ")
});"#,
        )
        .variant("All cities", || Search {
            query: signal(String::new()),
        })
        .variant("No matches", || Search {
            query: signal("Tokyo".into()),
        });
    group
        .component("Icon button", sample(add))
        .id("native.icon-action")
        .guide("Give the button an action name that makes sense when a screen reader announces it without the icon.", r#"let count = signal(0u32);
let add = count.clone();
ui.icon_button("Add item", Icon::Add, move || add.update(|n| *n += 1));
ui.text(move || format!("Items {}", count.get()));"#)
        .variant("Enabled", || Action {
            enabled: signal(true),
            count: signal(0),
        })
        .variant("Disabled", || Action {
            enabled: signal(false),
            count: signal(0),
        });
    group
        .component("Segmented control", sample(period))
        .id("native.segmented")
        .guide("Use short labels for mutually exclusive choices. Give the group a name that explains what changes.", r#"let period = signal(ChoiceState {
    items: ["Day", "Week"].into_iter()
        .map(|s| Choice { key: s.into(), label: s.into() }).collect(),
    selected: Some("Day".into()),
});
ui.segmented_control("Time period", period);"#)
        .variant("Selected", || Period {
            start: Some("Week"),
            enabled: signal(true),
        })
        .variant("Unselected", || Period {
            start: None,
            enabled: signal(true),
        });
    group
        .component("Tooltip", sample(tooltip))
        .id("native.tooltip")
        .guide("Use hover text for optional details. Keep the action clear for people using a touchscreen or keyboard.", r#"let draft = signal(String::new());
ui.input("Draft", draft.clone());
ui.button("Clear draft", move || draft.set(String::new()))
    .tooltip(|| "Erase all text in this draft".into());"#)
        .variant("With help", || Help {
            message: signal("Show appearance settings".into()),
        })
        .variant("Cleared", || Help {
            message: signal(String::new()),
        });
    group
        .component("Badge", sample(inbox))
        .id("native.badge")
        .guide(
            "Name the count so a screen reader can explain what the number means.",
            r#"let unread = signal(5u32);
let count = unread.clone();
ui.labeled_badge("Unread messages", move || count.get().to_string());
ui.button("Mark all read", move || unread.set(0));"#,
        )
        .variant("Unread", || Inbox { unread: signal(5) })
        .variant("Large count", || Inbox {
            unread: signal(120),
        });
}
