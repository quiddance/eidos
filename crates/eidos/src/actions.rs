use super::*;

/// Native hosts choose the template at creation so the control keeps its
/// identity when the title, state or custom appearance changes.
#[derive(Clone, Copy)]
#[repr(u32)]
pub(super) enum ButtonRole {
    Toggle = 1,
    Link = 2,
    Menu = 3,
    SplitMenu = 4,
    SplitPrimary = 5,
    Disclosure = 6,
    Picker = 7,
}

// Accessibility state is independent of the application's visual overrides.
pub(super) fn action_state(button: &Element, role: ButtonRole, value: Signal<bool>) {
    let weak = button.inner.clone();
    let id = button.id;
    button.retain(effect(move || {
        let checked = value.get();
        if let Some(inner) = weak.upgrade() {
            inner.borrow_mut().pending.push(OwnedCommand {
                op: 43,
                id,
                kind: 3,
                index: match role {
                    ButtonRole::Toggle => 0,
                    ButtonRole::Link => 1,
                    ButtonRole::Disclosure => 2,
                    _ => unreachable!(),
                },
                checked,
                ..Default::default()
            });
        }
    }));
}

impl Ui {
    #[track_caller]
    pub(super) fn action_button(
        &mut self,
        role: ButtonRole,
        title: impl Into<String>,
        clicked: impl FnMut() + 'static,
    ) -> Element {
        self.create_indexed(
            3,
            Some(self.parent),
            Style::default(),
            title.into(),
            String::new(),
            false,
            Some(ControlBinding::Click(Rc::new(RefCell::new(clicked)), None)),
            role as u32,
        )
    }

    #[track_caller]
    pub fn button_group(&mut self, build: impl FnOnce(&mut Ui)) -> Element {
        let tokens = self.tokens();
        let group = self.row(Style::default(), build);
        group.style(move || style! { gap: tokens.number("button-group/gap").unwrap_or(6.).max(0.), align: Align::Center, wrap:Wrap::Wrap });
        group
    }

    #[track_caller]
    pub fn menu_button<K: Clone + Eq + 'static>(
        &mut self,
        label: impl Into<String>,
        items: impl Fn() -> Vec<MenuItem<K>> + 'static,
        select: impl FnMut(K) + 'static,
    ) -> Element {
        self.dropdown(label, items, select)
    }

    #[track_caller]
    pub fn split_button<K: Clone + Eq + 'static>(
        &mut self,
        label: impl Into<String>,
        primary: impl FnMut() + 'static,
        menu_label: impl Into<String>,
        items: impl Fn() -> Vec<MenuItem<K>> + 'static,
        select: impl FnMut(K) + 'static,
    ) -> Element {
        self.row(style! {align:Align::Center}, |ui| {
            ui.action_button(ButtonRole::SplitPrimary, label, primary)
                .style(|| style! { button_variant: ButtonVariant::Prominent, min_height:layout::button_target() });
            ui.dropdown_with_role(ButtonRole::SplitMenu, menu_label, items, select).style(|| style!{min_height:layout::button_target()});
        })
    }

    #[track_caller]
    pub fn toggle_button(&mut self, label: impl Into<String>, selected: Signal<bool>) -> Element {
        let change = selected.clone();
        let button =
            self.action_button(ButtonRole::Toggle, label, move || change.set(!change.get()));
        action_state(&button, ButtonRole::Toggle, selected);
        button
    }

    #[track_caller]
    pub fn link(
        &mut self,
        label: impl Into<String>,
        visited: Signal<bool>,
        mut navigate: impl FnMut() + 'static,
    ) -> Element {
        let record = visited.clone();
        let button = self.action_button(ButtonRole::Link, label, move || {
            navigate();
            record.set(true);
        });
        action_state(&button, ButtonRole::Link, visited.clone());
        let tokens = self.tokens();
        button.style(move || {
            let seen = visited.get();
            let color = tokens
                .color(if seen { "link/visited" } else { "link/default" })
                .or_else(|| tokens.color("emphasis"));
            let mut style = style! { button_variant: ButtonVariant::Plain };
            style.foreground = color;
            style
        });
        button
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn click(ui: &mut Ui, id: u32) {
        assert_eq!(unsafe { eidos_ui_event(ui, id, 0, Bytes::default(), 0) }, 1);
    }

    #[test]
    fn action_roles_are_independent_of_titles_and_reactive_appearance() {
        let mut ui = Ui::new("Roles", "dev.test.roles", 320., 500.);
        let pressed = signal(false);
        let expanded = signal(true);
        ui.button("Example", || {});
        let toggle = ui.toggle_button("Example", pressed.clone());
        toggle.style(|| style! { button_variant:ButtonVariant::Plain });
        ui.link("Example", signal(false), || {});
        ui.dropdown("Example", Vec::<MenuItem<()>>::new, |_| {});
        ui.split_button(
            "Example",
            || {},
            "Example",
            Vec::<MenuItem<()>>::new,
            |_| {},
        );
        ui.sidebar_section("Example", expanded.clone(), |_| {});
        ui.combobox(
            "Example",
            signal(ChoiceState {
                items: vec![],
                selected: None,
            }),
        );
        let roles: Vec<_> = ui
            .inner
            .borrow()
            .pending
            .iter()
            .filter(|op| op.op == 0 && op.kind == 3)
            .map(|op| {
                assert_eq!(op.text, b"Example");
                op.index
            })
            .collect();
        assert_eq!(roles, [0, 1, 2, 3, 5, 4, 6, 7]);
        let start = ui.inner.borrow().pending.len();
        pressed.set(true);
        expanded.set(false);
        let inner = ui.inner.borrow();
        let changes = &inner.pending[start..];
        assert!(changes
            .iter()
            .any(|c| c.op == 43 && c.index == 0 && c.checked));
        assert!(changes
            .iter()
            .any(|c| c.op == 43 && c.index == 2 && !c.checked));
        assert!(!changes.iter().any(|c| matches!(c.op, 0..=2)));
    }

    #[test]
    fn toggling_and_revisiting_are_independent() {
        let mut ui = Ui::new("Actions", "dev.test.actions", 320., 200.);
        let selected = signal(false);
        let visited = signal(false);
        let calls = signal(0);
        let count = calls.clone();
        let toggle = ui.toggle_button("Bold", selected.clone());
        let link = ui.link("Help", visited.clone(), move || count.set(count.get() + 1));
        click(&mut ui, toggle.id);
        assert!(selected.get());
        assert!(!visited.get());
        click(&mut ui, link.id);
        click(&mut ui, link.id);
        assert!(visited.get());
        assert_eq!(calls.get(), 2);
        click(&mut ui, toggle.id);
        assert!(!selected.get());
    }

    #[test]
    fn split_menu_anchors_to_secondary_button_without_running_primary() {
        let mut ui = Ui::new("Actions", "dev.test.actions", 320., 200.);
        let called = signal(false);
        let invoke = called.clone();
        let group = ui.split_button(
            "Save",
            move || invoke.set(true),
            "Options",
            || {
                vec![MenuItem::Submenu {
                    label: "Copy".into(),
                    items: vec![MenuItem::Action {
                        key: 1,
                        label: "PDF".into(),
                        enabled: true,
                        checked: None,
                    }],
                }]
            },
            |_| panic!("unexpected selection"),
        );
        let children: Vec<_> = ui
            .inspect()
            .into_iter()
            .filter(|node| node.parent == Some(group.id))
            .collect();
        assert_eq!(children.len(), 2);
        let secondary = children
            .iter()
            .find(|node| node.text.starts_with("Options"))
            .unwrap();
        click(&mut ui, secondary.id);
        assert!(!called.get());
        assert!(ui
            .inner
            .borrow()
            .pending
            .iter()
            .any(|op| op.op == 18 && op.parent == secondary.id as i32));
        click(
            &mut ui,
            children.iter().find(|node| node.text == "Save").unwrap().id,
        );
        assert!(called.get());
    }
}
