use super::*;

/// A search popup snapshot. Keys stay in Rust and must be unique.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct WindowsSuggestions {
    pub items: Vec<Choice>,
    /// Optional disabled, named row shown only when there are no matches.
    pub empty_label: Option<String>,
    /// Request visibility. Mirror OpenChanged back to this field on dismissal.
    pub open: bool,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum WindowsSuggestionEvent {
    /// The highlighted key. This is a preview, not activation.
    Chosen(String),
    /// The key accepted by the native editor.
    Submitted(String),
    OpenChanged(bool),
}

/// A keyed snapshot for [Element::search_suggestions].
pub type SearchSuggestions = WindowsSuggestions;

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum SearchSuggestionEvent {
    /// Preview the highlighted key without activating it.
    Chosen(String),
    /// Activate the accepted key.
    Submitted(String),
    OpenChanged(bool),
    /// On macOS, Escape outside composition, even when the popup is closed.
    Escape,
}

impl WindowsSuggestions {
    pub fn validate(&self) -> Result<(), String> {
        if self.items.len() > 4096 {
            return Err("suggestions exceed 4096 rows".into());
        }
        let mut size = 16;
        if let Some(label) = &self.empty_label {
            if label.is_empty() || label.len() > 4096 || label.contains('\0') {
                return Err("invalid suggestions empty label".into());
            }
            size += label.len();
        }
        let mut keys = BTreeSet::new();
        for item in &self.items {
            if item.key.is_empty()
                || item.key.len() > 256
                || item.key.contains('\0')
                || !keys.insert(item.key.as_str())
            {
                return Err(
                    "suggestion keys must be unique, nonempty and bounded without NUL".into(),
                );
            }
            if item.label.is_empty() || item.label.len() > 4096 || item.label.contains('\0') {
                return Err("invalid suggestion label".into());
            }
            size += 4 + item.label.len();
        }
        if size > 1_048_576 {
            return Err("suggestions exceed 1 MiB".into());
        }
        Ok(())
    }

    fn encode(&self, revision: u64) -> Vec<u8> {
        let mut bytes = revision.to_le_bytes().to_vec();
        bytes.extend_from_slice(&(self.items.len() as u32).to_le_bytes());
        let mut append = |label: &str| {
            bytes.extend_from_slice(&(label.len() as u32).to_le_bytes());
            bytes.extend_from_slice(label.as_bytes());
        };
        append(self.empty_label.as_deref().unwrap_or_default());
        for item in &self.items {
            append(&item.label);
        }
        bytes
    }
}

pub(super) struct Binding {
    read: Box<dyn Fn() -> WindowsSuggestions>,
    current: RefCell<(u64, WindowsSuggestions)>,
    escape: bool,
    handle: RefCell<Box<dyn FnMut(SearchSuggestionEvent)>>,
}

impl Element {
    /// Use a fixed-size WinUI font glyph for a search field’s query icon.
    /// The application supplies the font. The size is in DIPs.
    #[track_caller]
    pub fn windows_query_icon(&self, font_family: impl Into<String>, glyph: char, size: f32) {
        if cfg!(not(any(target_os = "windows", test))) {
            return;
        }
        let family = font_family.into();
        assert!(
            family.len() <= 4096 && tokens::valid_family(&family),
            "invalid query icon font family"
        );
        assert!(
            !glyph.is_control() && !glyph.is_whitespace(),
            "invalid query icon glyph"
        );
        assert!(size.is_finite() && size > 0., "invalid query icon size");
        self.search_presentation(OwnedCommand {
            op: 57,
            text: family.into_bytes(),
            label: glyph.to_string(),
            index: size.to_bits(),
            ..Default::default()
        });
    }

    /// Set the maximum height of the WinUI search popup in DIPs.
    #[track_caller]
    pub fn windows_max_suggestion_list_height(&self, height: f32) {
        if cfg!(not(any(target_os = "windows", test))) {
            return;
        }
        assert!(
            height.is_finite() && height > 0.,
            "invalid suggestion list height"
        );
        self.search_presentation(OwnedCommand {
            op: 58,
            index: height.to_bits(),
            ..Default::default()
        });
    }

    #[track_caller]
    fn search_presentation(&self, mut command: OwnedCommand) {
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        let mut inner = inner.borrow_mut();
        let Some(node) = inner.nodes.get(&self.id) else {
            return;
        };
        assert_eq!(
            node.kind, SEARCH_FIELD,
            "search presentation requires ui.search_field"
        );
        command.id = self.id;
        command.kind = node.kind;
        if command.op == 57 {
            let layout = node.layout;
            inner.tree.mark_dirty(layout).unwrap();
        }
        inner.pending.push(command);
    }

    /// Bind once to a [Ui::search_field]. Other platforms ignore this binding.
    /// The query stays under application control. For a submit without a chosen
    /// suggestion, register [Element::on_submit] on the same field.
    #[track_caller]
    pub fn windows_suggestions(
        &self,
        read: impl Fn() -> WindowsSuggestions + 'static,
        mut handle: impl FnMut(WindowsSuggestionEvent) + 'static,
    ) {
        if cfg!(not(any(target_os = "windows", test))) {
            return;
        }
        self.bind_suggestions(read, false, move |event| {
            handle(match event {
                SearchSuggestionEvent::Chosen(key) => WindowsSuggestionEvent::Chosen(key),
                SearchSuggestionEvent::Submitted(key) => WindowsSuggestionEvent::Submitted(key),
                SearchSuggestionEvent::OpenChanged(open) => {
                    WindowsSuggestionEvent::OpenChanged(open)
                }
                SearchSuggestionEvent::Escape => return,
            });
        });
    }

    /// Bind once to a [Ui::search_field] on macOS or Windows. Other platforms
    /// ignore this binding. The query stays under application control.
    /// Register [Element::on_submit] for Return without a highlighted item.
    #[track_caller]
    pub fn search_suggestions(
        &self,
        read: impl Fn() -> SearchSuggestions + 'static,
        handle: impl FnMut(SearchSuggestionEvent) + 'static,
    ) {
        if cfg!(any(target_os = "macos", target_os = "windows", test)) {
            self.bind_suggestions(read, cfg!(any(target_os = "macos", test)), handle);
        }
    }

    #[track_caller]
    fn bind_suggestions(
        &self,
        read: impl Fn() -> SearchSuggestions + 'static,
        escape: bool,
        handle: impl FnMut(SearchSuggestionEvent) + 'static,
    ) {
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        let id = self.id;
        let binding = Rc::new(Binding {
            escape,
            read: Box::new(read),
            current: RefCell::new((0, WindowsSuggestions::default())),
            handle: RefCell::new(Box::new(handle)),
        });
        {
            let mut inner = inner.borrow_mut();
            let Some(node) = inner.nodes.get_mut(&id) else {
                return;
            };
            assert_eq!(
                node.kind, SEARCH_FIELD,
                "suggestion binding requires ui.search_field"
            );
            let Some(ControlBinding::Input { suggestions, .. }) = &mut node.binding else {
                unreachable!()
            };
            assert!(
                suggestions.is_none(),
                "search field already has suggestions"
            );
            *suggestions = Some(binding.clone());
        }
        let weak = self.inner.clone();
        self.retain(effect(move || {
            let next = (binding.read)();
            let mut current = binding.current.borrow_mut();
            let (revision, old) = &mut *current;
            if *revision != 0 && *old == next {
                return;
            }
            next.validate().expect("invalid search suggestions");
            if *revision == 0 || old.items != next.items || old.empty_label != next.empty_label {
                *revision = revision
                    .checked_add(1)
                    .expect("suggestion revision exhausted");
            }
            let Some(inner) = weak.upgrade() else { return };
            let mut inner = inner.borrow_mut();
            if !inner.nodes.contains_key(&id) {
                return;
            }
            inner.pending.push(OwnedCommand {
                op: 56,
                id,
                kind: SEARCH_FIELD,
                text: next.encode(*revision),
                checked: next.open,
                ..Default::default()
            });
            *old = next;
        }));
    }
}

pub(super) unsafe fn event(
    ui: &Ui,
    id: u32,
    kind: u32,
    text: Bytes,
    checked: u8,
) -> Result<(), String> {
    let inner = ui.inner.borrow();
    if !interactions::enabled(&inner, id) || (kind != 10 && inner.focus.composing.contains(&id)) {
        return Ok(());
    }
    let Some(ControlBinding::Input {
        suggestions: Some(binding),
        ..
    }) = &inner.nodes[&id].binding
    else {
        return Err("suggestion event requires a bound search field".into());
    };
    if checked != 0 || text.len != 12 || text.data.is_null() {
        return Err("invalid suggestion event".into());
    }
    // eidos_ui_event guarantees a readable buffer for this call.
    let bytes = unsafe { std::slice::from_raw_parts(text.data, text.len) };
    let revision = u64::from_le_bytes(bytes[..8].try_into().unwrap());
    let index = u32::from_le_bytes(bytes[8..].try_into().unwrap());
    let binding = binding.clone();
    drop(inner);
    // The signal can already contain a replacement list while the effect
    // publishing its revision is waiting for an outer batch to finish.
    if revision != binding.current.borrow().0 {
        return Ok(());
    }
    let live = untrack(|| (binding.read)());
    let event = {
        let current = binding.current.borrow();
        if revision != current.0 || live != current.1 {
            return Ok(());
        }
        match kind {
            8 | 9 if !current.1.open => return Ok(()),
            8 | 9 => {
                let item = current
                    .1
                    .items
                    .get(index as usize)
                    .ok_or("invalid suggestion index")?;
                if kind == 8 {
                    SearchSuggestionEvent::Chosen(item.key.clone())
                } else {
                    SearchSuggestionEvent::Submitted(item.key.clone())
                }
            }
            10 if index <= 1 => SearchSuggestionEvent::OpenChanged(index != 0),
            11 if index == 0 && binding.escape => SearchSuggestionEvent::Escape,
            _ => return Err("invalid suggestion event".into()),
        }
    };
    (binding.handle.borrow_mut())(event);
    Ok(())
}
