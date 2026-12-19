use super::gallery::{self, Page};
use super::{Gallery, Guide, Inspector, Selection, StoryProps};
use eidos::{
    memo, on_cleanup, signal, style, ui, Align, ButtonVariant, Color, ColorScheme, Drawing, Icon,
    Justify, Overlay, Position, Signal, Style, TokenUsage, Ui, Wrap,
};
use std::rc::Rc;

const SIDEBAR: f32 = 228.;
const COMPACT: f32 = 700.;
pub(super) const TOUCH: bool = cfg!(any(
    feature = "remote",
    target_os = "android",
    target_os = "ios"
));

#[derive(Clone, Copy)]
pub(super) struct Palette {
    pub(super) panel: u32,
    pub(super) rail: u32,
    pub(super) rule: u32,
    pub(super) ink: u32,
    pub(super) muted: u32,
    pub(super) accent: u32,
    pub(super) selected: u32,
    hover: u32,
    selected_hover: u32,
}

pub(super) fn palette(ui: &Ui) -> impl Fn() -> Palette {
    let scheme = ui.color_scheme();
    move || match scheme.get() {
        Some(ColorScheme::Dark) => Palette {
            panel: 0x1d2027ff,
            rail: 0x16191fff,
            rule: 0x353943ff,
            ink: 0xf0f2f6ff,
            muted: 0xacb5c6ff,
            accent: 0x8cbfffff,
            selected: 0x203e65ff,
            hover: 0x282f3aff,
            selected_hover: 0x2a507fff,
        },
        _ => Palette {
            panel: 0xffffffff,
            rail: 0xf6f8fbff,
            rule: 0xe1e6eeff,
            ink: 0x192636ff,
            muted: 0x56677bff,
            accent: 0x0069c4ff,
            selected: 0xe0efffff,
            hover: 0xe8edf4ff,
            selected_hover: 0xcde5ffff,
        },
    }
}

fn action(
    ui: &mut Ui,
    name: &str,
    active: impl Fn() -> bool + 'static,
    click: impl FnMut() + 'static,
) {
    let colors = palette(ui);
    ui.button(name, click).style(move || {
        let p = colors();
        let active = active();
        style! {
            font_size: 13, font_weight: if active { 650 } else { 500 },
            foreground: if active { p.accent } else { p.ink },
            background: if active { p.selected } else { 0 },
            min_height: if TOUCH { 44 } else { 32 }, padding_x: 8, radius: 6
        }
    });
}

pub(super) fn rule(ui: &mut Ui) {
    let colors = palette(ui);
    ui.column(Style::default(), |_| {})
        .style(move || style! { height: 1, background: colors().rule });
}

fn brand(ui: &mut Ui) {
    let colors = palette(ui);
    ui.row(style! { gap: 9, align: Align::Center }, |ui| {
        ui.canvas("Eidos", || {
            let mut mark = Drawing::new(28., 28.);
            mark.fill_round_rect([0.,0.,28.,28.], 7., Color::rgb(0x0879de));
            for (y, width) in [(7.,14.),(12.5,10.),(18.,14.)] {
                mark.fill_round_rect([7.,y,width,3.], 1.5, Color::rgb(0xffffff));
            }
            mark
        }, |_| {}).style(|| style! { width: 28, height: 28 });
        ui! { ui, text("Gallery").style(move || style! { font_size: 19, font_weight: 700, foreground: colors().ink }); }
    });
}

fn drawer_header(ui: &mut Ui, tabs: Option<&gallery::Browser>, open: Signal<bool>) {
    let colors = palette(ui);
    ui.column(style! { padding_x: 16, padding_y: 10, gap: 8 }, |ui| {
        ui.row(
            style! { align: Align::Center, justify: Justify::SpaceBetween },
            |ui| {
                ui.text(|| "Library".into()).style(move || {
                    style! {
                        font_size: 19, font_weight: 700, foreground: colors().ink
                    }
                });
                ui.icon_button("Close library", Icon::Close, move || open.set(false))
                    .style(|| {
                        style! {
                            width: 48, height: 48, button_variant: ButtonVariant::Plain,
                            align: Align::Center, justify: Justify::Center
                        }
                    });
            },
        );
        if let Some(nav) = tabs {
            nav.tabs(ui);
        }
    });
    rule(ui);
}

pub(super) fn mount(mut book: Gallery, ui: &mut Ui) {
    #[cfg(feature = "reload")]
    let restored = super::reload::begin(&book);
    #[cfg(feature = "reload")]
    super::reload::attach(ui);
    let themes = std::mem::take(&mut book.themes);
    #[cfg(feature = "reload")]
    let (initial, open_library, filter, theme_index, browser) = restored;
    #[cfg(not(feature = "reload"))]
    let (initial, open_library, filter, theme_index, browser) = (
        Selection {
            variant: Some(0),
            ..Default::default()
        },
        false,
        String::new(),
        0,
        gallery::Browser::new(Page::Components, String::new()),
    );
    if let Some((_, theme)) = themes.get(theme_index) {
        ui.set_tokens(theme.clone()).expect("invalid initial theme");
    }
    let catalog = Rc::new(book);
    let selected = signal(initial);
    let expanded = signal(open_library);
    let query = signal(filter);
    let theme = signal(theme_index);
    #[cfg(feature = "reload")]
    let file = super::live::watch(ui, &themes, theme.clone());
    browser.restore(ui, !catalog.collections.is_empty());
    #[cfg(feature = "reload")]
    super::reload::watch(
        catalog.clone(),
        selected.clone(),
        expanded.clone(),
        query.clone(),
        theme.clone(),
        themes.iter().map(|(name, _)| name.clone()).collect(),
        browser.clone(),
    );
    let viewport = ui.viewport();
    let colors = palette(ui);
    let library = catalog.clone();
    let select = selected.clone();
    let nav = browser.clone();
    let close = expanded.clone();
    let navigation = move |ui: &mut Ui| {
        let nav = nav.clone();
        let select = select.clone();
        let query = query.clone();
        let library = library.clone();
        let close = close.clone();
        let page = nav.page.clone();
        ui.for_each_keyed(
            move || vec![page.get() == Page::Components],
            |b| *b,
            move |ui, components| {
                ui.style(|| style! { gap: 14 });
                if components.get() {
                    library.navigation(ui, select.clone(), close.clone(), query.clone());
                } else {
                    nav.navigation(ui, close.clone());
                }
            },
        );
    };

    let compact = viewport.clone();
    let drawer_navigation = navigation.clone();
    let tabs = (!catalog.collections.is_empty()).then(|| browser.clone());
    let drawer_tabs = tabs.clone();
    ui.show_when(move || compact.get().width < COMPACT, move |ui| {
        // Close only when leaving compact mode. During reload the initial
        // viewport can be wider than the actual device.
        let close = expanded.clone();
        on_cleanup(move || close.set(false));
        let open = expanded.clone();
        let colors = palette(ui);
        ui.row(style! {}, |ui| {
            let logo = ui.button_content("Open library", move || open.set(true), brand);
            logo.style(|| style! { min_height: 48, padding_x: 8, button_variant: ButtonVariant::Plain });
            let navigation = drawer_navigation.clone();
            let tabs = drawer_tabs.clone();
            let close = expanded.clone();
            ui.drawer(Overlay::new("Library").opener(&logo), expanded.clone(), move |ui| {
                let colors = palette(ui);
                ui.style(move || style! { background: colors().rail, grow: 1, shrink: 1, min_height: 0 });
                drawer_header(ui, tabs.as_ref(), close.clone());
                ui.scroll(style! { grow: 1, shrink: 1, min_height: 0 }, |ui| {
                    ui.style(|| style! { padding: 16 });
                    navigation(ui);
                });
            });
        }).style(move || style! { background: colors().rail, padding_x: 8, padding_y: 4, align: Align::Center });
    });

    ui.row(Style::default(), |ui| {
        let width = viewport.clone();
        ui.show_when(move || width.get().width >= COMPACT, move |ui| {
            ui.style(|| style! { grow: 1, shrink: 1, width: SIDEBAR });
            let colors = palette(ui);
            ui.scroll(Style::default(), |ui| {
                ui.style(|| style! { padding: 16, gap: 14 });
                brand(ui);
                if let Some(nav) = &tabs {
                    nav.tabs(ui);
                }
                navigation(ui);
            }).style(move || style! { grow: 1, background: colors().rail });
        });

        let panel = palette(ui);
        ui.scroll(Style::default(), |ui| {
            let heading = catalog.clone();
            let current = selected.clone();
            let page = browser.page.clone();
            ui.row(style! { padding_x: 20, padding_y: 12, gap: 8, align: Align::Center, wrap: Wrap::Wrap }, |ui| {
                let colors = palette(ui);
                ui.text(move || {
                    if let Some(title) = page.get().title() { return title; }
                    let s = current.get();
                    let group = &heading.collections[s.group];
                    format!("{}   /   {}", group.name, group.components[s.component].name)
                }).style(move || style! { font_size: 15, font_weight: 600, foreground: colors().ink, grow: 1 });
                if themes.len() > 1 {
                    ui.row(style! { gap: 2, wrap: Wrap::Wrap }, |ui| {
                        for (index, (name, values)) in themes.into_iter().enumerate() {
                            let read = theme.clone();
                            let write = theme.clone();
                            let tokens = ui.tokens();
                            #[cfg(feature = "reload")]
                            let file = file.clone().filter(|_| index == 0);
                            action(ui, &name, move || read.get() == index, move || {
                                #[cfg(feature = "reload")]
                                let values = file.as_ref().map(|f| f.borrow().clone()).unwrap_or_else(|| values.clone());
                                #[cfg(not(feature = "reload"))]
                                let values = values.clone();
                                tokens.replace(values).expect("invalid theme");
                                write.set(index);
                            });
                        }
                    });
                }
            });
            rule(ui);
            if !catalog.collections.is_empty() {
                let read = selected.clone();
                let page = browser.page.clone();
                ui.for_each_keyed(
                    move || vec![read.get()], |state| *state,
                    move |ui, item| catalog.detail(ui, selected.clone(), item.get(), page.clone()),
                );
            }
            browser.content(ui);
        }).style(move || style! { grow: 1, shrink: 1, min_width: 0, background: panel().panel });
    }).style(move || style! {
        grow: 1, shrink: 1, gap: if viewport.get().width >= COMPACT { 1 } else { 0 },
        background: colors().rule
    });
}

impl Gallery {
    fn navigation(
        &self,
        ui: &mut Ui,
        selected: Signal<Selection>,
        expanded: Signal<bool>,
        query: Signal<String>,
    ) {
        let colors = palette(ui);
        ui.column(style! {gap: 6}, |ui| {
            ui! { ui,
                text("Find a component").style(move || style! { font_size: 12, foreground: colors().muted });
                search_field("Find a component", query.clone());
            }
        });
        let mut items = Vec::new();
        for (group, collection) in self.collections.iter().enumerate() {
            for (component, entry) in collection.components.iter().enumerate() {
                items.push((
                    group,
                    component,
                    collection.name.clone(),
                    entry.name.clone(),
                ));
            }
        }
        ui.for_each_keyed(
            move || {
                let filter = query.get().trim().to_lowercase();
                let mut previous = None;
                let mut rows = Vec::new();
                for (group, component, heading, title) in &items {
                    if !filter.is_empty() && !heading.to_lowercase().contains(&filter)
                        && !title.to_lowercase().contains(&filter) { continue; }
                    if previous != Some(group) {
                        rows.push((*group, None, heading.to_uppercase()));
                        previous = Some(group);
                    }
                    rows.push((*group, Some(*component), title.clone()));
                }
                if rows.is_empty() { rows.push((0, None, "No matches".to_owned())); }
                rows
            },
            |row| row.clone(),
            move |ui, item| {
                let (group, component, name) = item.get();
                if let Some(component) = component {
                    let write = selected.clone();
                    let read = selected.clone();
                    let close = expanded.clone();
                    let active = move || {
                        let s = read.get();
                        s.group == group && s.component == component
                    };
                    let current = active.clone();
                    library_button(ui, &name, active, move || {
                        if !current() {
                            write.set(Selection { group, component, variant: Some(0), reset: 0 });
                        }
                        close.set(false);
                    });
                } else {
                    let colors = palette(ui);
                    ui.style(|| style! { padding_x: 4, padding_y: 8 });
                    ui.text(move || name.clone()).style(move || style! { font_weight: 600, font_size: 11, foreground: colors().muted });
                }
            },
        ).style(|| style! { gap: 4 });
    }

    fn detail(
        self: &Rc<Self>,
        ui: &mut Ui,
        selected: Signal<Selection>,
        state: Selection,
        page: Signal<Page>,
    ) {
        #[cfg(feature = "reload")]
        super::reload::detail(state);
        let component = &self.collections[state.group].components[state.component];
        let guide = component.guide.clone();
        let variants = &component.variants;
        let previews: Vec<_> = variants
            .iter()
            .enumerate()
            .filter(|(i, _)| state.variant.is_none_or(|selected| selected == *i))
            .map(|(_, variant)| {
                (
                    variant.name.clone(),
                    (variant.prepare)(state.variant.is_some()),
                )
            })
            .collect();
        let book = self.clone();
        ui.show_when(
            move || page.get() == Page::Components,
            move |ui| {
                book.variant_bar(ui, selected.clone(), state);
                for (name, preview) in &previews {
                    if state.variant.is_none() {
                        let name = name.clone();
                        ui.column(style! {padding_x: 20, padding_y: 10}, |ui| {
                            ui.text(move || name.clone())
                                .style(|| style! { font_weight: 600 });
                        });
                    }
                    preview(ui, guide.clone());
                    if state.variant.is_none() {
                        rule(ui);
                    }
                }
            },
        );
    }

    fn variant_bar(&self, ui: &mut Ui, selected: Signal<Selection>, state: Selection) {
        let component = &self.collections[state.group].components[state.component];
        ui.row(
            style! { padding_x: 14, padding_y: 8, gap: 4, wrap: Wrap::Wrap, align: Align::Center },
            |ui| {
                for (index, variant) in component.variants.iter().enumerate() {
                    let select = selected.clone();
                    action(
                        ui,
                        &variant.name,
                        move || state.variant == Some(index),
                        move || select.update(|s| s.variant = Some(index)),
                    );
                }
                if component.variants.len() > 1 {
                    let select = selected.clone();
                    action(
                        ui,
                        "Compare",
                        move || state.variant.is_none(),
                        move || select.update(|s| s.variant = None),
                    );
                }
                ui.column(style! {grow: 1}, |_| {});
                action(
                    ui,
                    "Reset",
                    || false,
                    move || selected.update(|s| s.reset = s.reset.wrapping_add(1)),
                );
            },
        );
        rule(ui);
    }
}

pub(super) fn library_button(
    ui: &mut Ui,
    name: &str,
    active: impl Fn() -> bool + 'static,
    click: impl FnMut() + 'static,
) {
    let colors = palette(ui);
    ui.button(name, click).style(move || {
        let p = colors();
        let selected = active();
        style! {
            align_self: Align::Stretch, min_height: if TOUCH { 44 } else { 34 },
            button_leading: true, border_width: 0, radius: 6,
            font_size: 13, font_weight: if selected { 650 } else { 500 },
            foreground: if selected { p.accent } else { p.ink },
            background: if selected { p.selected } else { 0 },
            hover_background: if selected { p.selected_hover } else { p.hover }
        }
    });
}

pub(super) fn preview(ui: &mut Ui, editing: bool, render: impl FnOnce(&mut Ui)) {
    let viewport = ui.viewport();
    // Rebuild the retained dots only when resizing crosses a grid interval.
    let size = viewport.clone();
    let dimensions = memo(move || {
        let viewport = size.get();
        let width = viewport.width
            - if viewport.width >= COMPACT {
                SIDEBAR
            } else {
                0.
            };
        let height = canvas_height(viewport.height, editing);
        (
            (width / 20.).round().clamp(1., 80.) * 20.,
            (height / 20.).round() * 20.,
        )
    });
    let colors = palette(ui);
    ui.stack(Style::default(), |ui| {
        ui.canvas("Preview grid", move || {
            let (width, height) = dimensions.get();
            let mut drawing = Drawing::new(width, height);
            let dot = Color(colors().muted & 0xffffff00 | 0x38);
            for x in (10..width as usize).step_by(20) {
                for y in (10..height as usize).step_by(20) {
                    drawing.fill_ellipse([x as f32, y as f32, 2., 2.], dot);
                }
            }
            drawing
        }, |_| {}).style(|| style! { position: Position::Absolute, left: 0, right: 0, top: 0, bottom: 0, enabled: false });
        ui.column(style! { padding: 24, justify: Justify::Center }, render);
    }).style(move || style! { min_height: canvas_height(viewport.get().height, editing) });
}

fn canvas_height(height: f32, editing: bool) -> f32 {
    if editing {
        (height * if TOUCH { 0.34 } else { 0.45 }).clamp(225., 480.)
    } else {
        210.
    }
}

pub(super) fn inspector(
    ui: &mut Ui,
    props: Rc<impl StoryProps + 'static>,
    inspect: Signal<Inspector>,
    usage: TokenUsage,
    guide: Option<Guide>,
) {
    rule(ui);
    ui.row(style! { padding_x: 14, padding_y: 8, gap: 6 }, |ui| {
        for (label, show) in [
            ("Controls", Inspector::Controls),
            ("Tokens", Inspector::Tokens),
            ("Guide", Inspector::Guide),
        ] {
            if show == Inspector::Guide && guide.is_none() {
                continue;
            }
            let read = inspect.clone();
            let write = inspect.clone();
            action(
                ui,
                label,
                move || read.get() == show,
                move || write.set(show),
            );
        }
    });
    rule(ui);
    let has_guide = guide.is_some();
    let read = inspect.clone();
    ui.show_when(
        move || read.get() == Inspector::Controls || (!has_guide && read.get() == Inspector::Guide),
        move |ui| {
            ui.style(|| style! { padding_x: 22, padding_y: 8 });
            props.controls(ui);
        },
    );
    let read = inspect.clone();
    ui.show_when(
        move || read.get() == Inspector::Tokens,
        move |ui| gallery::inspector(ui, usage.clone()),
    );
    if let Some(guide) = guide {
        ui.show_when(
            move || inspect.get() == Inspector::Guide,
            move |ui| show_guide(ui, &guide),
        );
    }
}

fn show_guide(ui: &mut Ui, guide: &Guide) {
    ui.style(|| style! {padding_x:22, padding_y:16, gap:12, min_width:0});
    let note = guide.usage.clone();
    ui.text(move || note.to_string());
    ui.row(
        style! {align:Align::Center, justify:Justify::SpaceBetween, gap:8},
        |ui| {
            let colors = palette(ui);
            ui.text(|| "Rust example".into())
                .style(move || style! {font_size:13,font_weight:600,foreground:colors().muted});
            // In a remote preview the device's editor owns selection and copying.
            if option_env!("EIDOS_PREVIEW_PLATFORM").is_none() {
                let system = ui.system();
                let code = guide.rust.clone();
                let status = signal("Copy code");
                let read = status.clone();
                let button = ui.button("Copy code", move || {
                    let done = status.clone();
                    if system
                        .write_clipboard_text(code.to_string(), move |result| {
                            done.set(if result.is_ok() {
                                "Copied"
                            } else {
                                "Copy failed"
                            });
                        })
                        .is_err()
                    {
                        status.set("Copy failed");
                    }
                });
                button.text(move || read.get().into());
            } else {
                ui.text(|| "Select text to copy".into())
                    .style(|| style! {font_size:13});
            }
        },
    );
    let mut code = eidos::EditorState::plain(guide.rust.as_ref());
    code.read_only = true;
    let lines = code.text.lines().count() as f32;
    let colors = palette(ui);
    ui.editor("Rust example", signal(code)).style(move || style! {
        height:(lines * 21. + 44.).clamp(108., 320.), min_width:0,
        background:colors().rail, radius:8, font_size:13,
        font_family:match option_env!("EIDOS_PREVIEW_PLATFORM").unwrap_or(std::env::consts::OS) {
            "macos" | "ios" => "Menlo", "windows" => "Consolas", _ => "monospace"
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;
    use eidos::{
        eidos_ui_event, eidos_ui_service_result, eidos_ui_updates, Bytes, Commands, SystemOperation,
    };

    #[test]
    fn guide_copies_the_exact_snippet_only_after_activation() {
        if option_env!("EIDOS_PREVIEW_PLATFORM").is_some() {
            return;
        }
        let mut ui = Ui::new("Guide", "dev.eidos.guide", 800., 600.);
        let code = "let name = signal(String::new());\nui.input(\"Name\", name);";
        show_guide(
            &mut ui,
            &Guide {
                usage: "Enter a name.".into(),
                rust: code.into(),
            },
        );
        let id = ui
            .inspect()
            .into_iter()
            .find(|n| n.text == "Copy code")
            .unwrap()
            .id;
        // Consume the batch locally. No request reaches the operating system.
        let mut commands = Commands::default();
        unsafe {
            assert_eq!(eidos_ui_updates(&mut ui, &mut commands), 1);
            let initial = std::slice::from_raw_parts(commands.data, commands.len);
            assert!(!initial.iter().any(|c| c.op == 9));
            assert_eq!(eidos_ui_event(&mut ui, id, 0, Bytes::default(), 0), 1);
            assert_eq!(eidos_ui_updates(&mut ui, &mut commands), 1);
            let batch = std::slice::from_raw_parts(commands.data, commands.len);
            let request = batch.iter().find(|c| c.op == 9).unwrap();
            assert_eq!(request.kind, SystemOperation::WriteClipboardText as u32);
            assert_eq!(
                std::slice::from_raw_parts(request.text.data, request.text.len),
                code.as_bytes()
            );
            let request_id = request.id;
            assert_eq!(
                eidos_ui_service_result(&mut ui, request_id, 0, Bytes::default()),
                1
            );
        }
        assert!(ui
            .inspect()
            .iter()
            .any(|n| n.id == id && n.text == "Copied"));
    }
}
