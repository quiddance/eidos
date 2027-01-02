//! Button presentation and opt-in observation of native input.
use super::*;

pub(super) const CONTENT_BUTTON: u32 = 15;
pub(super) const ICON: u32 = 16;

/// A native presentation hint. No variant changes the action or assigns a shortcut.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum ButtonVariant {
    #[default]
    Automatic,
    Prominent,
    Plain,
    Destructive,
}

/// A semantic glyph. Use a label for standalone icons that convey information.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Icon {
    Add,
    Remove,
    Close,
    Search,
    Settings,
    Back,
    Forward,
    Check,
    Delete,
    More,
    Note,
    Checklist,
    Link,
}

impl Icon {
    pub(super) fn name(self) -> &'static str {
        match self {
            Self::Add => "add",
            Self::Remove => "remove",
            Self::Close => "close",
            Self::Search => "search",
            Self::Settings => "settings",
            Self::Back => "back",
            Self::Forward => "forward",
            Self::Check => "check",
            Self::Delete => "delete",
            Self::More => "more",
            Self::Note => "note",
            Self::Checklist => "checklist",
            Self::Link => "link",
        }
    }
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct ButtonState {
    pub hovered: bool,
    pub pressed: bool,
    pub focused: bool,
    pub disabled: bool,
}

/// Native pointer feedback for a plain content button on macOS and Windows.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct ButtonFeedback {
    pub hover: Color,
    pub pressed: Color,
    /// Use the current AppKit label color and the alpha from each fill.
    pub macos_label_foreground: bool,
    /// Hover transition duration in milliseconds. Reduce Motion disables it.
    pub macos_hover_ms: u16,
}

#[track_caller]
fn validate_template_key(key: &str) {
    assert!(
        !key.trim().is_empty() && !key.chars().any(char::is_control),
        "a template icon needs a nonblank key without control characters"
    );
}

impl Ui {
    /// Creates an icon with no separate accessibility stop.
    #[track_caller]
    pub fn icon(&mut self, icon: Icon) -> Element {
        self.labeled_icon(icon, "")
    }

    /// Displays a decorative template supplied by the Apple host. Other hosts
    /// and Apple hosts without a matching image use the semantic fallback.
    /// The key must contain non-whitespace text and no control characters.
    #[track_caller]
    pub fn template_icon(&mut self, key: impl Into<String>, fallback: Icon) -> Element {
        self.labeled_template_icon(key, fallback, "")
    }

    /// Displays a template icon with an accessible name. An empty name makes it decorative.
    #[track_caller]
    pub fn labeled_template_icon(
        &mut self,
        key: impl Into<String>,
        fallback: Icon,
        label: impl Into<String>,
    ) -> Element {
        let key = key.into();
        validate_template_key(&key);
        #[cfg(target_vendor = "apple")]
        let name = format!("{}:{key}", fallback.name());
        #[cfg(not(target_vendor = "apple"))]
        let name = fallback.name();
        self.symbol(name, label.into())
    }

    /// Requests an Apple host template without a semantic fallback.
    /// An empty label makes the icon decorative. Check the key with
    /// `EidosNativeRegistry.hasTemplateImage` before mounting. A missing image
    /// triggers a native precondition failure.
    #[cfg(target_vendor = "apple")]
    #[track_caller]
    pub fn required_template_icon(
        &mut self,
        key: impl Into<String>,
        label: impl Into<String>,
    ) -> Element {
        let key = key.into();
        validate_template_key(&key);
        self.symbol(format!("required:{key}"), label.into())
    }

    /// Creates an icon with an accessible description.
    #[track_caller]
    pub fn labeled_icon(&mut self, icon: Icon, label: impl Into<String>) -> Element {
        self.symbol(icon.name(), label.into())
    }

    #[track_caller]
    pub(super) fn symbol(&mut self, name: impl Into<String>, label: String) -> Element {
        self.create(
            ICON,
            Some(self.parent),
            Style::default(),
            name.into(),
            label,
            false,
            None,
        )
    }

    /// Builds a single native button containing a row of decorative views.
    /// The label names the entire action for assistive technologies.
    ///
    /// ```
    /// use eidos::{ui, Icon, Ui};
    /// let mut ui = Ui::new("Actions", "dev.example.actions", 320., 180.);
    /// ui! { ui,
    ///     button("Add task", || {}) {
    ///         icon(Icon::Add);
    ///         text("Add task");
    ///     }
    /// }
    /// ```
    #[track_caller]
    pub fn button_content(
        &mut self,
        label: impl Into<String>,
        clicked: impl FnMut() + 'static,
        build: impl FnOnce(&mut Ui),
    ) -> Element {
        let label = label.into();
        assert!(
            !label.trim().is_empty(),
            "a content button needs an accessible label"
        );
        let element = self.create(
            CONTENT_BUTTON,
            Some(self.parent),
            Style::default(),
            String::new(),
            label,
            false,
            Some(ControlBinding::Click(Rc::new(RefCell::new(clicked)), None)),
        );
        build(&mut Ui::context(
            self.inner.clone(),
            element.id,
            self.token_usage.clone(),
        ));
        element
    }
}

impl Element {
    /// Uses a WinUI FontIcon for this decorative icon. Supply a Windows font
    /// family or bundled font URI with its family name, a glyph, and a size
    /// in DIPs. Other hosts keep the icon's original artwork.
    ///
    /// Call once while building an unlabeled icon. Give the parent button
    /// its own accessible name.
    #[track_caller]
    pub fn windows_font_icon(&self, family: impl Into<String>, glyph: char, size: f32) {
        if cfg!(not(any(windows, test))) {
            return;
        }
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        let mut inner = inner.borrow_mut();
        let Some(node) = inner.nodes.get(&self.id) else {
            return;
        };
        assert!(
            node.kind == ICON && node.label.is_empty(),
            "windows_font_icon requires an unlabeled icon"
        );
        let family = family.into();
        assert!(
            !family.trim().is_empty() && family.len() <= 1024 && !family.contains(char::is_control),
            "invalid Windows icon font family"
        );
        assert!(
            !glyph.is_control() && !glyph.is_whitespace(),
            "invalid Windows icon glyph"
        );
        assert!((0.001..=4096.).contains(&size), "invalid Windows icon size");
        let create = inner
            .pending
            .iter()
            .rposition(|c| c.id == self.id && c.op == 0)
            .expect("windows_font_icon must be set at creation");
        assert!(
            !inner.pending[create + 1..]
                .iter()
                .any(|c| c.id == self.id && c.op == 105),
            "windows_font_icon can only be set once"
        );
        inner.pending.insert(
            create + 1,
            OwnedCommand {
                op: 105,
                id: self.id,
                kind: ICON,
                text: family.into_bytes(),
                label: glyph.to_string(),
                index: (size * 1000.).round() as u32,
                ..Default::default()
            },
        );
    }

    /// Binds native hover and press fills to a content button. Return `None`
    /// to restore normal feedback. Hosts other than AppKit and WinUI ignore it.
    #[track_caller]
    pub fn button_feedback(&self, read: impl Fn() -> Option<ButtonFeedback> + 'static) {
        let weak = self.inner.clone();
        let id = self.id;
        let mut last = None;
        self.retain(effect(move || {
            let next = read();
            let Some(inner) = weak.upgrade() else { return };
            let mut inner = inner.borrow_mut();
            let Some(node) = inner.nodes.get(&id) else {
                return;
            };
            assert_eq!(
                node.kind, CONTENT_BUTTON,
                "button_feedback requires button_content"
            );
            if last == next {
                return;
            }
            let feedback = next.unwrap_or_default();
            inner.pending.push(OwnedCommand {
                op: 50,
                id,
                checked_code: Some(next.map_or(0, |f| 1 + u8::from(f.macos_label_foreground))),
                kind: feedback.hover.0,
                index: feedback.pressed.0,
                parent: feedback.macos_hover_ms.into(),
                ..Default::default()
            });
            last = next;
        }));
    }

    /// Handles a middle click separately from the primary action on macOS,
    /// Windows, and Linux. Calling this again replaces the previous handler.
    /// Other hosts retain the ordinary button behavior.
    #[track_caller]
    pub fn on_middle_click(&self, action: impl FnMut() + 'static) {
        if cfg!(not(any(
            target_os = "macos",
            windows,
            target_os = "linux",
            test
        ))) {
            return;
        }
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        let mut inner = inner.borrow_mut();
        let Some(node) = inner.nodes.get_mut(&self.id) else {
            return;
        };
        assert!(
            matches!(node.kind, 3 | CONTENT_BUTTON),
            "on_middle_click requires a button"
        );
        let previous = node.middle_click.replace(Rc::new(RefCell::new(action)));
        if previous.is_none() {
            inner.pending.push(OwnedCommand {
                op: 63,
                id: self.id,
                ..Default::default()
            });
        }
        drop(inner);
        drop(previous);
    }

    /// Observes a native button for its mounted lifetime. Subscribe only when
    /// you need to render additional feedback. The host draws its own focus ring.
    #[track_caller]
    pub fn button_state(&self) -> Memo<ButtonState> {
        let observed = self.inner.upgrade().and_then(|inner| {
            let mut inner = inner.borrow_mut();
            let node = inner.nodes.get(&self.id)?;
            assert!(
                matches!(node.kind, 3 | CONTENT_BUTTON),
                "button_state requires a button"
            );
            if let Some(ControlBinding::Click(_, Some(value))) = &node.binding {
                return Some(value.clone());
            }
            let mut next = Some(self.id);
            let mut bits = 0;
            while let Some(id) = next {
                let node = &inner.nodes[&id];
                if node.appearance.enabled == 0 {
                    bits = 4;
                    break;
                }
                next = node.parent;
            }
            let value = signal(bits);
            let node = inner.nodes.get_mut(&self.id)?;
            let Some(ControlBinding::Click(_, observed)) = &mut node.binding else {
                return None;
            };
            *observed = Some(value.clone());
            inner.pending.push(OwnedCommand {
                op: 32,
                id: self.id,
                ..Default::default()
            });
            Some(value)
        });
        let focused = self.focused();
        memo(move || {
            let bits = observed.as_ref().map_or(0, Signal::get);
            ButtonState {
                hovered: bits & 1 != 0,
                pressed: bits & 2 != 0,
                disabled: bits & 4 != 0,
                focused: focused.get(),
            }
        })
    }
}

pub(super) fn update(ui: &Ui, id: u32, text: Bytes, bits: u8) -> Result<(), String> {
    if text.len != 0 || bits > 4 {
        return Err("invalid button state".into());
    }
    let observed = {
        let inner = ui.inner.borrow();
        let Some(node) = inner.nodes.get(&id) else {
            return Ok(());
        };
        let Some(ControlBinding::Click(_, value)) = &node.binding else {
            return Err("button state requires a button".into());
        };
        value.clone()
    };
    if let Some(value) = observed {
        value.set(bits);
    }
    // A deferred platform callback can arrive after a conditional was removed.
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn windows_font_icon_keeps_the_named_button_and_original_fallback() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        let family = "ms-appx:///Symbols.ttf#Symbols";
        let before = ui.inner.borrow().nodes.len();
        let button = ui.button_content(
            "Search",
            || {},
            |ui| {
                ui.icon(Icon::Search)
                    .windows_font_icon(family, '🔎', 12.3456);
            },
        );
        let inner = ui.inner.borrow();
        assert_eq!(inner.nodes.len(), before + 2);
        assert_eq!(inner.nodes[&button.id].label, "Search");
        let at = inner.pending.iter().position(|c| c.op == 105).unwrap();
        let cmd = &inner.pending[at];
        let create = &inner.pending[at - 1];
        assert_eq!((create.op, create.kind, create.id), (0, ICON, cmd.id));
        assert_eq!(cmd.text, family.as_bytes());
        assert_eq!(cmd.label, "🔎");
        assert_eq!(cmd.index, 12346);
        let icon = &inner.nodes[&cmd.id];
        assert_eq!(icon.parent, Some(button.id));
        assert!(icon.decorative && icon.label.is_empty() && icon.binding.is_none());
        assert_eq!(icon.text, "search");
    }

    #[test]
    fn windows_font_icon_accepts_standalone_icons_and_validates_parameters() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        ui.icon(Icon::Search).windows_font_icon("Symbols", '★', 16.);
        let oversized = "é".repeat(513);
        for (family, glyph, size) in [
            ("", '★', 16.),
            (" ", '★', 16.),
            ("a\nb", '★', 16.),
            (oversized.as_str(), '★', 16.),
            ("Symbols", ' ', 16.),
            ("Symbols", '\0', 16.),
            ("Symbols", '★', 0.0009),
            ("Symbols", '★', 4097.),
            ("Symbols", '★', f32::NAN),
        ] {
            assert!(std::panic::catch_unwind(|| {
                let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
                ui.icon(Icon::Search).windows_font_icon(family, glyph, size);
            })
            .is_err());
        }
    }

    #[test]
    fn windows_font_icon_rejects_labeled_non_icon_duplicate_and_late_bindings() {
        for case in 0..4 {
            assert!(std::panic::catch_unwind(|| {
                let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
                let icon = match case {
                    0 => ui.labeled_icon(Icon::Search, "Search"),
                    1 => ui.decorative_text(|| "★".into()),
                    _ => ui.icon(Icon::Search),
                };
                if case == 2 {
                    icon.windows_font_icon("Symbols", '★', 16.);
                } else if case == 3 {
                    ui.inner.borrow_mut().pending.clear();
                }
                icon.windows_font_icon("Symbols", '★', 16.);
            })
            .is_err());
        }
    }

    #[test]
    fn windows_palette_recolors_existing_content_without_replacing_the_button() {
        let mut ui = Ui::new("Palette", "org.test.palette", 320., 80.);
        let button = ui.button_content(
            "Back",
            || {},
            |ui| {
                ui.text(|| "‹".into());
            },
        );
        let palette = ui.windows_palette();
        let ink = palette.clone();
        button.style(move || Style {
            foreground: ink.get().filter(|p| p.high_contrast).map(|p| p.foreground),
            ..Default::default()
        });
        button.button_feedback(move || {
            palette
                .get()
                .filter(|p| p.high_contrast)
                .map(|p| ButtonFeedback {
                    hover: p.foreground,
                    pressed: p.background,
                    ..Default::default()
                })
        });
        ui.inner.borrow_mut().pending.clear();
        for (contrast, fg, bg) in [
            (1u32, 0xffd200ff, 0x000000ff),
            (1, 0x110033ff, 0xeeffffff),
            (0, 0x110033ff, 0xeeffffff),
        ] {
            let data: Vec<_> = [2, 1, 1, contrast, fg, bg]
                .into_iter()
                .flat_map(u32::to_le_bytes)
                .collect();
            assert_eq!(
                unsafe {
                    eidos_ui_environment(
                        &mut ui,
                        Bytes {
                            data: data.as_ptr(),
                            len: data.len(),
                        },
                    )
                },
                1
            );
            let mut inner = ui.inner.borrow_mut();
            let updates = std::mem::take(&mut inner.pending);
            assert!(updates
                .iter()
                .all(|c| c.id == button.id && matches!(c.op, 5 | 50)));
            let style = updates.iter().find(|c| c.op == 5).unwrap().appearance;
            let feedback = updates.iter().find(|c| c.op == 50).unwrap();
            assert_eq!(style.foreground_rgba, if contrast == 1 { fg } else { 0 });
            assert_eq!(
                (feedback.kind, feedback.index),
                if contrast == 1 { (fg, bg) } else { (0, 0) }
            );
        }
    }

    #[test]
    fn feedback_round_trips_through_the_native_batch_and_resets() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        let button = ui.button_content("Action", || {}, |_| {});
        let value = signal(None::<ButtonFeedback>);
        let read = value.clone();
        button.button_feedback(move || read.get());
        let mut drain = || {
            let mut batch = Commands::default();
            assert_eq!(unsafe { eidos_ui_updates(&mut ui, &mut batch) }, 1);
            if batch.len == 0 {
                return vec![];
            }
            unsafe { std::slice::from_raw_parts(batch.data, batch.len) }
                .iter()
                .filter(|c| c.op == 50)
                .map(|c| {
                    assert_eq!(c.id, button.id);
                    (c.checked, c.kind, c.index, c.parent)
                })
                .collect::<Vec<_>>()
        };
        assert!(drain().is_empty());
        for semantic in [false, true] {
            let feedback = ButtonFeedback {
                hover: Color(0xfedcba98),
                pressed: Color(0x80000000),
                macos_label_foreground: semantic,
                macos_hover_ms: u16::MAX,
            };
            value.set(Some(feedback));
            assert_eq!(
                drain(),
                [(if semantic { 2 } else { 1 }, 0xfedcba98, 0x80000000, 65535)]
            );
            value.set(Some(feedback));
            assert!(drain().is_empty());
        }
        value.set(None);
        assert_eq!(drain(), [(0, 0, 0, 0)]);
    }

    #[test]
    #[should_panic(expected = "button_feedback requires button_content")]
    fn feedback_rejects_text() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        ui.text(|| "Label".into()).button_feedback(|| None);
    }

    #[test]
    fn template_icon_preserves_fallback_and_keeps_the_button_as_the_only_action() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        let preserve = signal(false);
        let read = preserve.clone();
        let button = ui.button_content(
            "Search",
            || panic!("disabled button activated"),
            |ui| {
                ui.template_icon("catalog:🔎", Icon::Search);
            },
        );
        button.style(move || style! {enabled:false,apple_preserve_disabled_content:read.get()});
        let state = button.button_state();
        for active in [false, true, false] {
            preserve.set(active);
            assert!(state.get().disabled);
            assert_eq!(
                unsafe { eidos_ui_event(&mut ui, button.id, 0, Bytes::default(), 0) },
                0
            );
            let inner = ui.inner.borrow();
            let parent = &inner.nodes[&button.id];
            assert_eq!(parent.label, "Search");
            assert_eq!(parent.appearance.mask & (1 << 28) != 0, active);
            let icon = inner.nodes.values().find(|n| n.kind == ICON).unwrap();
            assert_eq!(icon.parent, Some(button.id));
            assert!(icon.decorative && icon.label.is_empty());
            if cfg!(target_vendor = "apple") {
                assert_eq!(icon.text.split_once(':'), Some(("search", "catalog:🔎")));
            } else {
                assert_eq!(icon.text, "search");
            }
        }
    }

    #[cfg(target_vendor = "apple")]
    #[test]
    fn required_template_icon_preserves_key_and_optional_name() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        for label in ["Status", ""] {
            let icon = ui.required_template_icon("catalog:🔎", label);
            let inner = ui.inner.borrow();
            let node = &inner.nodes[&icon.id];
            assert_eq!(node.kind, ICON);
            assert_eq!(node.text, "required:catalog:🔎");
            assert_eq!(node.label, label);
        }
    }

    #[test]
    fn template_icon_rejects_blank_keys_and_control_characters() {
        for key in ["", "  ", "x\ny", "x\0"] {
            assert!(std::panic::catch_unwind(|| {
                let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
                ui.template_icon(key, Icon::Search);
            })
            .is_err());
        }
    }

    #[test]
    fn decorative_glyphs_keep_identity_and_leave_activation_on_the_button() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        let glyph = signal(String::from("↗"));
        let read = glyph.clone();
        let decoration = ui.decorative_text(move || read.get());
        decoration.style(|| style! {font_family:"Example Icons",font_size:14,secondary_text:true});
        decoration.request_focus();
        assert!(!decoration.focused().get());
        let clicked = signal(false);
        let write = clicked.clone();
        let button = ui.button_content(
            "Open",
            move || write.set(true),
            |ui| {
                ui.decorative_text(|| "↗".into());
            },
        );
        glyph.set("↘".into());
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, button.id, 0, Bytes::default(), 0) },
            1
        );
        assert!(clicked.get());
        let inner = ui.inner.borrow();
        assert_eq!(inner.nodes[&decoration.id].text, "↘");
        assert!(inner.nodes[&decoration.id].decorative);
        assert_eq!(inner.nodes[&button.id].label, "Open");
        assert!(!inner.nodes[&button.id].decorative);
        let ids: Vec<_> = inner
            .pending
            .iter()
            .filter(|c| matches!(c.op, 13 | 14 | 48))
            .map(|c| (c.op, c.id))
            .collect();
        assert_eq!(ids, [(48, decoration.id)]);
    }

    #[test]
    fn content_is_one_button_with_an_explicit_name_and_opt_in_state() {
        let mut ui = Ui::new("Buttons", "dev.test.buttons", 300., 100.);
        let clicks = signal(0);
        let count = clicks.clone();
        let button = ui.button_content(
            "Add",
            move || count.update(|n| *n += 1),
            |ui| {
                ui! { ui, icon(Icon::Add); column() { text("Add"); } }
            },
        );
        let event = |ui: &mut Ui, kind, value| unsafe {
            eidos_ui_event(ui, button.id, kind, Bytes::default(), value)
        };
        assert_eq!(ui.inspect()[1].label, "Add");
        assert!(!ui.inner.borrow().pending.iter().any(|c| c.op == 32));
        let state = button.button_state();
        let again = button.button_state();
        assert_eq!(
            ui.inner
                .borrow()
                .pending
                .iter()
                .filter(|c| c.op == 32)
                .count(),
            1
        );
        assert_eq!(event(&mut ui, 4, 3), 1);
        assert!(state.get().hovered && again.get().pressed);
        assert_eq!(event(&mut ui, 4, 9), 0);
        assert!(state.get().pressed);
        assert_eq!(event(&mut ui, 0, 0), 1);
        button.style(|| style! {enabled: false});
        assert_eq!(event(&mut ui, 4, 4), 1);
        assert!(state.get().disabled && !state.get().pressed);
        assert_eq!(event(&mut ui, 0, 0), 0);
        assert_eq!(clicks.get(), 1);
        remove_nodes(&ui.inner, button.id);
        assert_eq!(state.get(), ButtonState::default());
        assert_eq!(event(&mut ui, 4, 1), 1);
        assert_eq!(state.get(), ButtonState::default());
    }

    #[test]
    fn macos_label_foreground_is_opt_in_and_defers_to_explicit_color() {
        assert_eq!(Style::default().appearance().mask, 0);
        let label = style! {macos_label_foreground:true}.appearance();
        assert_eq!(label.mask, 1 << 29);
        let explicit = style! {macos_label_foreground:true,foreground:0x123456ffu32}.appearance();
        assert_eq!(explicit.mask, 2);
        assert_eq!(explicit.foreground_rgba, 0x123456ff);
    }

    #[test]
    fn variants_restore_native_appearance_without_affecting_explicit_color() {
        for (variant, bit) in [
            (ButtonVariant::Automatic, 0),
            (ButtonVariant::Prominent, 1 << 15),
            (ButtonVariant::Plain, 1 << 16),
            (ButtonVariant::Destructive, 1 << 17),
        ] {
            let a = style! {button_variant: variant, apple::glass: true, foreground: 0x123456ffu32}
                .appearance();
            assert_eq!(a.mask, bit | (1 << 18) | 2);
            assert_eq!(a.foreground_rgba, 0x123456ff);
        }
        assert_eq!(Style::default().appearance().mask, 0);
    }

    #[test]
    #[should_panic(expected = "nested controls")]
    fn decorative_descendants_cannot_steal_activation() {
        let mut ui = Ui::new("Buttons", "dev.test.buttons", 300., 100.);
        ui! { ui, button("Outer", || {}) { row() { button("Inner", || {}); } } }
    }
}
