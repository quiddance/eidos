use super::*;

type Validator<T, E> = dyn Fn(&T) -> Result<(), E>;

/// A typed draft. Successful submission establishes the next reset value.
pub struct Form<T, E> {
    value: Signal<T>,
    saved: Signal<T>,
    validator: Rc<Validator<T, E>>,
}

impl<T, E> Clone for Form<T, E> {
    fn clone(&self) -> Self {
        Self {
            value: self.value.clone(),
            saved: self.saved.clone(),
            validator: self.validator.clone(),
        }
    }
}

impl<T: Clone + PartialEq + 'static, E> Form<T, E> {
    pub fn new(value: Signal<T>, validate: impl Fn(&T) -> Result<(), E> + 'static) -> Self {
        Self {
            saved: signal(untrack(|| value.get())),
            value,
            validator: Rc::new(validate),
        }
    }
    pub fn value(&self) -> Signal<T> {
        self.value.clone()
    }
    pub fn validate(&self) -> Result<(), E> {
        (self.validator)(&self.value.get())
    }
    pub fn is_dirty(&self) -> bool {
        self.value.with(|v| self.saved.with(|saved| v != saved))
    }
    pub fn reset(&self) {
        self.value.set(self.saved.get())
    }
    pub fn submit(&self, save: impl FnOnce(&T)) -> Result<(), E> {
        let snapshot = self.value.get();
        (self.validator)(&snapshot)?;
        save(&snapshot);
        self.saved.set(snapshot);
        Ok(())
    }
}

fn choices<T: PartialEq, L>(items: impl IntoIterator<Item = (T, L)>) -> Vec<(T, L)> {
    let mut options = Vec::new();
    for (key, label) in items {
        assert!(
            !options.iter().any(|(k, _)| k == &key),
            "duplicate option key"
        );
        options.push((key, label));
    }
    options
}

fn mark(selected: bool) -> MarkState {
    if selected {
        MarkState::On
    } else {
        MarkState::Off
    }
}

fn aggregate<T: PartialEq>(keys: &[T], values: &[T]) -> MarkState {
    let n = keys.iter().filter(|key| values.contains(key)).count();
    if n == 0 {
        MarkState::Off
    } else if n == keys.len() {
        MarkState::On
    } else {
        MarkState::Mixed
    }
}

impl Ui {
    fn form_column(&mut self, label: String, build: impl FnOnce(&mut Ui)) -> Element {
        let tokens = self.tokens();
        let root = self.column(Style::default(), |ui| {
            ui.text(move || label.clone())
                .style(|| style! {font_weight:600});
            build(ui);
        });
        root.style(move || style! {gap:tokens.number("form/gap").unwrap_or(8.).max(0.)});
        root
    }

    pub fn radio_group<T: Clone + PartialEq + 'static, L: Into<String>>(
        &mut self,
        label: impl Into<String>,
        options: impl IntoIterator<Item = (T, L)>,
        selected: Signal<T>,
    ) -> Element {
        self.form_column(label.into(), |ui| {
            for (key, title) in choices(options) {
                let read = selected.clone();
                let write = selected.clone();
                let target = key.clone();
                ui.mark_button(
                    title,
                    MarkRole::Radio,
                    move || mark(read.with(|v| *v == target)),
                    move || write.set(key.clone()),
                );
            }
        })
    }

    /// A standalone checkbox with a spoken name and no visible caption.
    pub fn checkbox(&mut self, label: impl Into<String>, value: Signal<bool>) -> Element {
        self.checkbox_with_action(label, value, |_| {})
    }

    /// Notify the caller after user activation. Programmatic writes stay silent.
    pub fn checkbox_with_action(
        &mut self,
        label: impl Into<String>,
        value: Signal<bool>,
        mut edited: impl FnMut(bool) + 'static,
    ) -> Element {
        let read = value.clone();
        self.mark_button(
            label,
            MarkRole::StandaloneCheckbox,
            move || mark(read.get()),
            move || {
                let checked = !untrack(|| value.get());
                value.set(checked);
                edited(checked);
            },
        )
    }

    pub fn checkbox_group<T: Clone + PartialEq + 'static, L: Into<String>>(
        &mut self,
        label: impl Into<String>,
        options: impl IntoIterator<Item = (T, L)>,
        selected: Signal<Vec<T>>,
    ) -> Element {
        let label = label.into();
        self.form_column(label.clone(), |ui| {
            let options = choices(options);
            if options.is_empty() {
                return;
            }
            let keys: Vec<_> = options.iter().map(|(key, _)| key.clone()).collect();
            let targets = keys.clone();
            let read = selected.clone();
            let write = selected.clone();
            ui.mark_button(
                format!("Select all {label}"),
                MarkRole::Checkbox,
                move || read.with(|v| aggregate(&keys, v)),
                move || {
                    write.update(|v| {
                        if targets.iter().all(|k| v.contains(k)) {
                            v.retain(|k| !targets.contains(k));
                        } else {
                            for k in &targets {
                                if !v.contains(k) {
                                    v.push(k.clone())
                                }
                            }
                        }
                    })
                },
            );
            for (key, title) in options {
                let read = selected.clone();
                let write = selected.clone();
                let target = key.clone();
                ui.mark_button(
                    title,
                    MarkRole::Checkbox,
                    move || mark(read.with(|v| v.contains(&target))),
                    move || {
                        write.update(|v| {
                            if v.contains(&key) {
                                v.retain(|k| k != &key)
                            } else {
                                v.push(key.clone())
                            }
                        })
                    },
                );
            }
        })
    }

    pub fn tag_input(&mut self, label: impl Into<String>, tags: Signal<Vec<String>>) -> Element {
        let label = label.into();
        let draft = signal(String::new());
        self.form_column(label.clone(), |ui| {
            ui.row(style! {gap:8}, |ui| {
                let field = ui.input(label, draft.clone());
                field.style(|| style! {grow:1,shrink:1,min_width:0});
                let output = tags.clone();
                let add = move || {
                    let tag = draft.get().trim().to_owned();
                    if tag.is_empty() {
                        return;
                    }
                    batch(|| {
                        output.update(|items| {
                            if !items.contains(&tag) {
                                items.push(tag)
                            }
                        });
                        draft.set(String::new());
                    });
                };
                field.on_submit(add.clone());
                ui.button("Add tag", add)
                    .style(|| style! {min_height:layout::button_target()});
            });
            let read = tags.clone();
            ui.for_each_keyed_layout(
                Layout::Row,
                style! {wrap:Wrap::Wrap, gap:6},
                move || {
                    let mut seen = BTreeSet::new();
                    read.get()
                        .into_iter()
                        .filter(|s| seen.insert(s.clone()))
                        .collect()
                },
                String::clone,
                move |ui, item| {
                    let tag = item.get();
                    let write = tags.clone();
                    let title = tag.clone();
                    ui.button_content(
                        format!("Remove {tag}"),
                        move || write.update(|v| v.retain(|s| s != &tag)),
                        |ui| {
                            ui.text(move || title.clone());
                            ui.icon(Icon::Close);
                        },
                    )
                    .style(|| style! {gap:6, padding_x:10, min_height:layout::button_target()});
                },
            );
        })
    }

    pub fn password_field(&mut self, label: impl Into<String>, value: Signal<String>) -> Element {
        let label = label.into();
        let revealed = signal(false);
        self.form_column(label.clone(), |ui| {
            for visible in [false, true] {
                let mode = revealed.clone();
                let label = label.clone();
                let value = value.clone();
                ui.show_when(
                    move || mode.get() == visible,
                    move |ui| {
                        if visible {
                            ui.sensitive_input(label.clone(), value.clone());
                        } else {
                            ui.secure_input(label.clone(), value.clone());
                        }
                    },
                );
            }
            let toggle = revealed.clone();
            ui.button("Show password", move || toggle.update(|v| *v = !*v))
                .text(move || {
                    if revealed.get() {
                        "Hide password".into()
                    } else {
                        "Show password".into()
                    }
                });
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    fn app() -> Ui {
        Ui::new("Forms", "org.test.forms", 400., 600.)
    }
    fn click(ui: &mut Ui, title: &str) {
        let id = ui
            .inspect()
            .into_iter()
            .find(|n| n.text == title || n.label == title)
            .unwrap_or_else(|| panic!("Missing {title}"))
            .id;
        assert_eq!(unsafe { eidos_ui_event(ui, id, 0, Bytes::of(""), 0) }, 1);
    }
    #[test]
    fn validation_and_saved_snapshot() {
        let form = Form::new(signal(1), |n| if *n > 0 { Ok(()) } else { Err("positive") });
        assert!(!form.is_dirty());
        form.value().set(0);
        assert!(form.is_dirty());
        assert_eq!(form.submit(|_| panic!()), Err("positive"));
        form.reset();
        assert_eq!(form.value().get(), 1);
        form.value().set(2);
        form.submit(|v| assert_eq!(*v, 2)).unwrap();
        assert!(!form.is_dirty());
        form.value().set(3);
        form.clone().reset();
        assert_eq!(form.value().get(), 2);
    }
    #[test]
    fn standalone_checkbox_keeps_name_and_reports_only_activations() {
        let mut ui = app();
        let value = signal(true);
        let edits = signal(Vec::new());
        let log = edits.clone();
        let before = ui.inspect().len();
        let checkbox = ui.checkbox_with_action("Use filter", value.clone(), move |next| {
            log.update(|v| v.push(next))
        });
        assert_eq!(ui.inspect().len(), before + 1);
        {
            let inner = ui.inner.borrow();
            let node = &inner.nodes[&checkbox.id];
            assert_eq!(node.kind, CHECK_MARK);
            assert_eq!(node.label, "Use filter");
            assert!(node.text.is_empty());
        }
        value.set(false);
        assert!(edits.get().is_empty());
        for expected in [true, false] {
            assert_eq!(
                unsafe { eidos_ui_event(&mut ui, checkbox.id, 0, Bytes::default(), 0) },
                1
            );
            assert_eq!(value.get(), expected);
        }
        assert_eq!(edits.get(), [true, false]);
        let inner = ui.inner.borrow();
        let updates: Vec<_> = inner
            .pending
            .iter()
            .filter(|c| c.id == checkbox.id && c.op == 42)
            .map(|c| c.index)
            .collect();
        assert_eq!(updates, [1, 0, 1, 0]);
    }

    #[test]
    fn groups_preserve_values_outside_options() {
        let mut ui = app();
        let radio = signal(1);
        ui.radio_group("Delivery", [(1, "Standard"), (2, "Express")], radio.clone());
        click(&mut ui, "Express");
        click(&mut ui, "Express");
        assert_eq!(radio.get(), 2);
        let selected = signal(vec![7]);
        ui.checkbox_group("channels", [(1, "Mail"), (2, "Phone")], selected.clone());
        click(&mut ui, "Mail");
        assert!(matches!(
            aggregate(&[1, 2], &selected.get()),
            MarkState::Mixed
        ));
        click(&mut ui, "Select all channels");
        assert_eq!(selected.get(), vec![7, 1, 2]);
        click(&mut ui, "Select all channels");
        assert_eq!(selected.get(), vec![7]);
    }
    #[test]
    fn tags_trim_deduplicate_and_remove() {
        let mut ui = app();
        let tags = signal(vec![]);
        ui.tag_input("Topics", tags.clone());
        let id = ui.inspect().into_iter().find(|n| n.kind == 4).unwrap().id;
        for text in ["  Rust ", "Rust", "   "] {
            assert_eq!(
                unsafe { eidos_ui_event(&mut ui, id, 1, Bytes::of(text), 0) },
                1
            );
            assert_eq!(
                unsafe { eidos_ui_event(&mut ui, id, 3, Bytes::of(""), 0) },
                1
            );
        }
        assert_eq!(tags.get(), vec!["Rust"]);
        click(&mut ui, "Remove Rust");
        assert!(tags.get().is_empty());
    }
    #[test]
    fn password_stays_redacted_when_revealed() {
        let mut ui = app();
        let value = signal("private".to_owned());
        ui.password_field("Password", value.clone());
        for title in ["Show password", "Hide password", "Show password"] {
            let nodes = ui.inspect();
            assert_eq!(nodes.iter().filter(|n| n.kind == SECURE_INPUT).count(), 1);
            assert!(nodes.iter().all(|n| !n.text.contains("private")));
            click(&mut ui, title);
            assert_eq!(value.get(), "private");
        }
    }
}
