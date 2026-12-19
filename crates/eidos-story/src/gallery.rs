use super::samples::{classify, describe, specimen, Category};
use super::view::{library_button, palette, rule};
use eidos::{memo, signal, style, Align, GridTrack, Signal, Style, TokenUsage, TokenValue, Ui};
use std::collections::BTreeSet;

impl Category {
    fn label(self) -> &'static str {
        match self {
            Self::Colors => "Colors",
            Self::Typography => "Typography",
            Self::Spacing => "Spacing",
            Self::Radii => "Corner radius",
            Self::Sizing => "Sizing",
            Self::Other => "Other",
        }
    }
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
#[cfg_attr(feature = "reload", derive(serde::Serialize, serde::Deserialize))]
pub(super) enum Page {
    #[default]
    Components,
    All,
    Group(Category),
}

impl Page {
    pub(super) fn title(self) -> Option<String> {
        match self {
            Self::Components => None,
            Self::All => Some("Design tokens".into()),
            Self::Group(group) => Some(format!("Design tokens   /   {}", group.label())),
        }
    }
}

#[derive(Clone)]
pub(super) struct Browser {
    pub page: Signal<Page>,
    pub filter: Signal<String>,
}

impl Browser {
    pub(super) fn new(page: Page, filter: String) -> Self {
        Self {
            page: signal(page),
            filter: signal(filter),
        }
    }

    pub(super) fn restore(&self, ui: &Ui, has_components: bool) {
        let valid = match eidos::untrack(|| self.page.get()) {
            Page::Components => has_components,
            Page::All => true,
            Page::Group(group) => ui
                .tokens()
                .entries()
                .iter()
                .any(|(name, value)| classify(name, value) == group),
        };
        if !valid {
            self.page.set(Page::All);
        }
    }

    pub(super) fn tabs(&self, ui: &mut Ui) {
        let colors = palette(ui);
        ui.grid(Style::default(), |ui| {
            for (label, tab) in [
                ("Components", Page::Components),
                ("Design tokens", Page::All),
            ] {
                let read = self.page.clone();
                let write = read.clone();
                let tint = palette(ui);
                ui.button(label, move || write.set(tab)).style(move || {
                    let p = tint();
                    let selected = (read.get() == Page::Components) == (tab == Page::Components);
                    style! {
                        min_width: 0, min_height: if super::view::TOUCH { 44 } else { 32 },
                        background: if selected { p.panel } else { 0 },
                        hover_background: if selected { p.panel } else { p.selected },
                        foreground: if selected { p.ink } else { p.muted },
                        border_width: 0, radius: 5, font_size: 12, font_weight: 600
                    }
                });
            }
        })
        .style(move || {
            style! {
                padding: 3, gap: 2, radius: 8, background: colors().rule,
                grid_columns: vec![GridTrack::fraction(1.), GridTrack::fraction(1.1)]
            }
        });
    }

    pub(super) fn navigation(&self, ui: &mut Ui, close: Signal<bool>) {
        let tint = palette(ui);
        ui.column(style! { gap: 6 }, |ui| {
            ui.text(|| "Find a token".into())
                .style(move || style! {font_size: 12, foreground: tint().muted});
            ui.search_field("Find a token", self.filter.clone());
        });
        let tokens = ui.tokens();
        let page = self.page.clone();
        ui.for_each_keyed(
            move || {
                let categories: BTreeSet<_> = tokens
                    .entries()
                    .into_iter()
                    .map(|(name, value)| classify(&name, &value))
                    .collect();
                std::iter::once(None)
                    .chain(categories.into_iter().map(Some))
                    .collect()
            },
            |item| *item,
            move |ui, item| {
                let group = item.get();
                let name = group.map(Category::label).unwrap_or("All tokens");
                let tab = group.map(Page::Group).unwrap_or(Page::All);
                let read = page.clone();
                let write = page.clone();
                let close = close.clone();
                library_button(
                    ui,
                    name,
                    move || read.get() == tab,
                    move || {
                        write.set(tab);
                        close.set(false);
                    },
                );
            },
        )
        .style(|| style! { gap: 4 });
    }

    pub(super) fn content(&self, ui: &mut Ui) {
        let visible = self.page.clone();
        let browser = self.clone();
        ui.show_when(
            move || visible.get() != Page::Components,
            move |ui| {
                let browser = browser.clone();
                let tokens = ui.tokens();
                let catalog = memo(move || {
                    let mut entries: Vec<_> = tokens
                        .entries()
                        .into_iter()
                        .map(|(name, value)| (classify(&name, &value), name, value))
                        .collect();
                    entries.sort_by(|a, b| {
                        a.0.cmp(&b.0).then_with(|| {
                            if matches!(a.0, Category::Spacing | Category::Sizing | Category::Radii)
                            {
                                match (&a.2, &b.2) {
                                    (TokenValue::Number(x), TokenValue::Number(y)) => {
                                        return x.total_cmp(y)
                                    }
                                    (TokenValue::Number(_), _) => return std::cmp::Ordering::Less,
                                    (_, TokenValue::Number(_)) => {
                                        return std::cmp::Ordering::Greater
                                    }
                                    _ => {}
                                }
                            }
                            a.1.cmp(&b.1)
                        })
                    });
                    entries
                });
                let active = browser.page.clone();
                let available = catalog.clone();
                eidos::effect(move || {
                    available.with(|entries| {
                        if let Page::Group(category) = eidos::untrack(|| active.get()) {
                            if !entries.iter().any(|entry| entry.0 == category) {
                                active.set(Page::All);
                            }
                        }
                    });
                });
                let group = browser.page.clone();
                let rows = memo(move || {
                    let page = browser.page.get();
                    let query = browser.filter.get().trim().to_lowercase();
                    catalog.with(|items| {
                        items
                            .iter()
                            .filter(|(category, name, value)| {
                                !matches!(page, Page::Group(group) if group != *category)
                                    && (query.is_empty()
                                        || name.to_lowercase().contains(&query)
                                        || category.label().to_lowercase().contains(&query)
                                        || describe(value).to_lowercase().contains(&query))
                            })
                            .cloned()
                            .collect::<Vec<_>>()
                    })
                });
                let check = rows.clone();
                let tokens = ui.tokens();
                table(ui, move || rows.get(), move || group.get() == Page::All);
                ui.show_when(
                    move || check.with(Vec::is_empty),
                    move |ui| {
                        let tokens = tokens.clone();
                        let tint = palette(ui);
                        ui.text(move || {
                            if tokens.names().is_empty() {
                                "This theme has no tokens.".into()
                            } else {
                                "No matching tokens.".into()
                            }
                        })
                        .style(move || style! { foreground: tint().muted });
                    },
                );
            },
        );
    }
}

pub(super) fn inspector(ui: &mut Ui, usage: TokenUsage) {
    let names = memo(move || usage.names());
    let check = names.clone();
    ui.show_when(
        move || check.with(Vec::is_empty),
        |ui| {
            let tint = palette(ui);
            ui.text(|| "This preview uses no design tokens.".into())
                .style(move || style! {foreground: tint().muted});
        },
    );
    let tokens = ui.tokens();
    table(
        ui,
        move || {
            names
                .get()
                .into_iter()
                .filter_map(|name| {
                    let value = tokens.get(&name)?;
                    Some((classify(&name, &value), name, value))
                })
                .collect()
        },
        || false,
    );
}

type Entry = (Category, String, TokenValue);

fn table(
    ui: &mut Ui,
    entries: impl Fn() -> Vec<Entry> + 'static,
    grouped: impl Fn() -> bool + 'static,
) {
    ui.style(|| style! { padding_x: 22, padding_y: 12 });
    // Include the displayed value so a changed specimen gets rebuilt.
    ui.for_each_keyed(
        move || {
            let mut previous = None;
            let grouped = grouped();
            entries()
                .into_iter()
                .map(|(category, name, value)| {
                    let heading = grouped && previous != Some(category);
                    previous = Some(category);
                    (heading, category, name, value)
                })
                .collect()
        },
        |(heading, category, name, value)| (*heading, *category, name.clone(), describe(value)),
        |ui, item| {
            let (heading, category, name, value) = item.get();
            if heading {
                let colors = palette(ui);
                ui.column(style! {padding_y: 14}, |ui| {
                    ui.text(move || category.label().into()).style(move || {
                        style! {
                            font_size: 18, font_weight: 650, foreground: colors().ink
                        }
                    });
                });
            }
            let size = ui.viewport();
            ui.grid(Style::default(), |ui| {
                let label = name.clone();
                let caption = describe(&value);
                let ink = palette(ui);
                let muted = palette(ui);
                ui.column(style! {gap: 4, min_width: 0}, |ui| {
                    ui.text(move || label.clone()).style(
                        move || style! {font_size: 14, font_weight: 600, foreground: ink().ink},
                    );
                    ui.text(move || caption.clone())
                        .style(move || style! {font_size: 13, foreground: muted().muted});
                });
                ui.column(style! { align: Align::Start }, |ui| {
                    specimen(ui, &name, &value)
                });
            })
            .style(move || {
                let width = size.get().width;
                let columns = if width < 370. {
                    vec![GridTrack::fraction(1.)]
                } else {
                    vec![
                        GridTrack::fraction(1.),
                        GridTrack::points(if width < 640. { 144. } else { 200. }),
                    ]
                };
                style! {grid_columns: columns, padding_y: 12, gap: 10, align: Align::Center}
            });
            rule(ui);
        },
    );
}
