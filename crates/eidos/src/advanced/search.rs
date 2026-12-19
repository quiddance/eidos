use super::*;

#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct MultiSelectState {
    pub items: Vec<Choice>,
    pub selected: BTreeSet<String>,
}
impl MultiSelectState {
    pub fn validate(&self) -> Result<(), String> {
        let mut keys = BTreeSet::new();
        if self.items.iter().any(|i| {
            !valid_key(&i.key)
                || !keys.insert(&i.key)
                || i.label.trim().is_empty()
                || i.label.contains('\0')
        }) || self.selected.iter().any(|key| !keys.contains(key))
        {
            return Err(
                "multi-select requires unique keys, named options and existing selections".into(),
            );
        }
        Ok(())
    }
}

/// The optional shortcut uses Command on Apple platforms and Control elsewhere.
#[derive(Clone)]
pub struct CommandPalette {
    label: String,
    shortcut: Option<char>,
}
impl CommandPalette {
    pub fn new(label: impl Into<String>) -> Self {
        Self {
            label: label.into(),
            shortcut: None,
        }
    }
    pub fn shortcut(mut self, key: char) -> Self {
        self.shortcut = Some(key);
        self
    }
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct PaletteCommand {
    key: String,
    label: String,
    keywords: String,
    enabled: bool,
}
impl PaletteCommand {
    pub fn new(key: impl Into<String>, label: impl Into<String>) -> Self {
        Self {
            key: key.into(),
            label: label.into(),
            keywords: String::new(),
            enabled: true,
        }
    }
    pub fn keywords(mut self, words: impl Into<String>) -> Self {
        self.keywords = words.into();
        self
    }
    pub fn enabled(mut self, value: bool) -> Self {
        self.enabled = value;
        self
    }
}

type Items = Rc<dyn Fn() -> Vec<PaletteCommand>>;
type Selected = Rc<dyn Fn(&str) -> bool>;

#[derive(Clone)]
struct Search {
    label: String,
    items: Items,
    selected: Option<Selected>,
    multiple: bool,
    open: Signal<bool>,
    activate: Rc<dyn Fn(String)>,
}

fn options(items: &[Choice]) -> Vec<PaletteCommand> {
    items
        .iter()
        .map(|c| PaletteCommand::new(&c.key, &c.label))
        .collect()
}
impl Ui {
    /// A single-choice picker with a searchable list and stable selection keys.
    pub fn combobox(&mut self, label: impl Into<String>, state: Signal<ChoiceState>) -> Element {
        let label = label.into();
        let read = state.clone();
        let items = state.clone();
        let selected = state.clone();
        let caption = label.clone();
        self.search_picker(
            Search {
                label,
                open: signal(false),
                multiple: false,
                items: Rc::new(move || items.with(|s| options(&s.items))),
                selected: Some(Rc::new(move |key| {
                    selected.with(|s| s.selected.as_deref() == Some(key))
                })),
                activate: Rc::new(move |key| state.update(|s| s.selected = Some(key))),
            },
            move || {
                read.with(|s| {
                    s.validate().expect("invalid combobox");
                    let choice = s
                        .items
                        .iter()
                        .find(|item| Some(&item.key) == s.selected.as_ref());
                    match choice {
                        Some(item) => format!("{caption} · {}", item.label),
                        None => caption.clone(),
                    }
                })
            },
        )
    }

    /// Toggling a match immediately updates the set. Filtering preserves the other keys.
    pub fn multi_select(
        &mut self,
        label: impl Into<String>,
        state: Signal<MultiSelectState>,
    ) -> Element {
        let label = label.into();
        let caption = label.clone();
        let read = state.clone();
        let items = state.clone();
        let selected = state.clone();
        self.search_picker(
            Search {
                label,
                open: signal(false),
                multiple: true,
                items: Rc::new(move || items.with(|s| options(&s.items))),
                selected: Some(Rc::new(move |key| {
                    selected.with(|s| s.selected.contains(key))
                })),
                activate: Rc::new(move |key| {
                    state.update(|s| {
                        if !s.selected.remove(&key) {
                            s.selected.insert(key);
                        }
                    })
                }),
            },
            move || {
                read.with(|s| {
                    s.validate().expect("invalid multi-select");
                    match s.selected.len() {
                        0 => caption.clone(),
                        1 => format!(
                            "{caption} · {}",
                            s.items
                                .iter()
                                .find(|i| s.selected.contains(&i.key))
                                .unwrap()
                                .label
                        ),
                        n => format!("{caption} · {n}"),
                    }
                })
            },
        )
    }

    fn search_picker(&mut self, search: Search, caption: impl Fn() -> String + 'static) -> Element {
        let open = search.open.clone();
        let button =
            self.action_button(actions::ButtonRole::Picker, untrack(&caption), move || {
                open.set(true)
            });
        button.text(caption);
        self.popover(
            &button,
            Overlay::new(search.label.clone()).width(340.),
            search.open.clone(),
            move |ui| search.mount(ui),
        );
        button
    }

    /// Search commands by title or keyword. Disabled commands remain visible.
    pub fn command_palette(
        &mut self,
        palette: CommandPalette,
        open: Signal<bool>,
        read: impl Fn() -> Vec<PaletteCommand> + 'static,
        invoke: impl FnMut(String) + 'static,
    ) {
        let label = palette.label;
        if let Some(key) = palette.shortcut {
            let name = label.clone();
            let show = open.clone();
            let active = open.clone();
            self.shortcut(
                move || Shortcut {
                    key: ShortcutKey::Character(key),
                    modifiers: ShortcutModifiers::Primary,
                    label: name.clone(),
                    enabled: !active.get(),
                    editing: ShortcutEditing::AllowInTextInput,
                },
                move || show.set(true),
            );
        }
        let invoke = RefCell::new(invoke);
        let search = Search {
            label: label.clone(),
            items: Rc::new(read),
            selected: None,
            multiple: false,
            open: open.clone(),
            activate: Rc::new(move |key| invoke.borrow_mut()(key)),
        };
        self.dialog(
            Overlay::new(label).width(520.).dismiss_on_outside(true),
            open,
            move |ui| search.mount(ui),
        );
    }
}

impl Search {
    fn mount(&self, ui: &mut Ui) {
        let query = signal(String::new());
        let input = ui.search_field(self.label.clone(), query.clone());
        let read = self.items.clone();
        let commands = memo(move || {
            let items = read();
            let mut keys = BTreeSet::new();
            assert!(
                items.iter().all(|c| valid_key(&c.key)
                    && keys.insert(&c.key)
                    && !c.label.trim().is_empty()
                    && !c.label.contains('\0')),
                "search items need unique keys and nonempty labels"
            );
            items
        });
        let source = commands.clone();
        let filter = query.clone();
        let results = memo(move || {
            let text = filter.get().to_lowercase();
            source.with(|items| {
                items
                    .iter()
                    .filter(|c| {
                        if text.trim().is_empty() {
                            return true;
                        }
                        let haystack = format!("{} {}", c.label, c.keywords).to_lowercase();
                        text.split_whitespace().all(|term| haystack.contains(term))
                    })
                    .cloned()
                    .collect::<Vec<_>>()
            })
        });
        let cursor = signal(None::<(String, String)>);
        let current = cursor.clone();
        let selection = self.selected.clone();
        let first = results.clone();
        let text = query.clone();
        let active = memo(move || {
            let query = text.get();
            let chosen = current.get().filter(|(q, _)| q == &query);
            first.with(|rows| {
                let find = |key: &str| rows.iter().position(|v| v.enabled && v.key == key);
                chosen
                    .as_ref()
                    .and_then(|(_, key)| find(key))
                    .or_else(|| {
                        selection.as_ref().and_then(|selected| {
                            rows.iter().position(|v| v.enabled && selected(&v.key))
                        })
                    })
                    .or_else(|| rows.iter().position(|v| v.enabled))
                    .map(|index| (index, rows[index].key.clone()))
            })
        });
        let state = self.clone();
        let valid = results.clone();
        let accept = Rc::new(move |key: String| {
            if !state.open.get()
                || !valid.with(|rows| rows.iter().any(|c| c.key == key && c.enabled))
            {
                return;
            }
            batch(|| {
                if !state.multiple {
                    state.open.set(false);
                }
                (state.activate)(key);
            });
        });
        let submit = accept.clone();
        let highlighted = active.clone();
        input.on_submit(move || {
            if let Some((_, key)) = highlighted.get() {
                submit(key);
            }
        });
        let list_source = VirtualSource::memo(results.clone(), |v| v.key.clone());
        let selected = self.selected.clone();
        let focus = active.clone();
        let list = ui.named_virtual_list(
            self.label.clone(),
            Style::default(),
            VirtualOptions::default(),
            list_source,
            move |ui, item| {
                let key = item.with(|c| c.key.clone());
                let row_key = key.clone();
                let focus = focus.clone();
                let fire = accept.clone();
                let title = item.clone();
                let marked = selected.clone();
                let row = ui.selectable_row(
                    item.with(|v| v.label.clone()),
                    move || focus.with(|v| v.as_ref().is_some_and(|(_, k)| k == &row_key)),
                    move || fire(key.clone()),
                    |ui| {
                        ui.text(move || title.with(|c| c.label.clone()))
                            .style(|| style! {grow:1,shrink:1});
                        if let Some(marked) = marked {
                            let option = item.clone();
                            ui.icon(Icon::Check).style(move || {
                                let checked = option.with(|v| marked(&v.key));
                                style! { opacity: if checked {1.} else {0.} }
                            });
                        }
                    },
                );
                let enabled = item.clone();
                row.style(move || {
                    style! {
                        enabled: enabled.with(|v|v.enabled), align: Align::Center,
                        justify: Justify::Start, min_width: 0, padding_x: 10,
                        padding_y: 6, button_variant: ButtonVariant::Plain
                    }
                });
                let marked = selected.clone();
                row.item_info(move || {
                    item.with(|c| {
                        let label = if marked.as_ref().is_some_and(|f| f(&c.key)) {
                            format!("{}, selected", c.label)
                        } else {
                            c.label.clone()
                        };
                        (label, 0, false)
                    })
                });
            },
        );

        let count = results.clone();
        let viewport = ui.viewport();
        let tokens = ui.tokens();
        list.style(move || {
            let height = tokens
                .number("search/results-height")
                .unwrap_or(260.)
                .max(64.);
            let available = (viewport.get().height - 180.).max(88.);
            let rows = count.with(Vec::len) as f32;
            style! { height: (rows * 46.).min(height).min(available), min_height: 0 }
        });
        let empty = results.clone();
        ui.show_when(
            move || empty.with(Vec::is_empty),
            |ui| {
                ui.text(|| "No results".into())
                    .style(|| style! {align_self:Align::Center,opacity:0.75});
            },
        );
        let open = self.open.clone();
        ui.button(if self.multiple { "Done" } else { "Cancel" }, move || {
            open.set(false)
        })
        .style(|| style! {align_self:Align::End,button_variant:ButtonVariant::Plain});
        let highlight = active.clone();
        let reveal = list.clone();
        input.retain(effect(move || {
            if let Some((index, _)) = highlight.get() {
                reveal.reveal(index)
            }
        }));
        input.navigation_keys(UP | DOWN, move |key| {
            let Some((index, _)) = active.get() else {
                return;
            };
            let next = results.with(|rows| {
                let next = if key == DOWN {
                    (index + 1..rows.len()).find(|i| rows[*i].enabled)
                } else {
                    (0..index).rev().find(|i| rows[*i].enabled)
                };
                next.map(|i| rows[i].key.clone())
            });
            if let Some(next) = next {
                cursor.set(Some((query.get(), next)));
            }
        });
    }
}
