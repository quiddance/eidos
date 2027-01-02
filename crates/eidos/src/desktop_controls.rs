use super::*;

impl Element {
    fn desktop_property(&self, op: u32, read: impl Fn() -> (bool, u32, String) + 'static) {
        let element = self.clone();
        let mut last = None;
        self.retain(effect(move || {
            let next = read();
            if last.as_ref() == Some(&next) {
                return;
            }
            element.desktop_command(op, next.0, next.1, &next.2);
            last = Some(next);
        }));
    }

    fn desktop_command(&self, op: u32, checked: bool, index: u32, text: &str) {
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        let mut inner = inner.borrow_mut();
        if inner.dispatcher.is_closing() {
            return;
        }
        let Some(node) = inner.nodes.get(&self.id) else {
            return;
        };
        let kind = node.kind;
        assert!(
            match op {
                81 | 82 => kind == CONTENT_BUTTON,
                83 => kind == 6 && !text.trim().is_empty() && !text.contains('\0'),
                84 | 85 => kind == 4,
                86 | 87 => matches!(kind, 3 | CONTENT_BUTTON),
                _ => false,
            },
            "invalid desktop control property"
        );
        inner.pending.retain(|c| c.id != self.id || c.op != op);
        inner.pending.push(OwnedCommand {
            id: self.id,
            op,
            kind,
            index,
            checked,
            text: text.as_bytes().to_vec(),
            ..Default::default()
        });
    }

    /// Name the scrolling region separately from its children.
    pub fn scroll_accessible_label(&self, read: impl Fn() -> String + 'static) {
        self.desktop_property(83, move || (false, 0, read()));
    }

    /// Center single-line input text or select the value on focus. Pass both options together.
    pub fn input_options(&self, centered: bool, select_all_on_focus: bool) {
        self.desktop_command(
            84,
            false,
            u32::from(centered) | (u32::from(select_all_on_focus) << 1),
            "",
        );
    }

    /// Request the system character picker for the current editor on macOS.
    pub fn macos_show_character_picker(&self) {
        self.desktop_command(85, false, 0, "");
    }

    /// Exclude a button from accessibility during a transition. Disable its action separately.
    pub fn button_accessibility_hidden(&self, read: impl Fn() -> bool + 'static) {
        self.desktop_property(86, move || (read(), 0, String::new()));
    }

    /// Tint the button background with the macOS accent. Zero restores the normal fill.
    pub fn macos_accent_fill(&self, read: impl Fn() -> f32 + 'static) {
        self.desktop_property(87, move || {
            (
                false,
                (read().clamp(0., 1.) * 255.).round() as u32,
                String::new(),
            )
        });
    }
}

impl Ui {
    /// The caller owns selection. Activating the selected button never clears it automatically.
    pub fn toggle_button_content(
        &mut self,
        label: impl Into<String>,
        selected: impl Fn() -> bool + 'static,
        clicked: impl FnMut() + 'static,
        build: impl FnOnce(&mut Ui),
    ) -> Element {
        let label = label.into();
        assert!(
            !label.trim().is_empty(),
            "a toggle needs an accessible name"
        );
        let button = self.create_indexed(
            CONTENT_BUTTON,
            Some(self.parent),
            Style::default(),
            String::new(),
            label,
            false,
            Some(ControlBinding::Click(Rc::new(RefCell::new(clicked)), None)),
            9,
        );
        build(&mut Ui::context(
            self.inner.clone(),
            button.id,
            self.token_usage.clone(),
        ));
        button.desktop_property(81, move || (selected(), 0, String::new()));
        button
    }

    /// A disclosure button with custom content. Bind the panel's visibility to the same signal.
    pub fn expander_button(
        &mut self,
        label: impl Into<String>,
        expanded: Signal<bool>,
        build: impl FnOnce(&mut Ui),
    ) -> Element {
        let write = expanded.clone();
        let button = self.button_content(label, move || write.update(|v| *v = !*v), build);
        button.desktop_property(82, move || (expanded.get(), 0, String::new()));
        button
    }

    /// Place next to a content button for a split action with independent styles and enabled states.
    pub fn menu_button_content<K: Clone + Eq + 'static>(
        &mut self,
        label: impl Into<String>,
        items: impl Fn() -> Vec<MenuItem<K>> + 'static,
        select: impl FnMut(K) + 'static,
        build: impl FnOnce(&mut Ui),
    ) -> Element {
        let menu = self.menu(items, select);
        let button = self.button_content(label, || {}, build);
        let anchor = button.clone();
        let show: Action = Rc::new(RefCell::new(move || {
            let _ = menu.show(&anchor);
        }));
        self.inner
            .borrow_mut()
            .nodes
            .get_mut(&button.id)
            .unwrap()
            .binding = Some(ControlBinding::Click(show, None));
        button
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn controlled_tiles_reveal_and_expand_without_moving_focus() {
        let mut ui = Ui::new("Grid", "dev.test.grid", 320., 200.);
        let selected = signal(true);
        let read = selected.clone();
        let scroll = ui.scroll(Style::default(), |ui| {
            let tile = ui.toggle_button_content(
                "Star",
                move || read.get(),
                || {},
                |ui| {
                    ui.icon(Icon::Add);
                },
            );
            tile.scroll_into_view();
            tile.scroll_into_view_centered();
        });
        scroll.scroll_accessible_label(|| "Icons".into());
        let expanded = signal(false);
        let header = ui.expander_button("Options", expanded.clone(), |ui| {
            ui.icon(Icon::More);
        });
        let tile = ui
            .inner
            .borrow()
            .pending
            .iter()
            .find(|c| c.op == 81)
            .unwrap()
            .id;
        for id in [tile, header.id] {
            assert_eq!(
                unsafe { eidos_ui_event(&mut ui, id, 0, Bytes::default(), 0) },
                1
            );
        }
        assert!(selected.get() && expanded.get());
        let mut inner = ui.inner.borrow_mut();
        inner.flush_scroll_targets();
        assert!(inner
            .pending
            .iter()
            .any(|c| c.op == 64 && c.checked && c.id == tile));
        assert!(inner.pending.iter().any(|c| c.op == 82 && c.checked));
        assert!(!inner.pending.iter().any(|c| c.op == 13));
    }
}
