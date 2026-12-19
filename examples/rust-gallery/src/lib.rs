mod generated;
use eidos::{signal, style, ui, Align, Color, Drawing, Font, Signal, Ui, Wrap};
use eidos_catalog::BuiltinCatalog;
use eidos_story::{Gallery, StoryProps};

fn surface(ui: &mut Ui) {
    let tokens = ui.tokens();
    let size = ui.viewport();
    ui.style(move || style! {
        padding: tokens.number("space/inset").unwrap(),
        background: tokens.color("surface").unwrap(),
        gap: tokens.number("gap/content").unwrap(), radius: tokens.number("radius/card").unwrap(),
        align_self: Align::Center, width: (size.get().width - 48.).clamp(0., 362.)
    });
}

fn title(ui: &mut Ui, text: impl Fn() -> String + 'static) {
    let tokens = ui.tokens();
    ui.text(text).style(move || {
        let font = Font::system(tokens.number("title/size").unwrap())
            .family(tokens.string("title/family").unwrap())
            .weight(tokens.number("title/weight").unwrap() as u32);
        style! { font: font, foreground: tokens.color("emphasis").unwrap() }
    });
}

#[derive(StoryProps)]
struct Quantity {
    item: Signal<String>,
    #[story(label = "Quantity", min = 0, max = 12, step = 1)]
    count: Signal<u32>,
    locked: Signal<bool>,
}

impl Quantity {
    fn new(count: u32, locked: bool) -> Self {
        Self {
            item: signal("Reserved seats".into()),
            count: signal(count),
            locked: signal(locked),
        }
    }
}

fn seats(ui: &mut Ui, count: Signal<u32>) {
    let tokens = ui.tokens();
    ui.canvas(
        "Reserved seats out of twelve",
        move || {
            let n = count.get();
            let mut drawing = Drawing::new(282., 20.);
            let tint = tokens.color("emphasis").unwrap();
            for index in 0..12 {
                let x = index as f32 * 24.;
                let color = if index < n {
                    tint
                } else {
                    Color(tint.0 & 0xffffff00 | 0x35)
                };
                drawing.fill_round_rect([x + 2., 1., 14., 12.], 3., color);
                drawing.fill_round_rect([x, 14., 18., 4.], 2., color);
            }
            drawing
        },
        |_| {},
    )
    .style(|| style! { height: 22 });
}

fn quantity(ui: &mut Ui, props: &Quantity) {
    ui.column(style! {}, |ui| {
        surface(ui);
        let item = props.item.clone();
        let count = props.count.clone();
        title(ui, move || format!("{} · {}", item.get(), count.get()));
        seats(ui, props.count.clone());
        ui.row(style! {}, |ui| {
            let spacing = ui.tokens();
            ui.style(move || style! { gap: spacing.number("gap/actions").unwrap(), wrap: Wrap::Wrap });
            for (label, limit, delta) in [("Remove", 0, -1), ("Add", 12, 1)] {
                let action = props.count.clone();
                let count = props.count.clone();
                let locked = props.locked.clone();
                let theme = ui.tokens();
                ui.button(label, move || action.update(|n| *n = n.saturating_add_signed(delta).min(12)))
                     .style(move || {
                        let enabled = !locked.get() && count.get() != limit;
                        let accent = theme.color("emphasis").unwrap();
                        let fill = theme.color("surface").unwrap();
                        style! { enabled: enabled, grow: 1, font_weight: 600,
                            min_height: theme.number("size/control").unwrap(),
                            radius: theme.number("radius/control").unwrap(),
                            background: if delta > 0 { accent } else { fill },
                            foreground: if delta > 0 { fill } else { accent },
                            opacity: if enabled { 1. } else { 0.45 }, border_width: 1, border_color: accent }
                    });
            }
        });
    });
}

#[derive(StoryProps)]
struct Total {
    tickets: Signal<u32>,
    price: Signal<u32>,
    discount: Signal<bool>,
}

fn total(ui: &mut Ui, props: &Total) {
    let tickets = props.tickets.clone();
    let price = props.price.clone();
    let discount = props.discount.clone();
    let tokens = ui.tokens();
    ui.column(style! {}, |ui| {
        surface(ui);
        let n = tickets.clone();
        let p = price.clone();
        ui.text(move || format!("{} tickets  ×  ${}", n.get(), p.get()))
            .style(move || style! { foreground: tokens.color("emphasis").unwrap() });
        title(ui, move || {
            let amount = u64::from(tickets.get()) * u64::from(price.get());
            let total = if discount.get() {
                amount as f64 * 0.8
            } else {
                amount as f64
            };
            format!("Total   ${total:.2}")
        });
    });
}

#[derive(StoryProps)]
struct Notice {
    message: Signal<String>,
    marker: Signal<Color>,
    #[story(with = read_control)]
    read: Signal<bool>,
}

fn read_control(ui: &mut Ui, _: &str, read: &Signal<bool>) {
    ui.toggle("Already read", read.clone());
}

fn notice(ui: &mut Ui, props: &Notice) {
    let message = props.message.clone();
    let read = props.read.clone();
    let mark = read.clone();
    let marker = props.marker.clone();
    ui.column(style! {}, |ui| {
        surface(ui);
        ui.row(style! { gap: 10, align: eidos::Align::Center }, |ui| {
            let tokens = ui.tokens();
            ui.column(style! {}, |_| {}).style(move || {
                let size = tokens.number("size/marker").unwrap();
                style! { width: size, height: size, radius: size / 2., background: marker.get() }
            });
            title(ui, move || message.get());
        });
        let tokens = ui.tokens();
        ui! { ui,
            button("Mark as read", move || mark.set(true)).style(move || style! {
                enabled: !read.get(), opacity: if read.get() { 0.45 } else { 1. },
                foreground: tokens.color("surface").unwrap(), background: tokens.color("emphasis").unwrap(),
                min_height: tokens.number("size/control").unwrap(),
                radius: tokens.number("radius/control").unwrap(), font_weight: 600
            });
        }
    });
}

fn app() -> Ui {
    let mut ui = Ui::new("Eidos Gallery", "dev.eidos.gallery", 980., 720.);
    let mut day = generated::design_tokens();
    day.set_color_scheme(Some(eidos::ColorScheme::Light));
    day.alias("list-item/gap", "space/small");
    day.alias("list-item/inset", "space/compact");
    day.set("list-item/padding", 6.);
    day.set("sidebar/inset", 6.);
    day.set("sidebar/heading", Color::rgb(0x465775));
    day.set("sidebar/gap", 4.);
    day.set("overlay/inset", 20.);
    day.set("overlay/gap", 12.);
    day.set("tree/indent", 16.);
    day.set("table/cell-inset", 10.);
    day.set("table/row-padding", 7.);
    day.set("date-range/gap", 12.);
    day.set("collection/gap", 10.);
    day.set("timeline/gap", 18.);
    day.set("timeline/marker", Color::rgb(0x2966bf));
    day.set("timeline/track", Color(0x80889555));
    day.set("search/results-height", 232.);
    day.set("form/gap", 8.);
    day.set("banner/background", Color(0x6888b91c));
    day.set("banner/radius", 10.);
    day.set("button-group/gap", 12.);
    day.set("link/default", Color::rgb(0x1b60bb));
    day.set("link/visited", Color::rgb(0x7548a4));
    day.set("field/gap", 6.);
    day.set("field/error", Color::rgb(0xcb3944));
    day.set("type/body", Font::system(16.).weight(400));
    day.set("type/caption", Font::system(13.).italic(true));
    let mut night = day.clone();
    night.set_color_scheme(Some(eidos::ColorScheme::Dark));
    night.set("palette/indigo", Color::rgb(0xeaeaff));
    night.set("palette/mist", Color::rgb(0x202344));
    night.set("space/medium", 24.);
    night.set("sidebar/heading", Color::rgb(0xacc2e4));
    night.set("timeline/marker", Color::rgb(0x89baff));
    night.set("link/default", Color::rgb(0x89baff));
    night.set("link/visited", Color::rgb(0xd7b9ff));
    night.set("title/family", "Georgia");
    Gallery::new()
        .theme("Day", day)
        .theme("Night", night)
        .collection("Booking", |group| {
            group
                .component("Seat selector", quantity)
                .id("booking.seats")
                .variant("Available", || Quantity::new(2, false))
                .variant("At limit", || Quantity::new(12, false))
                .variant("Locked", || Quantity::new(4, true));
            group
                .component("Order total", total)
                .variant("Standard", || Total {
                    tickets: signal(2),
                    price: signal(40),
                    discount: signal(false),
                })
                .variant("Discounted", || Total {
                    tickets: signal(2),
                    price: signal(40),
                    discount: signal(true),
                });
        })
        .collection("Inbox", |group| {
            group
                .component("Notice", notice)
                .variant("Unread", || Notice {
                    message: signal("Tickets ready".into()),
                    marker: signal(Color::rgb(0xd04d15)),
                    read: signal(false),
                })
                .variant("Read", || Notice {
                    message: signal("Tickets sent".into()),
                    marker: signal(Color::rgb(0x8990ac)),
                    read: signal(true),
                });
        })
        .builtins()
        .mount(&mut ui);
    ui
}
eidos::app!(app);

#[cfg(test)]
mod tests {
    use super::*;
    use eidos::{eidos_ui_event, Bytes};

    fn find(ui: &Ui, kind: u32, name: &str) -> u32 {
        ui.inspect()
            .into_iter()
            .find(|n| n.kind == kind && (n.text == name || n.label == name))
            .unwrap_or_else(|| panic!("missing {name}"))
            .id
    }

    fn event(ui: &mut Ui, id: u32, kind: u32, text: &str, checked: bool) -> i32 {
        unsafe {
            eidos_ui_event(
                ui,
                id,
                kind,
                Bytes {
                    data: text.as_ptr(),
                    len: text.len(),
                },
                checked.into(),
            )
        }
    }

    fn click(ui: &mut Ui, name: &str) {
        assert_eq!(event(ui, find(ui, 3, name), 0, "", false), 1);
    }

    fn has_text(ui: &Ui, name: &str) -> bool {
        ui.inspect()
            .iter()
            .any(|node| node.kind == 2 && node.text == name)
    }

    #[test]
    fn compact_drawer_preserves_the_preview_and_closes_when_unfolding() {
        fn resize(ui: &mut Ui, width: f32) {
            for _ in 0..3 {
                unsafe {
                    assert_eq!(
                        eidos::eidos_ui_updates(ui, &mut eidos::Commands::default()),
                        1
                    );
                    assert_eq!(
                        eidos::eidos_ui_layout(
                            ui,
                            width,
                            800.,
                            None,
                            std::ptr::null_mut(),
                            &mut eidos::Frames::default(),
                        ),
                        1
                    );
                }
            }
        }
        let mut ui = app();
        resize(&mut ui, 392.);
        click(&mut ui, "Add");
        let preview = find(&ui, 2, "Reserved seats · 3");
        let logo = find(&ui, 15, "Open library");
        assert_eq!(event(&mut ui, logo, 0, "", false), 1);
        find(&ui, 15, "Close library");
        let search = find(&ui, 17, "Find a component");
        assert_eq!(event(&mut ui, search, 1, "INBOX", false), 1);
        resize(&mut ui, 800.);
        assert!(!ui
            .inspect()
            .iter()
            .any(|n| n.label == "Close library" || n.label == "Open library"));
        find(&ui, 17, "INBOX");
        click(&mut ui, "Add");
        assert_eq!(find(&ui, 2, "Reserved seats · 4"), preview);
        resize(&mut ui, 392.);
        assert!(!ui.inspect().iter().any(|n| n.label == "Close library"));
        let logo = find(&ui, 15, "Open library");
        assert_eq!(event(&mut ui, logo, 0, "", false), 1);
        find(&ui, 17, "INBOX");
        click(&mut ui, "Notice");
        assert!(!ui.inspect().iter().any(|n| n.label == "Close library"));
        find(&ui, 5, "Already read");
    }

    #[test]
    fn specialized_stories_switch_variants_and_select_swatches() {
        let mut ui = app();
        click(&mut ui, "Data grid");
        find(&ui, 2, "120 units in stock");
        let ink = find(&ui, 15, "Units: 8");
        assert_eq!(event(&mut ui, ink, 0, "", false), 1);
        let editor = find(&ui, 4, "Units");
        assert_eq!(event(&mut ui, editor, 1, "12", false), 1);
        assert_eq!(event(&mut ui, editor, 3, "", false), 1);
        find(&ui, 2, "124 units in stock");
        click(&mut ui, "Read only");
        find(&ui, 2, "Read only");
        click(&mut ui, "Date range picker");
        find(&ui, 2, "2 nights");
        let inclusive = find(&ui, 11, "Include check-out day");
        assert_eq!(event(&mut ui, inclusive, 2, "", true), 1);
        find(&ui, 2, "3 days");
        click(&mut ui, "Same day");
        find(&ui, 2, "1 day");
        click(&mut ui, "Collection view");
        let swatch = find(&ui, 15, "Lagoon");
        assert_eq!(event(&mut ui, swatch, 0, "", false), 1);
        find(&ui, 2, "Lagoon · #227FA0");
        let hex = find(&ui, 11, "Show hex value");
        assert_eq!(event(&mut ui, hex, 2, "", false), 1);
        find(&ui, 2, "Selected · Lagoon");
        click(&mut ui, "Spacious");
        find(&ui, 2, "Selected · Iris");
        click(&mut ui, "Timeline");
        find(&ui, 2, "Order received");
        assert!(!has_text(&ui, "Delivered"));
        click(&mut ui, "Completed");
        find(&ui, 2, "Delivered");
    }

    #[test]
    fn advanced_stories_select_sort_filter_and_run_commands() {
        let mut ui = app();
        click(&mut ui, "Combobox");
        click(&mut ui, "Destination");
        let search = find(&ui, 17, "Destination");
        assert_eq!(event(&mut ui, search, 1, "tbi", false), 1);
        assert_eq!(event(&mut ui, search, 3, "", false), 1);
        find(&ui, 2, "Next stop · Tbilisi");
        click(&mut ui, "Multi-select");
        click(&mut ui, "Teams · 2");
        let filter = find(&ui, 17, "Teams");
        assert_eq!(event(&mut ui, filter, 1, "eng", false), 1);
        assert_eq!(event(&mut ui, filter, 3, "", false), 1);
        click(&mut ui, "Done");
        find(&ui, 3, "Teams · 3");
        click(&mut ui, "Tree view");
        let toggle = find(&ui, 15, "Toggle Projects");
        assert_eq!(event(&mut ui, toggle, 0, "", false), 1);
        assert!(!has_text(&ui, "Typography"));
        click(&mut ui, "Table");
        click(&mut ui, "10,000 rows");
        click(&mut ui, "Pages");
        find(&ui, 3, "Pages  ↑");
        find(&ui, 2, "10,000 documents");
        click(&mut ui, "Tokens");
        find(&ui, 2, "table/cell-inset");
        assert!(!has_text(&ui, "list-item/inset"));
        assert!(ui.inspect().iter().filter(|n| n.kind == 15).count() < 30);
        click(&mut ui, "Command palette");
        click(&mut ui, "Run a command");
        let search = find(&ui, 17, "Find a command");
        assert_eq!(event(&mut ui, search, 1, "print", false), 1);
        assert_eq!(event(&mut ui, search, 3, "", false), 1);
        find(&ui, 2, "Selected · Export PDF");
    }

    #[test]
    fn overlay_stories_allow_cancelling_and_committing_an_independent_draft() {
        let mut ui = app();
        click(&mut ui, "Popover");
        click(&mut ui, "Show details");
        find(&ui, 2, "PDF document · 2.4 MB");
        click(&mut ui, "Done");
        click(&mut ui, "Dialog");
        click(&mut ui, "Rename draft");
        let draft = find(&ui, 4, "Draft name");
        assert_eq!(event(&mut ui, draft, 1, "Rejected", false), 1);
        click(&mut ui, "Cancel");
        find(&ui, 2, "Field notes");
        click(&mut ui, "Rename draft");
        let draft = find(&ui, 4, "Draft name");
        assert_eq!(event(&mut ui, draft, 1, "Updated", false), 1);
        click(&mut ui, "Save");
        find(&ui, 2, "Updated");
        click(&mut ui, "Sheet");
        click(&mut ui, "Export options");
        find(&ui, 2, "Export as PDF");
        click(&mut ui, "Done");
        click(&mut ui, "Toast");
        click(&mut ui, "Show toast");
        find(&ui, 2, "Journal saved");
        click(&mut ui, "Dismiss toast");
        assert!(!has_text(&ui, "Journal saved"));
        click(&mut ui, "Dropdown");
        find(&ui, 3, "Sort by");
        click(&mut ui, "Context menu");
        find(&ui, 15, "Travel journal, 12 pages · Updated today");
    }

    #[test]
    fn navigation_stories_retain_drafts_and_report_only_their_tokens() {
        let mut ui = app();
        click(&mut ui, "Sidebar");
        click(&mut ui, "Tokens");
        find(&ui, 2, "list-item/gap");
        find(&ui, 2, "sidebar/inset");
        assert!(!has_text(&ui, "field/gap"));
        click(&mut ui, "List item");
        find(&ui, 15, "Toggle archive");
        click(&mut ui, "Tabs");
        find(&ui, 4, "Notes draft");
        click(&mut ui, "Toolbar");
        find(&ui, 2, "Choose an action");
        click(&mut ui, "Navigation stack");
        let field = find(&ui, 4, "Destination");
        assert_eq!(event(&mut ui, field, 1, "London", false), 1);
        click(&mut ui, "Choose a hotel");
        find(&ui, 2, "Stay in London");
        let back = find(&ui, 15, "Back");
        assert_eq!(event(&mut ui, back, 0, "", false), 1);
        assert_eq!(find(&ui, 4, "London"), field);
        click(&mut ui, "Navigation split view");
        click(&mut ui, "Three panes");
        find(&ui, 15, "Travelogue, 3 chapters");
        find(&ui, 4, "Trip note");
    }

    #[test]
    fn native_gallery_variants_use_the_same_accessible_action() {
        let mut ui = app();
        click(&mut ui, "Button");
        click(&mut ui, "Prominent");
        let id = find(&ui, 15, "Add task");
        find(&ui, 16, "add");
        assert_eq!(event(&mut ui, id, 0, "", false), 1);
        find(&ui, 2, "Ready · Activations 1");
        click(&mut ui, "Destructive");
        find(&ui, 15, "Delete draft");
        click(&mut ui, "Icons");
        assert_eq!(
            ui.inspect().iter().filter(|node| node.kind == 16).count(),
            10
        );
        click(&mut ui, "Anchored layout");
        click(&mut ui, "Move anchor");
    }

    #[test]
    fn day_and_night_change_the_shell_and_native_scheme_without_remounting() {
        use eidos::{eidos_ui_environment, eidos_ui_updates, Commands};
        let mut ui = app();
        let heading = find(&ui, 2, "Booking   /   Seat selector");
        let field = find(&ui, 4, "Item");
        let verify = |ui: &mut Ui, expected: u32, ink: u32| {
            let opposite = [
                1u32.to_le_bytes(),
                (3 - expected).to_le_bytes(),
                1u32.to_le_bytes(),
            ]
            .concat();
            unsafe {
                assert_eq!(
                    eidos_ui_environment(
                        ui,
                        Bytes {
                            data: opposite.as_ptr(),
                            len: opposite.len()
                        }
                    ),
                    1
                );
                let mut commands = Commands::default();
                assert_eq!(eidos_ui_updates(ui, &mut commands), 1);
                assert_ne!(commands.len, 0);
                let ops = std::slice::from_raw_parts(commands.data, commands.len);
                assert!(ops.iter().any(|c| c.op == 44 && c.kind == expected));
                assert!(ops
                    .iter()
                    .any(|c| c.op == 5 && c.id == heading && c.appearance.foreground_rgba == ink));
            }
            assert_eq!(field, find(ui, 4, "Item"));
        };
        verify(&mut ui, 1, 0x192636ff);
        click(&mut ui, "Night");
        verify(&mut ui, 2, 0xf0f2f6ff);
        click(&mut ui, "Day");
        verify(&mut ui, 1, 0x192636ff);
    }

    #[test]
    fn gallery_filters_the_full_theme_and_keeps_preview_edits() {
        let mut ui = app();
        click(&mut ui, "Add");
        click(&mut ui, "Tokens");
        click(&mut ui, "Design tokens");
        for group in ["Colors", "Typography", "Spacing", "Corner radius", "Sizing"] {
            find(&ui, 3, group);
            find(&ui, 2, group);
        }
        find(&ui, 2, "palette/indigo");
        click(&mut ui, "Typography");
        find(&ui, 2, "type/caption");
        assert!(!has_text(&ui, "palette/indigo"));
        click(&mut ui, "Night");
        find(&ui, 2, "Georgia");
        let search = find(&ui, 17, "Find a token");
        assert_eq!(event(&mut ui, search, 1, "GEORGIA", false), 1);
        assert!(has_text(&ui, "title/family") && !has_text(&ui, "type/body"));
        assert_eq!(event(&mut ui, search, 1, "missing", false), 1);
        find(&ui, 2, "No matching tokens.");
        click(&mut ui, "Components");
        find(&ui, 2, "Reserved seats · 3");
        find(&ui, 2, "space/inset");
        assert!(!has_text(&ui, "type/caption"));
    }

    #[test]
    fn theme_only_catalog_follows_additions_and_removals() {
        let mut ui = Ui::new("Theme", "dev.test.theme", 980., 720.);
        Gallery::new().mount(&mut ui);
        find(&ui, 2, "This theme has no tokens.");
        ui.set_tokens(generated::design_tokens()).unwrap();
        click(&mut ui, "Spacing");
        find(&ui, 2, "gap/actions");
        let mut next = eidos::DesignTokens::new();
        next.set("brand", Color::rgb(0x112233));
        ui.set_tokens(next).unwrap();
        find(&ui, 2, "brand");
        find(&ui, 2, "Colors");
        assert!(!has_text(&ui, "gap/actions"));
    }

    #[test]
    fn inspector_updates_when_a_component_switches_tokens() {
        let mut ui = Ui::new("Sample", "dev.test.dynamic", 980., 720.);
        Gallery::new()
            .theme("Day", generated::design_tokens())
            .collection("Controls", |group| {
                group
                    .component("Button", |ui, _| {
                        let state = signal(0);
                        let edit = state.clone();
                        let tokens = ui.tokens();
                        ui.button("Next", move || edit.update(|v| *v += 1))
                            .style(move || match state.get() {
                                0 => style! { background: tokens.color("surface").unwrap() },
                                1 => style! { background: tokens.color("emphasis").unwrap() },
                                _ => eidos::Style::default(),
                            });
                    })
                    .variant("Default", || ());
            })
            .mount(&mut ui);
        click(&mut ui, "Tokens");
        assert!(has_text(&ui, "surface") && !has_text(&ui, "emphasis"));
        click(&mut ui, "Next");
        assert!(!has_text(&ui, "surface") && has_text(&ui, "emphasis"));
        click(&mut ui, "Next");
        find(&ui, 2, "This preview uses no design tokens.");
    }

    #[test]
    fn preview_tokens_include_only_the_names_read_by_the_component() {
        let mut ui = app();
        click(&mut ui, "Tokens");
        for name in [
            "space/inset",
            "emphasis",
            "gap/actions",
            "radius/card",
            "size/control",
        ] {
            find(&ui, 2, name);
        }
        for name in [
            "palette/indigo",
            "space/medium",
            "size/marker",
            "type/caption",
        ] {
            assert!(
                !ui.inspect().iter().any(|n| n.kind == 2 && n.text == name),
                "unexpected token {name}"
            );
        }
    }

    #[test]
    fn preview_edits_the_same_signals_as_the_inspector_and_survives_theme_changes() {
        let mut ui = app();
        let initial = find(&ui, 2, "Reserved seats · 2");
        click(&mut ui, "Add");
        find(&ui, 2, "Quantity · 3");
        let input = find(&ui, 4, "Item");
        assert_eq!(event(&mut ui, input, 1, "Seats", false), 1);
        click(&mut ui, "Tokens");
        find(&ui, 2, "space/inset");
        find(&ui, 2, "#3B3BB5FF");
        click(&mut ui, "Night");
        find(&ui, 2, "#EAEAFFFF");
        click(&mut ui, "Controls");
        assert_eq!(initial, find(&ui, 2, "Seats · 3"));
        assert_eq!(ui.tokens().number("space/inset"), Some(24.));
        let locked = find(&ui, 11, "Locked");
        assert_eq!(event(&mut ui, locked, 2, "", true), 1);
        let add = find(&ui, 3, "Add");
        assert_eq!(event(&mut ui, add, 0, "", false), 0);
        click(&mut ui, "Reset");
        assert_ne!(initial, find(&ui, 2, "Reserved seats · 2"));
        assert_eq!(event(&mut ui, add, 0, "", false), 0);
    }

    #[test]
    fn search_keeps_the_active_preview_and_compare_isolates_variants() {
        let mut ui = app();
        click(&mut ui, "At limit");
        find(&ui, 2, "Reserved seats · 12");
        click(&mut ui, "Seat selector");
        find(&ui, 2, "Reserved seats · 12");
        click(&mut ui, "Compare");
        click(&mut ui, "Add");
        for count in [3, 12, 4] {
            find(&ui, 2, &format!("Reserved seats · {count}"));
        }
        let search = find(&ui, 17, "Find a component");
        assert_eq!(event(&mut ui, search, 1, "INBOX", false), 1);
        assert!(!ui
            .inspect()
            .iter()
            .any(|n| n.kind == 3 && n.text == "Seat selector"));
        find(&ui, 2, "Reserved seats · 3");
        click(&mut ui, "Notice");
        find(&ui, 5, "Already read");
        click(&mut ui, "Mark as read");
        click(&mut ui, "Read");
        find(&ui, 2, "Tickets sent");
        assert_eq!(event(&mut ui, search, 1, "abc", false), 1);
        find(&ui, 2, "No matches");
        assert_eq!(event(&mut ui, search, 1, "", false), 1);
        click(&mut ui, "Seat selector");
        find(&ui, 2, "Reserved seats · 2");
    }
}
