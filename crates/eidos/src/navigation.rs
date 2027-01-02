//! Retained destinations and native navigation controls.
use super::*;
mod apple;

/// A selectable row. Use [Ui::list_item_content] for custom content.
pub struct ListItem {
    title: String,
    icon: Option<Icon>,
    subtitle: Option<String>,
    trailing: Option<String>,
    selected: Box<dyn Fn() -> bool>,
}
impl ListItem {
    pub fn new(title: impl Into<String>) -> Self {
        Self {
            title: title.into(),
            icon: None,
            subtitle: None,
            trailing: None,
            selected: Box::new(|| false),
        }
    }
    pub fn icon(mut self, icon: Icon) -> Self {
        self.icon = Some(icon);
        self
    }
    pub fn subtitle(mut self, text: impl Into<String>) -> Self {
        self.subtitle = Some(text.into());
        self
    }
    pub fn trailing(mut self, text: impl Into<String>) -> Self {
        self.trailing = Some(text.into());
        self
    }
    pub fn selected(mut self, read: impl Fn() -> bool + 'static) -> Self {
        self.selected = Box::new(read);
        self
    }
}

impl Inner {
    pub(super) fn hidden(&self, id: u32) -> bool {
        let mut current = self.nodes.get(&id);
        while let Some(node) = current {
            if node.hidden {
                return true;
            }
            current = node.parent.and_then(|p| self.nodes.get(&p));
        }
        false
    }
}

impl Element {
    /// Keep this subtree mounted while excluding it from layout and input when hidden.
    pub fn visible(&self, read: impl Fn() -> bool + 'static) {
        self.bind_visibility(read, false, 3);
    }

    fn bind_visibility(&self, visible: impl Fn() -> bool + 'static, forward: bool, restored: u32) {
        let weak = self.inner.clone();
        let id = self.id;
        let mut first = true;
        self.retain(effect(move || {
            let show = visible();
            let transition = if restored == 3 {
                3
            } else if !show {
                0
            } else if first {
                u32::from(forward)
            } else {
                restored
            };
            first = false;
            let Some(inner) = weak.upgrade() else { return };
            let mut inner = inner.borrow_mut();
            let Some(node) = inner.nodes.get_mut(&id) else {
                return;
            };
            let unchanged = node.hidden != show;
            if unchanged && transition != 1 {
                return;
            }
            node.hidden = !show;
            let layout = node.layout;
            let mut style = inner.tree.style(layout).unwrap().clone();
            style.display = if !show {
                Display::None
            } else if matches!(inner.nodes[&id].layout_kind, Layout::Grid | Layout::Stack) {
                Display::Grid
            } else {
                Display::Flex
            };
            inner.tree.set_style(layout, style).unwrap();
            inner.pending.push(OwnedCommand {
                op: 36,
                id,
                checked: show,
                index: transition,
                ..Default::default()
            });
            if !show {
                focus::cancel_hidden_input(&mut inner);
                let mut targets = std::mem::take(&mut inner.scroll_targets);
                targets.retain(|_, (target, _)| !inner.hidden(*target));
                inner.scroll_targets = targets;
                let dismiss = inner.hidden_overlays();
                let mut changes = focus::clear_hidden(&mut inner);
                changes.extend(composition::cancel_blocked(&mut inner));
                drop(inner);
                for open in dismiss {
                    open.set(false);
                }
                for (signal, focused) in changes {
                    signal.set(focused);
                }
            }
        }));
    }
}

impl Tokens {
    /// Reads the current layout and presentation defaults for [Ui::list_item_content].
    pub fn list_item_style(&self) -> Style {
        style! {
            align_self: Align::Stretch, align: Align::Center, justify: Justify::Start,
            shrink: 1, min_width: 0, button_variant: ButtonVariant::Plain,
            gap: self.number("list-item/gap").unwrap_or(8.).max(0.),
            padding_x: self.number("list-item/inset").unwrap_or(10.).max(0.),
            padding_y: self.number("list-item/padding").unwrap_or(6.).max(0.)
        }
    }
}

fn fill() -> Style {
    style! {grow:1,shrink:1,min_width:0,min_height:0}
}
impl Ui {
    /// The row is one accessibility target. Place separate actions beside it in a row.
    pub fn list_item(&mut self, item: ListItem, clicked: impl FnMut() + 'static) -> Element {
        let ListItem {
            title,
            icon,
            subtitle,
            trailing,
            selected,
        } = item;
        let label = std::iter::once(&title)
            .chain(subtitle.iter())
            .chain(trailing.iter())
            .cloned()
            .collect::<Vec<_>>()
            .join(", ");
        self.list_item_content(label, selected, clicked, move |ui| {
            if let Some(icon) = icon {
                ui.icon(icon);
            }
            ui.column(style! {grow:1,shrink:1,min_width:0,gap:2}, |ui| {
                ui.text(move || title.clone());
                if let Some(subtitle) = subtitle {
                    let tokens = ui.tokens();
                    ui.text(move || subtitle.clone()).style(move || {
                        let mut style = Style::caption(&tokens);
                        style.opacity = Some(0.8);
                        style
                    });
                }
            });
            if let Some(trailing) = trailing {
                let tokens = ui.tokens();
                ui.text(move || trailing.clone())
                    .style(move || Style::caption(&tokens));
            }
        })
    }

    /// Builds sibling controls so the trailing action has its own focus and hit target.
    pub fn list_item_with_action(
        &mut self,
        item: ListItem,
        clicked: impl FnMut() + 'static,
        action: impl FnOnce(&mut Ui),
    ) -> Element {
        self.row(style! { align: Align::Center, gap: 4 }, |ui| {
            ui.column(style! { grow: 1, shrink: 1 }, |ui| {
                ui.list_item(item, clicked);
            });
            action(ui);
        })
    }

    pub fn list_item_content(
        &mut self,
        label: impl Into<String>,
        selected: impl Fn() -> bool + 'static,
        clicked: impl FnMut() + 'static,
        build: impl FnOnce(&mut Ui),
    ) -> Element {
        let row = self.selectable_row(label, selected, clicked, build);
        let tokens = self.tokens();
        row.style(move || tokens.list_item_style());
        row
    }

    /// Builds a selectable content button without installing a style binding.
    /// Use [Tokens::list_item_style] inside a single [Element::style] closure
    /// to combine the list defaults with application state.
    pub fn selectable_row(
        &mut self,
        label: impl Into<String>,
        selected: impl Fn() -> bool + 'static,
        clicked: impl FnMut() + 'static,
        build: impl FnOnce(&mut Ui),
    ) -> Element {
        let row = self.button_content(label, clicked, build);
        let id = row.id;
        let weak = row.inner.clone();
        let mut last = None;
        row.retain(effect(move || {
            let checked = selected();
            if last.replace(checked) == Some(checked) {
                return;
            }
            if let Some(inner) = weak.upgrade() {
                inner.borrow_mut().pending.push(OwnedCommand {
                    op: 35,
                    id,
                    kind: CONTENT_BUTTON,
                    checked,
                    ..Default::default()
                });
            }
        }));
        row
    }

    // Only applied to private column wrappers. Hiding preserves native controls,
    // keyed scopes and scroll positions until the destination leaves the path.
    fn page_visibility(&self, visible: impl Fn() -> bool + 'static, forward: bool, restored: u32) {
        let element = Element {
            inner: Rc::downgrade(&self.inner),
            id: self.parent,
        };
        element.bind_visibility(visible, forward, restored);
    }
    fn back_button(&mut self, label: String, click: impl FnMut() + 'static) {
        let button = self.button_content(label.clone(), click, move |ui| {
            ui.icon(Icon::Back);
            ui.text(move || label.clone());
        });
        button.style(|| {
            if layout::platform() == "ios" {
                // UINavigationBar owns the leading item and its activation area.
                style! {align_self:Align::Stretch, height:44, padding_x:0, padding_y:0,
                button_variant:ButtonVariant::Plain}
            } else {
                style! {align_self:Align::Start,button_variant:ButtonVariant::Plain,gap:4}
            }
        });
        self.inner.borrow_mut().pending.push(OwnedCommand {
            op: 37,
            id: button.id,
            kind: CONTENT_BUTTON,
            ..Default::default()
        });
    }

    /// Mounts a page for each push, including repeated visits to the same route.
    pub fn navigation_stack<T: Clone + PartialEq + 'static>(
        &mut self,
        stack: NavigationStack<T>,
        render: impl Fn(&mut Ui, &T) + 'static,
    ) -> Element {
        if layout::platform() == "ios" && stack.back_label == "Back" && stack.title.is_some() {
            return apple::navigation(self, stack, render);
        }
        self.stack_pages(stack, false, render)
    }
    fn stack_pages<T: Clone + PartialEq + 'static>(
        &mut self,
        stack: NavigationStack<T>,
        native: bool,
        render: impl Fn(&mut Ui, &T) + 'static,
    ) -> Element {
        let pages = stack.pages.clone();
        self.for_each_keyed_layout(
            Layout::Stack,
            fill(),
            move || pages.get(),
            |p| p.0,
            move |ui, item| {
                let (id, route) = item.get();
                let pages = stack.pages.clone();
                ui.page_visibility(
                    move || pages.with(|path| path.last().unwrap().0 == id),
                    !native && id != 0,
                    if native { 0 } else { 2 },
                );
                if !native && id != 0 {
                    let back = stack.clone();
                    ui.back_button(stack.back_label.clone(), move || {
                        back.pop();
                    });
                }
                if !native && (stack.title.is_some() || stack.action.is_some()) {
                    let mac = layout::platform() == "macos";
                    let inset = if mac { 16. } else { 12. };
                    ui.row(style! {align:Align::Center, gap:8, padding_x:inset, padding_y:8}, |ui| {
                        if let Some(title) = stack.title.clone() {
                            let page = route.clone();
                            ui.text(move || title(&page)).style(move || {
                                let size = if mac { 17. } else { 20. };
                                style! {font_size:size, font_weight:600, grow:1, shrink:1, min_width:0}
                            });
                        }
                        if let Some((label, handler)) = stack.action.clone() {
                            let page = route.clone();
                            ui.button(label, move || handler(&page));
                        }
                    });
                }
                ui.column(fill(), |ui| render(ui, &route));
            },
        )
    }
}

type PageTitle<T> = Rc<dyn Fn(&T) -> String>;
type PageAction<T> = (String, Rc<dyn Fn(&T)>);

/// A typed path. Popping the last page keeps the root mounted.
#[derive(Clone)]
pub struct NavigationStack<T> {
    pages: Signal<Vec<(u64, T)>>,
    next: Rc<Cell<u64>>,
    back_label: String,
    title: Option<PageTitle<T>>,
    action: Option<PageAction<T>>,
}
impl<T: Clone + PartialEq + 'static> NavigationStack<T> {
    pub fn new(root: T) -> Self {
        Self {
            pages: signal(vec![(0, root)]),
            next: Rc::new(Cell::new(1)),
            back_label: "Back".into(),
            title: None,
            action: None,
        }
    }
    pub fn back_label(mut self, label: impl Into<String>) -> Self {
        self.back_label = label.into();
        self
    }
    /// Sets a reactive title for each route. iPhone and iPad use the system
    /// navigation bar when the stack keeps its default back label.
    pub fn title(mut self, title: impl Fn(&T) -> String + 'static) -> Self {
        self.title = Some(Rc::new(title));
        self
    }
    /// Adds a primary action to the navigation bar or page header.
    pub fn action(mut self, label: impl Into<String>, handler: impl Fn(&T) + 'static) -> Self {
        let label = label.into();
        assert!(
            !label.trim().is_empty() && !label.contains('\0'),
            "navigation action needs a valid label"
        );
        self.action = Some((label, Rc::new(handler)));
        self
    }
    pub fn push(&self, route: T) {
        let key = self.next.get();
        self.next
            .set(key.checked_add(1).expect("navigation path exhausted"));
        self.pages.update(|path| path.push((key, route)));
    }
    pub fn current(&self) -> T {
        self.pages.with(|path| path.last().unwrap().1.clone())
    }
    pub fn depth(&self) -> usize {
        self.pages.with(Vec::len)
    }
    pub fn can_go_back(&self) -> bool {
        self.depth() > 1
    }
    pub fn pop(&self) -> bool {
        if !self.can_go_back() {
            return false;
        }
        self.pages.update(|path| {
            path.pop();
        });
        true
    }
    pub fn pop_to_root(&self) {
        self.pages.update(|path| path.truncate(1));
    }
}

/// The page to keep visible when a split view collapses.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum NavigationPane {
    #[default]
    Sidebar,
    Content,
    Detail,
}

/// Selection and sizing shared by a two- or three-pane navigation view.
#[derive(Clone)]
pub struct NavigationSplitView {
    active: Signal<NavigationPane>,
    breakpoint: Option<f32>,
    sidebar_width: f32,
    content_width: f32,
    back_label: String,
}
impl Default for NavigationSplitView {
    fn default() -> Self {
        Self {
            active: signal(NavigationPane::Sidebar),
            breakpoint: None,
            sidebar_width: 224.,
            content_width: 264.,
            back_label: "Back".into(),
        }
    }
}
impl NavigationSplitView {
    pub fn new() -> Self {
        Self::default()
    }
    pub fn show(&self, pane: NavigationPane) {
        self.active.set(pane)
    }
    pub fn current(&self) -> NavigationPane {
        self.active.get()
    }
    pub fn breakpoint(mut self, width: f32) -> Self {
        assert!(width.is_finite() && width > 0.);
        self.breakpoint = Some(width);
        self
    }
    pub fn sidebar_width(mut self, width: f32) -> Self {
        assert!(width.is_finite() && width > 0.);
        self.sidebar_width = width;
        self
    }
    pub fn content_width(mut self, width: f32) -> Self {
        assert!(width.is_finite() && width > 0.);
        self.content_width = width;
        self
    }
    pub fn back_label(mut self, label: impl Into<String>) -> Self {
        self.back_label = label.into();
        self
    }
}

impl Ui {
    /// A scrolling column for sections and destinations.
    pub fn sidebar(&mut self, build: impl FnOnce(&mut Ui)) -> Element {
        let tokens = self.tokens();
        self.scroll(fill(), |ui| {
            ui.style(move || {
                style! {
                    padding:tokens.number("sidebar/inset").unwrap_or(6.).max(0.),
                    gap:tokens.number("sidebar/gap").unwrap_or(4.).max(0.)
                }
            });
            build(ui);
        })
    }

    /// The rows stay mounted when the user collapses a section.
    pub fn sidebar_section(
        &mut self,
        label: impl Into<String>,
        expanded: Signal<bool>,
        build: impl FnOnce(&mut Ui),
    ) -> Element {
        let label = label.into();
        self.column(Style::default(), move |ui| {
            let toggle = expanded.clone();
            let disclosure = ui.action_button(actions::ButtonRole::Disclosure, label, move || {
                toggle.update(|value| *value = !*value);
            });
            actions::action_state(
                &disclosure,
                actions::ButtonRole::Disclosure,
                expanded.clone(),
            );
            let tokens = ui.tokens();
            disclosure.style(move || {
                let mut style = style! {
                    button_leading: true, button_variant: ButtonVariant::Plain,
                    font_weight: 600, min_height: layout::button_target()
                };
                style.foreground = tokens.color("sidebar/heading");
                style
            });
            ui.column(Style::default(), |ui| {
                ui.page_visibility(move || expanded.get(), false, 0);
                build(ui);
            });
        })
    }

    /// A native selector with independently retained pages. Keys identify
    /// pages across insertions, reordering and changes to a tab's label.
    pub fn tab_view(
        &mut self,
        label: impl Into<String>,
        state: Signal<ChoiceState>,
        render: impl Fn(&mut Ui, &str) + 'static,
    ) -> Element {
        self.tab_container(
            label.into(),
            state,
            None::<fn(&str) -> Option<Icon>>,
            render,
        )
    }
    /// Supplies a semantic icon for each key on hosts that show tab icons.
    /// Labels remain available even when the native bar hides the icons.
    pub fn tab_view_with_icons(
        &mut self,
        label: impl Into<String>,
        state: Signal<ChoiceState>,
        icon: impl Fn(&str) -> Option<Icon> + 'static,
        render: impl Fn(&mut Ui, &str) + 'static,
    ) -> Element {
        self.tab_container(label.into(), state, Some(icon), render)
    }
    fn tab_container(
        &mut self,
        label: String,
        state: Signal<ChoiceState>,
        icon: Option<impl Fn(&str) -> Option<Icon> + 'static>,
        render: impl Fn(&mut Ui, &str) + 'static,
    ) -> Element {
        if layout::platform() == "macos" || (layout::platform() == "ios" && icon.is_some()) {
            return apple::tabs(
                self,
                label,
                state,
                move |key| icon.as_ref().and_then(|f| f(key)),
                render,
            );
        }
        let apple_touch = layout::platform() == "ios";
        let layout = if apple_touch {
            Layout::Grid
        } else {
            Layout::Column
        };
        self.layout_container(layout, fill(), move |ui| {
            let bar = ui.tabs(label, state.clone());
            if apple_touch {
                // Move only the bar when the window changes size. The mounted
                // pages keep their identifiers, editors and focus.
                let viewport = ui.viewport();
                let compact = memo(move || viewport.get().width < 600.);
                let bottom = compact.clone();
                ui.style(move || {
                    let mut style = fill();
                    style.grid_columns = vec![GridTrack::fraction(1.)];
                    style.grid_rows = vec![GridTrack::default(), GridTrack::fraction(1.)];
                    if bottom.get() {
                        style.grid_rows.reverse();
                    }
                    style
                });
                bar.style(
                    move || style! {grid_row:GridPlacement::at(if compact.get() {2} else {1}, 1)},
                );
            }
            ui.tab_pages(state, render);
        })
    }
    fn tab_pages(
        &mut self,
        state: Signal<ChoiceState>,
        render: impl Fn(&mut Ui, &str) + 'static,
    ) -> Element {
        let items = state.clone();
        let keys =
            memo(move || items.with(|s| s.items.iter().map(|i| i.key.clone()).collect::<Vec<_>>()));
        self.for_each_keyed_layout(
            Layout::Stack,
            fill(),
            move || keys.get(),
            Clone::clone,
            move |ui, key| {
                let key = key.get();
                let selected = state.clone();
                let tab = key.clone();
                ui.page_visibility(
                    move || {
                        selected.with(|s| {
                            s.selected
                                .as_ref()
                                .or_else(|| s.items.first().map(|i| &i.key))
                                == Some(&tab)
                        })
                    },
                    false,
                    0,
                );
                render(ui, &key);
            },
        )
    }

    pub fn navigation_split_view(
        &mut self,
        view: NavigationSplitView,
        sidebar: impl FnOnce(&mut Ui),
        detail: impl FnOnce(&mut Ui),
    ) -> Element {
        self.split_pages(view, sidebar, None::<fn(&mut Ui)>, detail)
    }

    pub fn navigation_split_view_three(
        &mut self,
        view: NavigationSplitView,
        sidebar: impl FnOnce(&mut Ui),
        content: impl FnOnce(&mut Ui),
        detail: impl FnOnce(&mut Ui),
    ) -> Element {
        self.split_pages(view, sidebar, Some(content), detail)
    }

    fn split_pages(
        &mut self,
        view: NavigationSplitView,
        sidebar: impl FnOnce(&mut Ui),
        content: Option<impl FnOnce(&mut Ui)>,
        detail: impl FnOnce(&mut Ui),
    ) -> Element {
        use NavigationPane::*;
        let three = content.is_some();
        let limit = view
            .breakpoint
            .unwrap_or(view.sidebar_width + if three { view.content_width } else { 0. } + 400.);
        let compact = signal(untrack(|| self.inner.borrow().viewport.get().width < limit));
        let row = self.row(fill(), |ui| {
            ui.split_page(&view, &compact, Sidebar, None, sidebar);
            if let Some(content) = content {
                ui.split_page(&view, &compact, Content, Some(Sidebar), content);
            }
            ui.split_page(
                &view,
                &compact,
                Detail,
                Some(if three { Content } else { Sidebar }),
                detail,
            );
        });
        self.inner
            .borrow_mut()
            .split_sizes
            .insert(row.id, (limit, compact));
        row
    }

    fn split_page(
        &mut self,
        view: &NavigationSplitView,
        compact: &Signal<bool>,
        pane: NavigationPane,
        previous: Option<NavigationPane>,
        build: impl FnOnce(&mut Ui),
    ) {
        use NavigationPane::*;
        let width = match pane {
            Sidebar => Some(view.sidebar_width),
            Content => Some(view.content_width),
            Detail => None,
        };
        let size = compact.clone();
        self.column(fill(), |ui| {
            let narrow = compact.clone();
            let selection = view.clone();
            let active = move || {
                let current = selection.current();
                pane == current
                    || (pane == Detail && previous == Some(Sidebar) && current == Content)
            };
            let show = active.clone();
            ui.page_visibility(move || !narrow.get() || show(), false, 0);
            if let Some(back_to) = previous {
                let back = view.clone();
                let narrow = compact.clone();
                ui.show_when(
                    move || narrow.get() && active(),
                    move |ui| {
                        let back = back.clone();
                        ui.back_button(back.back_label.clone(), move || back.show(back_to));
                    },
                );
            }
            ui.column(fill(), build);
        })
        .style(move || match width {
            Some(w) if !size.get() => style! {width:w,shrink:1,min_width:0},
            _ => fill(),
        });
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn app() -> Ui {
        Ui::new("Library", "dev.test.library", 900., 500.)
    }
    unsafe extern "C" fn measure(_: *mut c_void, _: u32, _: f32, _: f32) -> UiSize {
        UiSize {
            width: 80.,
            height: 24.,
        }
    }
    fn layout(ui: &mut Ui, width: f32) {
        let mut out = Frames::default();
        let mut commands = Commands::default();
        for _ in 0..8 {
            unsafe {
                assert_eq!(eidos_ui_updates(ui, &mut commands), 1);
                assert_eq!(
                    eidos_ui_layout(
                        ui,
                        width,
                        500.,
                        Some(measure),
                        std::ptr::null_mut(),
                        &mut out
                    ),
                    1,
                    "{}",
                    ui.error.borrow()
                );
            }
            if ui.inner.borrow().pending.is_empty() {
                return;
            }
        }
        panic!("navigation layout did not settle")
    }
    fn id(ui: &Ui, name: &str) -> u32 {
        ui.inspect()
            .into_iter()
            .find(|n| n.label == name || n.text == name)
            .unwrap()
            .id
    }
    fn click(ui: &mut Ui, id: u32) {
        assert_eq!(unsafe { eidos_ui_event(ui, id, 0, Bytes::default(), 0) }, 1);
    }
    fn back(ui: &mut Ui) {
        let target = ui
            .inspect()
            .iter()
            .find(|n| {
                n.kind == CONTENT_BUTTON && n.label == "Back" && !ui.inner.borrow().hidden(n.id)
            })
            .unwrap()
            .id;
        click(ui, target);
    }

    #[test]
    fn row_position_and_selection_do_not_replace_the_name() {
        let mut ui = app();
        let selected = signal(false);
        let position = signal("1 of 5");
        let read = selected.clone();
        let row = ui.selectable_row(
            "Inbox",
            move || read.get(),
            || {},
            |ui| {
                ui.text(|| "Inbox".into());
            },
        );
        row.button_accessible_label(|| "Inbox, Work".into());
        let read = position.clone();
        row.accessible_details(move || (read.get().into(), String::new()));
        row.on_middle_click(|| {});
        layout(&mut ui, 320.);
        selected.set(true);
        position.set("2 of 5");
        layout(&mut ui, 320.);
        assert_eq!(id(&ui, "Inbox, Work"), row.id);
        let inner = ui.inner.borrow();
        let changes = &inner.outgoing;
        assert!(changes
            .iter()
            .any(|c| c.id == row.id && c.op == 35 && c.checked));
        assert!(changes
            .iter()
            .any(|c| c.id == row.id && c.op == 53 && c.text == b"2 of 5" && c.label.is_empty()));
        assert!(!changes
            .iter()
            .any(|c| c.id == row.id && matches!(c.op, 0 | 1 | 41 | 63)));
    }

    #[test]
    fn selectable_row_retains_selection_and_enabled_binding_across_theme_changes() {
        let mut ui = app();
        let selected = signal(false);
        let enabled = signal(true);
        let label = signal("Inbox");
        let clicks = signal(0);
        let read = selected.clone();
        let count = clicks.clone();
        let row = ui.selectable_row(
            "Inbox",
            move || read.get(),
            move || count.update(|n| *n += 1),
            |ui| {
                ui.text(|| "Mail".into());
                ui.text(|| "Unread".into());
            },
        );
        let read = label.clone();
        row.button_accessible_label(move || read.get().into());
        let tokens = ui.tokens();
        let read = enabled.clone();
        row.style(move || Style {
            enabled: Some(read.get()),
            ..tokens.list_item_style()
        });
        let first = id(&ui, "Mail");
        let second = id(&ui, "Unread");
        layout(&mut ui, 320.);
        let geometry = |ui: &Ui| {
            let inner = ui.inner.borrow();
            let a = inner.previous[&first];
            let b = inner.previous[&second];
            (a.x, b.x - a.x - a.width, inner.previous[&row.id].height)
        };
        assert_eq!(geometry(&ui), (10., 8., 36.));
        selected.set(true);
        enabled.set(false);
        label.set("Inbox, selected");
        let mut theme = DesignTokens::new();
        theme.set("list-item/gap", 12.);
        theme.set("list-item/inset", 14.);
        theme.set("list-item/padding", 9.);
        ui.set_tokens(theme).unwrap();
        layout(&mut ui, 320.);
        assert_eq!(geometry(&ui), (14., 12., 42.));
        assert_eq!(id(&ui, "Inbox, selected"), row.id);
        {
            let inner = ui.inner.borrow();
            let changes = &inner.outgoing;
            assert!(changes.iter().all(|c| !matches!(c.op, 0 | 1)));
            assert!(changes
                .iter()
                .any(|c| c.id == row.id && c.op == 41 && c.label == "Inbox, selected"));
            assert_eq!(
                changes
                    .iter()
                    .filter(|c| c.id == row.id && c.op == 35)
                    .map(|c| c.checked)
                    .collect::<Vec<_>>(),
                [true]
            );
            assert_eq!(inner.nodes[&row.id].appearance.enabled, 0);
        }
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, row.id, 0, Bytes::default(), 0) },
            0
        );
        assert_eq!(clicks.get(), 0);
        ui.set_tokens(DesignTokens::new()).unwrap();
        layout(&mut ui, 320.);
        assert_eq!(geometry(&ui), (10., 8., 36.));
        assert_eq!(ui.inner.borrow().nodes[&row.id].appearance.enabled, 0);
        assert!(ui
            .inner
            .borrow()
            .outgoing
            .iter()
            .all(|c| !matches!(c.op, 0 | 1 | 35)));
        enabled.set(true);
        click(&mut ui, row.id);
        assert_eq!(clicks.get(), 1);
        assert!(selected.get());
    }

    #[test]
    fn pushed_instances_have_distinct_lifetimes_and_ignore_hidden_events() {
        let mut ui = app();
        let path = NavigationStack::new(0);
        let push = path.clone();
        let mounts = Rc::new(Cell::new(0));
        let count = mounts.clone();
        ui.navigation_stack(path.clone(), move |ui, route| {
            count.set(count.get() + 1);
            let push = push.clone();
            let route = *route;
            ui.button(format!("Open {}", count.get()), move || {
                push.push(route + 1)
            });
            ui.input(format!("Draft {}", count.get()), signal(String::new()));
        });
        layout(&mut ui, 360.);
        let root = id(&ui, "Open 1");
        let draft = id(&ui, "Draft 1");
        let editor = Element {
            inner: Rc::downgrade(&ui.inner),
            id: draft,
        };
        let focus = editor.focused();
        let snapshot = [1u32.to_le_bytes(), draft.to_le_bytes(), 0u32.to_le_bytes()].concat();
        assert_eq!(
            unsafe {
                eidos_ui_focus(
                    &mut ui,
                    Bytes {
                        data: snapshot.as_ptr(),
                        len: snapshot.len(),
                    },
                )
            },
            1
        );
        assert!(focus.get());
        let bytes = b"Edit";
        assert_eq!(
            unsafe {
                eidos_ui_event(
                    &mut ui,
                    draft,
                    1,
                    Bytes {
                        data: bytes.as_ptr(),
                        len: bytes.len(),
                    },
                    0,
                )
            },
            1
        );
        click(&mut ui, root);
        layout(&mut ui, 360.);
        assert!(ui.inner.borrow().hidden(root));
        assert!(!focus.get());
        editor.request_focus();
        assert!(ui.inner.borrow().pending.is_empty());
        click(&mut ui, root);
        assert_eq!(path.depth(), 2);
        path.push(1);
        layout(&mut ui, 360.);
        assert_eq!(mounts.get(), 3);
        assert_eq!(path.current(), 1);
        let removed = id(&ui, "Draft 3");
        back(&mut ui);
        assert!(!ui.inner.borrow().nodes.contains_key(&removed));
        assert_eq!(path.depth(), 2);
        back(&mut ui);
        layout(&mut ui, 360.);
        assert_eq!(id(&ui, "Edit"), draft);
        assert!(!ui.inner.borrow().hidden(root));
        assert!(!path.pop());
        assert_eq!(mounts.get(), 3);
    }

    #[test]
    fn split_uses_local_width_and_preserves_all_three_pages() {
        let mut ui = app();
        let view = NavigationSplitView::new().breakpoint(650.);
        let width = signal(320.);
        let size = width.clone();
        ui.column(Style::default(), |ui| {
            ui.navigation_split_view_three(
                view.clone(),
                |ui| {
                    ui.text(|| "Library".into());
                },
                |ui| {
                    ui.text(|| "Chapter".into());
                },
                |ui| {
                    ui.input("Note", signal("Unsent".into()));
                },
            );
        })
        .style(move || style! {width:size.get(),height:320});
        layout(&mut ui, 900.);
        let side = id(&ui, "Library");
        let list = id(&ui, "Chapter");
        let draft = id(&ui, "Note");
        let visibility = |ui: &Ui| [side, list, draft].map(|i| !ui.inner.borrow().hidden(i));
        assert_eq!(visibility(&ui), [true, false, false]);
        view.show(NavigationPane::Detail);
        layout(&mut ui, 900.);
        assert_eq!(visibility(&ui), [false, false, true]);
        width.set(850.);
        layout(&mut ui, 900.);
        assert_eq!(visibility(&ui), [true, true, true]);
        let inner = ui.inner.borrow();
        assert!(inner.previous[&list].x > inner.previous[&side].x);
        assert!(inner.previous[&draft].x > inner.previous[&list].x);
        assert!(inner.previous[&draft].width > 100.);
        drop(inner);
        width.set(310.);
        layout(&mut ui, 900.);
        assert_eq!(visibility(&ui), [false, false, true]);
        assert_eq!(id(&ui, "Unsent"), draft);
        back(&mut ui);
        assert_eq!(visibility(&ui), [false, true, false]);
        back(&mut ui);
        assert_eq!(visibility(&ui), [true, false, false]);
        assert_eq!(view.current(), NavigationPane::Sidebar);
    }

    #[test]
    fn tab_keys_survive_reordering_and_sections_keep_selection() {
        let mut ui = app();
        let tabs = signal(ChoiceState {
            items: ["A", "B"]
                .into_iter()
                .map(|name| Choice {
                    key: name.into(),
                    label: name.into(),
                })
                .collect(),
            selected: None,
        });
        ui.tab_view("Pages", tabs.clone(), |ui, key| {
            ui.input(key, signal(key.into()));
        });
        let a = id(&ui, "A");
        let b = id(&ui, "B");
        assert!(ui.inner.borrow().hidden(b));
        tabs.update(|v| {
            v.selected = Some("B".into());
            v.items.reverse();
        });
        assert_eq!(id(&ui, "B"), b);
        assert!(ui.inner.borrow().hidden(a));
        assert!(!ui.inner.borrow().hidden(b));
        tabs.update(|v| {
            v.items.pop();
        });
        assert!(!ui.inner.borrow().nodes.contains_key(&a));
        let open = signal(true);
        let picked = signal(false);
        let write = picked.clone();
        let read = picked.clone();
        ui.sidebar_section("Favorites", open.clone(), |ui| {
            ui.list_item(
                ListItem::new("Inbox").selected(move || read.get()),
                move || write.set(true),
            );
        });
        let row = id(&ui, "Inbox");
        open.set(false);
        click(&mut ui, row);
        assert!(!picked.get());
        open.set(true);
        click(&mut ui, row);
        assert!(picked.get());
        assert!(ui
            .inner
            .borrow()
            .pending
            .iter()
            .any(|c| c.op == 35 && c.id == row && c.checked));
    }
    fn send(ui: &mut Ui, host: u32, revision: u64, kind: u32, a: u32, b: u32) {
        let mut data = revision.to_le_bytes().to_vec();
        for word in [kind, a, b] {
            data.extend(word.to_le_bytes());
        }
        assert_eq!(
            unsafe {
                eidos_ui_extension_event(
                    ui,
                    host,
                    Bytes {
                        data: data.as_ptr(),
                        len: data.len(),
                    },
                )
            },
            1
        );
    }

    #[test]
    fn native_navigation_guards_actions_and_pops_by_revision() {
        let mut ui = app();
        let acted = signal(0);
        let write = acted.clone();
        let path = NavigationStack::new(1)
            .title(ToString::to_string)
            .action("Save", move |page| write.set(*page));
        apple::navigation(&mut ui, path.clone(), |ui, page| {
            let name = page.to_string();
            ui.text(move || name.clone());
        });
        let host = id(&ui, "Navigation");
        path.push(2);
        let child = id(&ui, "2");
        send(&mut ui, host, 1, 0, 0, 0);
        send(&mut ui, host, 1, 2, 1, 0);
        send(&mut ui, host, 2, 2, 0, 0);
        assert_eq!(acted.get(), 0);
        assert_eq!(path.depth(), 2);
        send(&mut ui, host, 2, 2, 1, 0);
        assert_eq!(acted.get(), 2);
        send(&mut ui, host, 2, 0, 0, 0);
        assert_eq!(path.depth(), 1);
        assert!(!ui.inner.borrow().nodes.contains_key(&child));
    }

    #[test]
    fn native_tab_reorder_invalidates_selection_but_accepts_content_size() {
        let mut ui = app();
        let state = signal(ChoiceState {
            selected: None,
            items: ["A", "B"]
                .map(|key| Choice {
                    key: key.into(),
                    label: key.into(),
                })
                .to_vec(),
        });
        let outer = apple::tabs(
            &mut ui,
            "Pages".into(),
            state.clone(),
            |_| Some(Icon::Back),
            |ui, key| {
                ui.input(key, signal(key.into()));
            },
        );
        let host = id(&ui, "Pages");
        let a = id(&ui, "A");
        state.update(|s| s.items.reverse());
        send(&mut ui, host, 1, 0, 1, 0);
        send(&mut ui, host, 2, 0, 2, 0);
        assert_eq!(state.get().selected, None);
        send(&mut ui, host, 2, 0, 1, 0);
        assert_eq!(state.get().selected.as_deref(), Some("A"));
        assert_eq!(id(&ui, "A"), a);
        send(&mut ui, host, 1, 1, 300, 240);
        layout(&mut ui, 360.);
        let inner = ui.inner.borrow();
        let holder = inner.nodes[&inner.nodes[&a].parent.unwrap()]
            .parent
            .unwrap();
        assert_eq!(inner.previous[&holder].width, 300.);
        assert_eq!(inner.previous[&holder].height, 240.);
        assert_eq!(inner.previous[&host].width, inner.previous[&outer.id].width);
        assert_eq!(inner.previous[&host].height, 500.);
    }
}
