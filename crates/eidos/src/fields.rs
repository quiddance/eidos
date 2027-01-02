//! Field labels, validation feedback and standard native actions.
use super::*;

pub(super) const SEARCH_FIELD: u32 = 17;
pub(super) const NUMBER_FIELD: u32 = 18;
pub(super) const BADGE: u32 = 19;

/// A persistent label with optional help and a reactive validation message.
pub struct Field {
    label: String,
    description: String,
    required: Box<dyn Fn() -> bool>,
    error: Option<Box<dyn Fn() -> Option<String>>>,
}

impl Field {
    pub fn new(label: impl Into<String>) -> Self {
        let label = label.into();
        assert!(
            !label.trim().is_empty() && !label.contains('\0'),
            "invalid field label"
        );
        Self {
            label,
            description: String::new(),
            required: Box::new(|| false),
            error: None,
        }
    }

    pub fn description(mut self, text: impl Into<String>) -> Self {
        self.description = text.into();
        self
    }

    /// Marks the field visually and for accessibility. The app owns validation.
    pub fn required(self, required: bool) -> Self {
        self.required_when(move || required)
    }

    pub fn required_when(mut self, read: impl Fn() -> bool + 'static) -> Self {
        self.required = Box::new(read);
        self
    }

    /// When present, a nonempty error replaces the description.
    pub fn error(mut self, read: impl Fn() -> Option<String> + 'static) -> Self {
        self.error = Some(Box::new(read));
        self
    }
}

impl Ui {
    /// Builds a labeled editor. Return its element from the closure to attach
    /// accessibility feedback and keep access to focus and submission.
    #[track_caller]
    pub fn field(&mut self, field: Field, build: impl FnOnce(&mut Ui, &str) -> Element) -> Element {
        let Field {
            label,
            description,
            required,
            error,
        } = field;
        let mut result = None;
        self.column(Style::default(), |ui| {
            let tokens = ui.tokens();
            ui.style(move || style! {gap: tokens.number("field/gap").unwrap_or(5.)});
            let required = memo(required);
            let mark = required.clone();
            let title = label.clone();
            ui.text(move || {
                if mark.get() {
                    format!("{title} *")
                } else {
                    title.clone()
                }
            })
            .style(|| style! {font_weight: 600});
            let editor = build(ui, &label);
            let inner = ui.inner.borrow();
            let mut ancestor = inner.nodes.get(&editor.id).and_then(|node| node.parent);
            while let Some(id) = ancestor {
                if id == ui.parent {
                    break;
                }
                ancestor = inner.nodes[&id].parent;
            }
            assert!(
                editor.inner.ptr_eq(&Rc::downgrade(&ui.inner)) && ancestor.is_some(),
                "field must return an editor built inside the field"
            );
            drop(inner);
            let feedback = memo(move || {
                match error
                    .as_ref()
                    .and_then(|read| read())
                    .filter(|s| !s.trim().is_empty())
                {
                    Some(message) => (message, true),
                    None => (description.clone(), false),
                }
            });
            let message = feedback.clone();
            editor.describe(34, label, move || {
                let (text, invalid) = message.get();
                (text, invalid, required.get())
            });
            let visible = feedback.clone();
            ui.show_when(
                move || !visible.get().0.is_empty(),
                move |ui| {
                    let message = feedback.clone();
                    let state = feedback.clone();
                    let tokens = ui.tokens();
                    ui.text(move || message.get().0).style(move || {
                        let mut style = Style::caption(&tokens);

                        if state.get().1 {
                            style.error_text = true;
                            style.font_weight = Some(600);
                            style.foreground = tokens.color("field/error");
                        }
                        style
                    });
                },
            );
            result = Some(editor);
        });
        result.unwrap()
    }

    /// A single-line search editor with a platform clear action.
    #[track_caller]
    pub fn search_field(&mut self, label: impl Into<String>, query: Signal<String>) -> Element {
        self.text_field(SEARCH_FIELD, label.into(), query, 0, false)
    }

    /// A native button with a single decorative icon and an accessible name.
    #[track_caller]
    pub fn icon_button(
        &mut self,
        label: impl Into<String>,
        icon: Icon,
        clicked: impl FnMut() + 'static,
    ) -> Element {
        self.button_content(label, clicked, |ui| {
            ui.icon(icon);
        })
    }

    /// A compact, read-only status or count.
    #[track_caller]
    pub fn badge(&mut self, read: impl Fn() -> String + 'static) -> Element {
        self.labeled_badge("", read)
    }

    /// A badge with a stable description for a short or abbreviated value.
    #[track_caller]
    pub fn labeled_badge(
        &mut self,
        label: impl Into<String>,
        read: impl Fn() -> String + 'static,
    ) -> Element {
        let badge = self.create(
            BADGE,
            Some(self.parent),
            style! {align_self: Align::Start},
            String::new(),
            label.into(),
            false,
            None,
        );
        badge.text(read);
        badge
    }
}

impl Element {
    /// Set the WinUI TextBox length limit for [Ui::input] in UTF-16 code units.
    /// Pass zero to remove the limit. This leaves the bound signal unchanged.
    /// Other platforms ignore this call.
    ///
    /// # Panics
    /// On Windows, the live target must be an ordinary input and the limit
    /// must fit in an i32.
    #[track_caller]
    pub fn windows_max_length(&self, units: u32) {
        if cfg!(not(any(target_os = "windows", test))) {
            return;
        }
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
        assert_eq!(node.kind, 4, "windows_max_length requires ui.input");
        assert!(units <= i32::MAX as u32, "length exceeds WinUI MaxLength");
        inner.pending.push(OwnedCommand {
            op: 67,
            id: self.id,
            kind: 4,
            index: units,
            ..Default::default()
        });
    }

    /// Configure a [Ui::input] when building it. Supply horizontal and vertical
    /// text insets per edge in logical units. Draw a focus indicator in the
    /// surrounding view using [Element::focused].
    pub fn plain_input(&self, horizontal: u16, vertical: u16) {
        self.configure_plain_input(horizontal, vertical, false);
    }

    /// Align the text of a plain [Ui::input] with its layout bounds, plus the
    /// supplied insets. On macOS the native field extends past the horizontal
    /// edges to accommodate AppKit's editor padding. Other platforms use
    /// [Element::plain_input]. Call that method to restore native padding.
    pub fn plain_input_content_bounds(&self, horizontal: u16, vertical: u16) {
        self.configure_plain_input(horizontal, vertical, true);
    }

    fn configure_plain_input(&self, horizontal: u16, vertical: u16, content_bounds: bool) {
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        let mut inner = inner.borrow_mut();
        let Some(node) = inner.nodes.get(&self.id) else {
            return;
        };
        assert_eq!(node.kind, 4, "plain_input requires ui.input");
        let layout = node.layout;
        inner.tree.mark_dirty(layout).unwrap();
        inner.pending.push(OwnedCommand {
            op: 46,
            id: self.id,
            kind: 4,
            checked: content_bounds,
            index: u32::from(horizontal) | (u32::from(vertical) << 16),
            ..Default::default()
        });
    }

    /// Mark standalone [Ui::text] as a heading at level 1 through 6.
    pub fn accessibility_heading(&self, level: u8) {
        assert!(
            (1..=6).contains(&level),
            "heading level must be 1 through 6"
        );
        self.configure_text(54, u32::from(level), false);
    }

    /// Use SwiftUI to draw a standalone, inset-free, single-line [Ui::text]
    /// label on macOS. Set `inset_free_text: true` in the label's style.
    /// Other platforms keep their native label.
    ///
    /// # Panics
    /// On macOS the label must be nondecorative and nonselectable. Call this
    /// method while building the label, before the first native update.
    #[track_caller]
    pub fn macos_swiftui_text(&self) {
        if cfg!(not(any(target_os = "macos", test))) {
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
            node.kind == 2 && !node.decorative && !node.checked,
            "expected standalone nonselectable ui.text"
        );
        let create = inner
            .pending
            .iter()
            .rposition(|c| c.id == self.id && c.op == 0)
            .expect("macos_swiftui_text must be set at creation");
        if inner
            .pending
            .get(create + 1)
            .is_some_and(|c| c.id == self.id && c.op == 60)
        {
            return;
        }
        inner.pending.insert(
            create + 1,
            OwnedCommand {
                op: 60,
                id: self.id,
                kind: 2,
                ..Default::default()
            },
        );
    }

    /// Center each line horizontally within a standalone [Ui::text] or
    /// [Ui::selectable_text] label. Call this when creating the label.
    pub fn center_text(&self) {
        self.configure_text(61, 0, false);
    }

    /// Opt out of Windows text scaling for [Ui::text] or [Ui::decorative_text].
    pub fn windows_disable_text_scaling(&self) {
        self.configure_text(55, 0, true);
    }

    fn configure_text(&self, op: u32, index: u32, allow_decorative: bool) {
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        let mut inner = inner.borrow_mut();
        let Some(node) = inner.nodes.get(&self.id) else {
            return;
        };
        assert_eq!(node.kind, 2, "expected ui.text");
        assert!(
            allow_decorative || !node.decorative,
            "expected standalone ui.text"
        );
        if op == 55 {
            let layout = node.layout;
            inner.tree.mark_dirty(layout).unwrap();
        } else if op == 54 {
            if let Some(create) = inner
                .pending
                .iter_mut()
                .rev()
                .find(|c| c.id == self.id && c.op == 0)
            {
                // GTK needs the role before attaching the label to a realized tree.
                create.index = index;
            }
        }
        inner.pending.push(OwnedCommand {
            op,
            id: self.id,
            kind: 2,
            index,
            ..Default::default()
        });
    }

    /// Mark a standalone label as a polite Windows UI Automation live region.
    /// Call once when creating each label. Text updates retain the setting.
    /// This sets metadata only. It neither moves focus nor sends a notification.
    /// Other hosts ignore this call.
    ///
    /// # Panics
    /// On Windows, the target must be a nondecorative text label.
    #[track_caller]
    pub fn windows_live_polite(&self) {
        if cfg!(any(target_os = "windows", test)) {
            self.configure_text(66, 0, false);
        }
    }

    /// Request a Windows UI Automation notification from a button or standalone
    /// label. The message leaves the accessible name unchanged. Other hosts
    /// ignore this call. Empty messages are ignored.
    ///
    /// # Panics
    /// On Windows, a live target must be a button or nondecorative label.
    /// Messages must fit in 4096 UTF-8 bytes and contain no NUL.
    #[track_caller]
    pub fn windows_announce_polite(&self, message: impl Into<String>) {
        if cfg!(not(any(target_os = "windows", test))) {
            return;
        }
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        let message = message.into();
        if message.is_empty() {
            return;
        }
        let mut inner = inner.borrow_mut();
        if inner.dispatcher.is_closing() {
            return;
        }
        let Some(node) = inner.nodes.get(&self.id) else {
            return;
        };
        let kind = node.kind;
        assert!(
            matches!(kind, 3 | CONTENT_BUTTON) || (kind == 2 && !node.decorative),
            "expected a button or standalone text"
        );
        assert!(
            message.len() <= 4096 && !message.contains('\0'),
            "invalid announcement"
        );
        inner.pending.push(OwnedCommand {
            op: 59,
            id: self.id,
            kind,
            text: message.into_bytes(),
            ..Default::default()
        });
    }

    /// Bind a spoken name to [Ui::text] independently of its visible text.
    /// Return an empty string to restore the platform default.
    pub fn text_accessible_label(&self, read: impl Fn() -> String + 'static) {
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        {
            let inner = inner.borrow();
            let Some(node) = inner.nodes.get(&self.id) else {
                return;
            };
            assert!(
                node.kind == 2 && !node.decorative,
                "expected standalone ui.text"
            );
        }
        self.describe(47, String::new(), move || (read(), false, false));
    }

    /// Updates the visible placeholder of a retained [Ui::input]. An empty
    /// string clears the placeholder. The original label remains the spoken
    /// name unless you bind [Element::input_accessible_label] separately.
    pub fn input_placeholder(&self, read: impl Fn() -> String + 'static) {
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        {
            let inner = inner.borrow();
            let Some(node) = inner.nodes.get(&self.id) else {
                return;
            };
            assert!(node.kind == 4, "expected ui.input");
        }
        self.describe(69, String::new(), move || (read(), false, false));
    }

    /// Binds a spoken name to [Ui::input] or [Ui::search_field] without changing
    /// the placeholder. Return an empty string to restore the original label.
    pub fn input_accessible_label(&self, read: impl Fn() -> String + 'static) {
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        let original = {
            let inner = inner.borrow();
            let Some(node) = inner.nodes.get(&self.id) else {
                return;
            };
            assert!(
                matches!(node.kind, 4 | SEARCH_FIELD),
                "expected ui.input or ui.search_field"
            );
            node.label.clone()
        };
        self.describe(47, String::new(), move || {
            let name = read();
            let name = if name.is_empty() {
                original.clone()
            } else {
                name
            };
            (name, false, false)
        });
    }

    /// Binds the platform tooltip to this element. An empty string clears it.
    pub fn tooltip(&self, read: impl Fn() -> String + 'static) {
        self.describe(33, String::new(), move || (read(), false, false));
    }

    /// Binds a button's accessibility hint independently of its name and tooltip.
    /// An empty string clears the hint.
    pub fn button_accessible_hint(&self, read: impl Fn() -> String + 'static) {
        if let Some(inner) = self.inner.upgrade() {
            let inner = inner.borrow();
            let Some(node) = inner.nodes.get(&self.id) else {
                return;
            };
            assert!(matches!(node.kind, 3 | CONTENT_BUTTON), "expected a button");
        }
        self.describe(52, String::new(), move || (read(), false, false));
    }

    /// Binds the accessibility value and hint for a button, standalone text, labeled icon or image.
    /// An empty string clears the corresponding property.
    pub fn accessible_details(&self, read: impl Fn() -> (String, String) + 'static) {
        if let Some(inner) = self.inner.upgrade() {
            let inner = inner.borrow();
            let Some(node) = inner.nodes.get(&self.id) else {
                return;
            };
            assert!(
                matches!(node.kind, 3 | CONTENT_BUTTON)
                    || (node.kind == 2 && !node.decorative)
                    || (node.kind == ICON && !node.decorative && !node.label.is_empty())
                    || node.image.is_some(),
                "expected a button, standalone text, labeled icon or image"
            );
        }
        self.describe_pair(53, move || {
            let (value, hint) = read();
            (value, hint, false, false)
        });
    }

    /// Sets the shortcut description exposed to Windows UI Automation.
    /// An empty string clears it. This does not register a keyboard shortcut.
    pub fn windows_accelerator_key(&self, read: impl Fn() -> String + 'static) {
        self.describe(51, String::new(), move || (read(), false, false));
    }

    fn describe(&self, op: u32, label: String, read: impl Fn() -> (String, bool, bool) + 'static) {
        self.describe_pair(op, move || {
            let (text, checked, indexed) = read();
            (text, label.clone(), checked, indexed)
        });
    }

    fn describe_pair(&self, op: u32, read: impl Fn() -> (String, String, bool, bool) + 'static) {
        let weak = self.inner.clone();
        let id = self.id;
        let mut last = None;
        self.retain(effect(move || {
            let next = read();
            if last.as_ref() == Some(&next) {
                return;
            }
            assert!(
                !next.0.contains('\0') && !next.1.contains('\0'),
                "native help text cannot contain NUL"
            );
            let Some(inner) = weak.upgrade() else { return };
            let mut inner = inner.borrow_mut();
            let Some(node) = inner.nodes.get(&id) else {
                return;
            };
            let kind = node.kind;
            if op == 69 {
                let layout = node.layout;
                inner.tree.mark_dirty(layout).unwrap();
            }
            inner.pending.push(OwnedCommand {
                op,
                id,
                kind,
                text: next.0.as_bytes().to_vec(),
                label: next.1.clone(),
                checked: next.2,
                index: u32::from(next.3),
                ..Default::default()
            });
            last = Some(next);
        }));
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn input_placeholder_and_name_update_independently_on_the_same_editor() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        let value = signal(String::from("draft"));
        let field = ui.input("Filter", value.clone());
        field.on_submit(|| panic!("unexpected submit"));
        field.on_committed_edit(|_| panic!("unexpected edit"));
        ui.inner.borrow_mut().pending.clear();
        let labels = signal(("Search…", "Search"));
        let hint = labels.clone();
        let name = labels.clone();
        field.input_placeholder(move || hint.get().0.into());
        field.input_accessible_label(move || name.get().1.into());
        labels.set(("Find…", "Search"));
        labels.set(("Find…", "Find"));
        labels.set(("", ""));
        assert_eq!(value.get(), "draft");
        value.set("restored".into());
        let inner = ui.inner.borrow();
        assert_eq!(inner.nodes[&field.id].label, "Filter");
        assert_eq!(inner.nodes[&field.id].text, "restored");
        let updates = |op| {
            inner
                .pending
                .iter()
                .filter(|c| c.op == op)
                .map(|c| {
                    assert_eq!((c.id, c.kind), (field.id, 4));
                    std::str::from_utf8(&c.text).unwrap()
                })
                .collect::<Vec<_>>()
        };
        assert_eq!(updates(69), ["Search…", "Find…", ""]);
        assert_eq!(updates(47), ["Search", "Find", "Filter"]);
        assert_eq!(updates(2), ["restored"]);
        assert_eq!(inner.pending.len(), 7);
    }

    #[test]
    fn input_placeholder_binding_ends_on_removal() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        let mounted = signal(true);
        let show = mounted.clone();
        let hint = signal("Search…");
        let value = hint.clone();
        ui.show_when(
            move || show.get(),
            move |ui| {
                let read = value.clone();
                ui.input("Search", signal(String::new()))
                    .input_placeholder(move || read.get().into());
            },
        );
        mounted.set(false);
        ui.inner.borrow_mut().pending.clear();
        hint.set("Find…");
        assert!(ui.inner.borrow().pending.is_empty());
    }

    #[test]
    #[should_panic(expected = "expected ui.input")]
    fn input_placeholder_rejects_search_fields() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        ui.search_field("Search", signal(String::new()))
            .input_placeholder(|| "Find…".into());
    }

    #[test]
    fn input_names_update_and_restore_without_changing_placeholder_or_text() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        let name = signal("Search");
        let plain = ui.input("Search…", signal("Idle".into()));
        let search = ui.search_field("Search…", signal("Active".into()));
        ui.inner.borrow_mut().pending.clear();
        for field in [&plain, &search] {
            let read = name.clone();
            field.input_accessible_label(move || read.get().into());
        }
        name.set("Find");
        name.set("Search…");
        name.set("");
        name.set("Again");
        name.set("");
        let inner = ui.inner.borrow();
        for (id, kind, text) in [(plain.id, 4, "Idle"), (search.id, SEARCH_FIELD, "Active")] {
            assert_eq!(inner.nodes[&id].label, "Search…");
            assert_eq!(inner.nodes[&id].text, text);
            let names = inner
                .pending
                .iter()
                .filter(|c| c.id == id)
                .map(|c| {
                    assert_eq!((c.op, c.kind), (47, kind));
                    std::str::from_utf8(&c.text).unwrap()
                })
                .collect::<Vec<_>>();
            assert_eq!(names, ["Search", "Find", "Search…", "Again", "Search…"]);
        }
    }

    #[test]
    fn input_name_binding_ends_on_removal() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        let mounted = signal(true);
        let show = mounted.clone();
        let name = signal("Search");
        let value = name.clone();
        ui.show_when(
            move || show.get(),
            move |ui| {
                let read = value.clone();
                ui.search_field("Search…", signal(String::new()))
                    .input_accessible_label(move || read.get().into());
            },
        );
        mounted.set(false);
        ui.inner.borrow_mut().pending.clear();
        name.set("Find");
        assert!(ui.inner.borrow().pending.is_empty());
    }

    #[test]
    #[should_panic(expected = "cannot contain NUL")]
    fn input_name_rejects_nul() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        ui.input("Search…", signal(String::new()))
            .input_accessible_label(|| "Bad\0name".into());
    }

    #[test]
    #[should_panic(expected = "expected ui.input or ui.search_field")]
    fn input_name_rejects_other_controls() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        ui.button("Open", || {})
            .input_accessible_label(|| "Find".into());
    }

    #[test]
    fn windows_max_length_is_local_and_leaves_model_text_intact() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        let value = signal("😀".repeat(2048));
        let input = ui.input("First", value.clone());
        ui.input("Second", signal(String::new()));
        assert!(!ui.inner.borrow().pending.iter().any(|c| c.op == 67));
        input.windows_max_length(4096);
        assert_eq!(value.get().encode_utf16().count(), 4096);
        let overlong = "😀".repeat(2049);
        value.set(overlong.clone());
        assert_eq!(ui.inner.borrow().nodes[&input.id].text, overlong);
        input.windows_max_length(0);
        assert_eq!(value.get(), overlong);
        let inner = ui.inner.borrow();
        let limits = inner
            .pending
            .iter()
            .filter(|c| c.op == 67)
            .map(|c| (c.id, c.kind, c.index, c.text.len()))
            .collect::<Vec<_>>();
        assert_eq!(limits, [(input.id, 4, 4096, 0), (input.id, 4, 0, 0)]);
    }

    #[test]
    #[should_panic(expected = "windows_max_length requires ui.input")]
    fn windows_max_length_rejects_search() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        ui.search_field("Search", signal(String::new()))
            .windows_max_length(4096);
    }

    #[test]
    #[should_panic(expected = "length exceeds WinUI MaxLength")]
    fn windows_max_length_rejects_overflow() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        ui.input("First", signal(String::new()))
            .windows_max_length(i32::MAX as u32 + 1);
    }

    #[test]
    fn macos_swiftui_text_retains_heading_and_reactive_label() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        let plain = ui.text(|| "Body".into());
        let value = signal("1");
        let read = value.clone();
        let label = ui.text(move || read.get().into());
        label.style(|| style! {inset_free_text:true,tabular_digits:true});
        label.accessibility_heading(2);
        label.macos_swiftui_text();
        label.center_text();
        label.macos_swiftui_text();
        let name = signal("One");
        let read = name.clone();
        label.text_accessible_label(move || read.get().into());
        value.set("2");
        name.set("Two");
        let inner = ui.inner.borrow();
        assert!(!inner.pending.iter().any(|c| c.id == plain.id && c.op == 60));
        let commands: Vec<_> = inner.pending.iter().filter(|c| c.id == label.id).collect();
        assert_eq!((commands[0].op, commands[0].index), (0, 2));
        assert_eq!((commands[1].op, commands[1].kind), (60, 2));
        assert_eq!(commands.iter().filter(|c| c.op == 61).count(), 1);
        let updates = |op| {
            commands
                .iter()
                .filter(|c| c.op == op)
                .map(|c| c.text.as_slice())
                .collect::<Vec<_>>()
        };
        assert_eq!(updates(0).len(), 1);
        assert_eq!(updates(60).len(), 1);
        assert_eq!(updates(2), [b"1", b"2"]);
        assert_eq!(updates(47), [b"One", b"Two"]);
    }

    #[test]
    #[should_panic(expected = "standalone nonselectable ui.text")]
    fn macos_swiftui_text_rejects_decorations() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        ui.decorative_text(|| "★".into()).macos_swiftui_text();
    }

    #[test]
    #[should_panic(expected = "standalone nonselectable ui.text")]
    fn macos_swiftui_text_rejects_selection() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        ui.selectable_text(|| "Body".into()).macos_swiftui_text();
    }

    #[test]
    #[should_panic(expected = "must be set at creation")]
    fn macos_swiftui_text_rejects_late_opt_in() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        let label = ui.text(|| "Body".into());
        ui.inner.borrow_mut().pending.clear();
        label.macos_swiftui_text();
    }

    #[test]
    #[should_panic(expected = "expected standalone ui.text")]
    fn center_text_rejects_decorative_labels() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        ui.decorative_text(|| "★".into()).center_text();
    }

    #[test]
    fn selectable_text_keeps_multiline_updates_style_and_name_on_one_label() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        let plain = ui.text(|| "Body".into());
        let decorative = ui.decorative_text(|| "★".into());
        let value = signal("First\n第二");
        let read = value.clone();
        let label = ui.selectable_text(move || read.get().into());
        label.accessibility_heading(2);
        plain.center_text();
        label.center_text();
        let title = signal("Summary");
        let read = title.clone();
        label.text_accessible_label(move || read.get().into());
        let size = signal(12.);
        let read = size.clone();
        label.style(move || style! {font_size: read.get()});
        value.set("Next\n🪴");
        title.set("Details");
        size.set(16.);
        let inner = ui.inner.borrow();
        let centered = inner
            .pending
            .iter()
            .filter(|c| c.op == 61)
            .map(|c| (c.id, c.kind))
            .collect::<Vec<_>>();
        assert_eq!(centered, [(plain.id, 2), (label.id, 2)]);
        for id in [plain.id, decorative.id, label.id] {
            let mut creates = inner.pending.iter().filter(|c| c.id == id && c.op == 0);
            let cmd = creates.next().unwrap().view();
            assert_eq!((cmd.kind, cmd.checked), (2, u8::from(id == label.id)));
            assert_eq!(cmd.index, if id == label.id { 2 } else { 0 });
            assert!(creates.next().is_none());
        }
        let updates = |op| {
            inner
                .pending
                .iter()
                .filter(move |c| c.id == label.id && c.op == op)
                .map(|c| c.text.as_slice())
                .collect::<Vec<_>>()
        };
        assert_eq!(
            updates(2),
            ["First\n第二".as_bytes(), "Next\n🪴".as_bytes()]
        );
        assert_eq!(updates(47), [b"Summary", b"Details"]);
        assert_eq!(updates(5).len(), 2);
        assert!(inner.nodes[&label.id].binding.is_none());
    }

    #[test]
    #[should_panic(expected = "button content cannot contain selectable text")]
    fn content_button_owns_its_text() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        ui.button_content(
            "Copy",
            || {},
            |ui| {
                ui.column(Style::default(), |ui| {
                    ui.selectable_text(|| "Nested".into());
                });
            },
        );
    }

    #[test]
    fn polite_live_text_configures_each_mount_once_without_focus_or_notifications() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        ui.text(|| "Ordinary".into());
        let status = signal("Ready");
        let value = status.clone();
        let mounted = signal(true);
        let show = mounted.clone();
        let handle = Rc::new(RefCell::new(None));
        let slot = handle.clone();
        ui.show_when(
            move || show.get(),
            move |ui| {
                let read = value.clone();
                let label = ui.text(move || read.get().into());
                label.windows_live_polite();
                slot.replace(Some(label));
            },
        );
        let first = handle.take().unwrap();
        status.set("Checking");
        assert_eq!(ui.inner.borrow().nodes[&first.id].text, "Checking");
        mounted.set(false);
        first.windows_live_polite();
        mounted.set(true);
        let second = handle.take().unwrap();
        assert_ne!(first.id, second.id);
        status.set("Done");
        let inner = ui.inner.borrow();
        assert_eq!(inner.nodes[&second.id].text, "Done");
        let settings = inner
            .pending
            .iter()
            .filter(|c| c.op == 66)
            .map(|c| (c.id, c.kind, c.index))
            .collect::<Vec<_>>();
        assert_eq!(settings, [(first.id, 2, 0), (second.id, 2, 0)]);
        assert!(!inner.pending.iter().any(|c| matches!(c.op, 13 | 59)));
    }

    #[test]
    #[should_panic(expected = "expected standalone ui.text")]
    fn polite_live_text_rejects_decorative_labels() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        ui.decorative_text(|| "★".into()).windows_live_polite();
    }

    #[test]
    fn announcements_repeat_without_mutating_the_source_and_stop_after_removal_or_close() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        let button = ui.button("Copy", || {});
        let content = ui.button_content("Share", || {}, |_| {});
        let mounted = signal(true);
        let show = mounted.clone();
        let handle = Rc::new(RefCell::new(None));
        let slot = handle.clone();
        ui.show_when(
            move || show.get(),
            move |ui| {
                slot.replace(Some(ui.selectable_text(|| "Source".into())));
            },
        );
        let text = handle.take().unwrap();
        for target in [&button, &content, &text] {
            target.windows_announce_polite("");
            target.windows_announce_polite("Copié");
            target.windows_announce_polite("Copié");
            let inner = ui.inner.borrow();
            let node = &inner.nodes[&target.id];
            let messages = inner
                .pending
                .iter()
                .filter(|c| c.id == target.id && c.op == 59)
                .map(|c| (c.kind, c.text.as_slice()))
                .collect::<Vec<_>>();
            assert_eq!(messages, [(node.kind, "Copié".as_bytes()); 2]);
        }
        assert_eq!(ui.inner.borrow().nodes[&text.id].text, "Source");
        mounted.set(false);
        let before = ui.inner.borrow().pending.len();
        text.windows_announce_polite("Removed");
        assert_eq!(ui.inner.borrow().pending.len(), before);
        assert_eq!(unsafe { eidos_ui_lifecycle(&mut ui, 5) }, 1);
        let before = ui.inner.borrow().pending.len();
        button.windows_announce_polite("Late");
        text.windows_announce_polite("Late");
        assert_eq!(ui.inner.borrow().pending.len(), before);
    }

    #[test]
    fn announcements_validate_message_bytes_and_ownership() {
        for message in ["NUL\0", &"é".repeat(2049)] {
            assert!(std::panic::catch_unwind(|| {
                let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
                ui.text(|| "Body".into()).windows_announce_polite(message);
            })
            .is_err());
        }
        assert!(std::panic::catch_unwind(|| {
            let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
            ui.decorative_text(|| "★".into())
                .windows_announce_polite("Invalid");
        })
        .is_err());
    }

    #[test]
    fn placeholder_tint_preserves_alpha_and_resets_independently_of_text() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        let query = signal(String::from("draft"));
        let input = ui.input("Search", query.clone());
        let tint = signal(None::<Color>);
        let read = tint.clone();
        input.style(move || Style {
            secondary_placeholder: true,
            placeholder_color: read.get(),
            ..Default::default()
        });
        let mut drain = || {
            assert_eq!(
                unsafe { eidos_ui_updates(&mut ui, &mut Commands::default()) },
                1
            );
            ui.inner
                .borrow()
                .outgoing
                .iter()
                .filter(|c| c.op == 49)
                .map(|c| {
                    assert_eq!((c.id, c.kind), (input.id, 4));
                    assert!(c.text.is_empty());
                    (c.checked, c.index)
                })
                .collect::<Vec<_>>()
        };
        assert!(drain().is_empty());
        for rgba in [0x90abcdef, 0x122334b8, 0] {
            tint.set(Some(Color(rgba)));
            assert_eq!(drain(), [(true, rgba)]);
            tint.set(Some(Color(rgba)));
            assert!(drain().is_empty());
        }
        tint.set(None);
        assert_eq!(drain(), [(false, 0)]);
        assert_eq!(query.get(), "draft");
        assert_eq!(ui.inner.borrow().nodes[&input.id].appearance.mask, 1 << 25);
    }

    #[test]
    fn placeholder_tint_is_scoped_to_ordinary_inputs() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        let ordinary = ui.input("Search", signal(String::new()));
        for element in [
            &ordinary,
            &ui.secure_input("Private", signal(String::new())),
            &ui.text(|| "Label".into()),
        ] {
            element.style(|| style! {placeholder_color:0xfedcba98u32});
        }
        let inner = ui.inner.borrow();
        let ids: Vec<_> = inner
            .pending
            .iter()
            .filter(|c| c.op == 49)
            .map(|c| c.id)
            .collect();
        assert_eq!(ids, [ordinary.id]);
    }

    #[test]
    fn presentation_preserves_values_and_automation_identity() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        let query = signal(String::from("東京"));
        let input = ui.input("Search", query.clone());
        let count = ui.text(|| "1 / 9".into());
        assert!(ui
            .inner
            .borrow()
            .pending
            .iter()
            .all(|c| !matches!(c.op, 46 | 47)));
        input.plain_input(8, 4);
        count.automation_id("count");
        count.style(|| style! {font_size:12,font_weight:500,tabular_digits:true});
        let label = signal(String::from("First of nine"));
        let read = label.clone();
        count.text_accessible_label(move || read.get());
        label.set("1 sur 9".into());
        label.set(String::new());
        let inner = ui.inner.borrow();
        let plain = inner.pending.iter().find(|c| c.op == 46).unwrap();
        assert_eq!((plain.id, plain.index), (input.id, 0x40008));
        assert_eq!(query.get(), "東京");
        assert_eq!(inner.nodes[&count.id].text, "1 / 9");
        assert_ne!(inner.nodes[&count.id].appearance.mask & (1 << 21), 0);
        let names: Vec<_> = inner
            .pending
            .iter()
            .filter(|c| c.id == count.id && matches!(c.op, 45 | 47))
            .map(|c| (c.op, c.text.as_slice()))
            .collect();
        assert_eq!(
            names,
            [
                (45, b"count".as_slice()),
                (47, b"First of nine"),
                (47, b"1 sur 9"),
                (47, b"")
            ]
        );
    }

    #[test]
    #[should_panic(expected = "plain_input requires ui.input")]
    fn plain_input_never_converts_a_secure_editor() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        ui.secure_input("Password", signal(String::new()))
            .plain_input(0, 0);
    }

    #[test]
    fn plain_input_content_bounds_is_opt_in_and_preserves_insets() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        let input = ui.input("Search", signal(String::new()));
        input.plain_input(8, 4);
        input.plain_input_content_bounds(8, 4);
        input.plain_input(8, 4);
        let inner = ui.inner.borrow();
        let commands: Vec<_> = inner
            .pending
            .iter()
            .filter(|c| c.op == 46 && c.id == input.id)
            .map(|c| (c.checked, c.index))
            .collect();
        assert_eq!(
            commands,
            [(false, 0x40008), (true, 0x40008), (false, 0x40008)]
        );
    }

    #[test]
    #[should_panic(expected = "plain_input requires ui.input")]
    fn plain_input_content_bounds_rejects_secure_editors() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        ui.secure_input("Password", signal(String::new()))
            .plain_input_content_bounds(0, 0);
    }

    #[test]
    fn field_keeps_editor_and_replaces_help_while_invalid() {
        let mut ui = Ui::new("Profile", "org.test.form", 360., 400.);
        let message = signal(None::<String>);
        let error = message.clone();
        let marked = signal(true);
        let required = marked.clone();
        let value = signal("Ada".to_owned());
        let editor = ui.field(
            Field::new("Name")
                .description("Full name")
                .required_when(move || required.get())
                .error(move || error.get()),
            |ui, label| ui.input(label, value.clone()),
        );
        let check = |required: bool, invalid: bool, text: &str| {
            let inner = ui.inner.borrow();
            let cmd = inner.pending.iter().rev().find(|c| c.op == 34).unwrap();
            assert_eq!(
                (cmd.id, cmd.index, cmd.checked),
                (editor.id, required as u32, invalid)
            );
            assert_eq!(cmd.label, "Name");
            assert_eq!(cmd.text, text.as_bytes());
            assert!(inner.nodes.values().any(|n| n.kind == 2 && n.text == text));
            assert_eq!(inner.nodes[&editor.id].text, "Ada");
        };
        check(true, false, "Full name");
        message.set(Some("Name already in use".into()));
        check(true, true, "Name already in use");
        marked.set(false);
        message.set(None);
        check(false, false, "Full name");
        assert!(!ui.inspect().iter().any(|n| n.text == "Name *"));
    }

    #[test]
    fn button_accessible_hints_update_and_clear_independently_of_names() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        let plain = ui.button("Open", || {});
        let content = ui.button_content("Details", || {}, |_| {});
        let name = signal("Details");
        let read = name.clone();
        content.button_accessible_label(move || read.get().into());
        let hint = signal("Review first");
        for button in [&plain, &content] {
            let read = hint.clone();
            button.button_accessible_hint(move || read.get().into());
            button.tooltip(|| "Show details".into());
        }
        name.set("More details");
        hint.set("Review changes");
        hint.set("Review changes");
        hint.set("");
        let inner = ui.inner.borrow();
        assert_eq!(inner.nodes[&plain.id].text, "Open");
        for (id, kind, label) in [
            (plain.id, 3, ""),
            (content.id, CONTENT_BUTTON, "More details"),
        ] {
            assert_eq!(inner.nodes[&id].label, label);
            let commands = inner.pending.iter().filter(|c| c.id == id);
            assert_eq!(commands.clone().filter(|c| c.op == 33).count(), 1);
            let hints = commands
                .filter(|c| c.op == 52)
                .map(|c| {
                    assert_eq!(c.kind, kind);
                    c.text.as_slice()
                })
                .collect::<Vec<_>>();
            assert_eq!(
                hints,
                ["Review first".as_bytes(), "Review changes".as_bytes(), b""]
            );
        }
    }

    #[test]
    fn accessible_details_retain_names_and_send_each_distinct_pair() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        let plain = ui.button("Open", || {});
        let content = ui.button_content("Details", || {}, |_| {});
        let icon = ui.labeled_template_icon("status", Icon::Check, "Status");
        let image = ui.image(
            || Image {
                source: ImageSource::from_static(&[0xff, 0xd8, 0xff]).unwrap(),
                fit: ImageFit::Contain,
                description: Some("Image".into()),
            },
            |_| {},
        );
        let details = signal(("Ready", "Open details"));
        let text = ui.text(|| "OK".into());
        text.text_accessible_label(|| "Connection".into());
        let elements = [&plain, &content, &icon, &image, &text];
        for element in elements {
            let read = details.clone();
            element.accessible_details(move || {
                let (value, hint) = read.get();
                (value.into(), hint.into())
            });
        }
        details.set(("Résumé", "Open details"));
        details.set(("Résumé", "Review"));
        details.set(("Résumé", "Review"));
        details.set(("Résumé", ""));
        details.set(("", ""));
        let inner = ui.inner.borrow();
        assert_eq!(inner.nodes[&icon.id].label, "Status");
        assert!(inner.pending.iter().any(|command| command.id == text.id
            && command.op == 47
            && command.text == b"Connection"));
        assert_eq!(inner.nodes[&content.id].label, "Details");
        assert_eq!(inner.nodes[&plain.id].text, "Open");
        for element in elements {
            let updates = inner
                .pending
                .iter()
                .filter(|cmd| cmd.op == 53 && cmd.id == element.id)
                .map(|cmd| {
                    let view = cmd.view();
                    assert_eq!(view.kind, inner.nodes[&element.id].kind);
                    // The pending commands own both buffers for this entire iteration.
                    unsafe {
                        (
                            std::slice::from_raw_parts(view.text.data, view.text.len),
                            std::slice::from_raw_parts(view.label.data, view.label.len),
                        )
                    }
                })
                .collect::<Vec<_>>();
            assert_eq!(
                updates,
                [
                    ("Ready", "Open details"),
                    ("Résumé", "Open details"),
                    ("Résumé", "Review"),
                    ("Résumé", ""),
                    ("", "")
                ]
                .map(|(v, h)| (v.as_bytes(), h.as_bytes()))
            );
        }
    }

    #[test]
    #[should_panic(expected = "native help text cannot contain NUL")]
    fn accessible_details_reject_invalid_hint() {
        let mut ui = Ui::new("Example", "org.test.example", 320., 80.);
        ui.button("Open", || {})
            .accessible_details(|| ("Ready".into(), "Bad\0hint".into()));
    }

    #[test]
    fn windows_accelerator_keys_follow_remaps_and_clear_independently_of_tooltips() {
        let mut ui = Ui::new("Search", "org.test.search", 360., 400.);
        let input = ui.input("Query", signal(String::from("draft")));
        let button = ui.button_content("Search", || {}, |_| {});
        let key = signal(String::from("Ctrl+F"));
        for element in [&input, &button] {
            let read = key.clone();
            element.windows_accelerator_key(move || read.get());
            element.tooltip(|| "Search".into());
        }
        key.set(String::from("Ctrl+⇧+F"));
        key.set(String::from("Ctrl+⇧+F"));
        key.set(String::new());
        let inner = ui.inner.borrow();
        for (id, kind) in [(input.id, 4), (button.id, CONTENT_BUTTON)] {
            let updates = inner
                .pending
                .iter()
                .filter(|c| c.id == id && c.op == 51)
                .map(|c| {
                    assert_eq!(c.kind, kind);
                    c.text.as_slice()
                })
                .collect::<Vec<_>>();
            assert_eq!(updates, ["Ctrl+F".as_bytes(), "Ctrl+⇧+F".as_bytes(), b""]);
            assert_eq!(
                inner
                    .pending
                    .iter()
                    .filter(|c| c.id == id && c.op == 33)
                    .count(),
                1
            );
        }
        assert_eq!(inner.nodes[&input.id].text, "draft");
        assert_eq!(inner.nodes[&button.id].label, "Search");
    }

    #[test]
    fn query_clearing_badge_and_tooltip_follow_the_same_signal() {
        let mut ui = Ui::new("Search", "org.test.search", 360., 400.);
        let query = signal(String::from("cat"));
        let search = ui.search_field("Search", query.clone());
        let count = query.clone();
        let badge = ui.labeled_badge("Characters", move || count.with(String::len).to_string());
        let clear = query.clone();
        let action = ui.icon_button("Clear query", Icon::Close, move || clear.set(String::new()));
        let read = query.clone();
        action.tooltip(move || read.get());
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, search.id, 1, Bytes::of("hello"), 0) },
            1
        );
        assert_eq!(ui.inner.borrow().nodes[&badge.id].text, "5");
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, action.id, 0, Bytes::default(), 0) },
            1
        );
        let inner = ui.inner.borrow();
        assert_eq!(inner.nodes[&badge.id].text, "0");
        assert!(inner.nodes[&search.id].text.is_empty());
        let tips: Vec<_> = inner
            .pending
            .iter()
            .filter(|c| c.op == 33)
            .map(|c| c.text.as_slice())
            .collect();
        assert_eq!(tips, [b"cat".as_slice(), b"hello", b""]);
    }
}
