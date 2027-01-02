//! Build a native view in Rust.
//!
//! Start with [`Ui::new`]. Use [`ui!`] to nest controls or call builder methods
//! directly. Both approaches create the same native view tree.
//!
//! ```
//! use eidos::{signal, ui, Ui};
//!
//! fn app() -> Ui {
//!     let mut ui = Ui::new("Greeting", "com.example.greeting", 360., 180.);
//!     let name = signal(String::from("Ada"));
//!     ui! { ui,
//!         column(padding: 16, gap: 8) {
//!             input("Name", name.clone());
//!             text(move || format!("Hello, {}", name.get()));
//!         }
//!     }
//!     ui
//! }
//!
//! eidos::app!(app);
//! assert!(app().inspect().iter().any(|n| n.text == "Hello, Ada"));
//! ```
//!
//! # Choose a builder
//!
//! - Use [`signal`] for an editable value, [`memo`] for a calculation and
//!   [`batch`] to update several values together.
//! - Bind [`Element::style`] to a closure that returns a complete [`Style`].
//! - Use [`Ui::show_when`] to mount a section, [`Ui::for_each_keyed`] to keep
//!   rows across a sort or [`Ui::virtual_list`] to limit how many rows exist.
//! - Send results from workers through [`Ui::channel`]. For a view embedded
//!   in a native app, use [`Ui::on_snapshot`] and [`Ui::host_intents`].
//!
//! The generated host calls the `eidos_ui_*` functions on the UI thread.
//! Application code normally uses the Rust builders and [`app!`] instead.
mod forms;
pub use forms::*;
mod actions;
mod desktop_controls;
mod feedback;
pub use feedback::*;
mod marks;
use marks::*;
mod advanced;
pub use advanced::*;
mod overlay;
pub use overlay::*;
mod menus;
pub use menus::*;
mod windows;
pub use windows::*;
mod shortcuts;
pub use shortcuts::*;
mod composition;
mod focus;
pub use focus::*;
mod environment;
pub use environment::*;
mod image;
pub use image::*;
mod editor;
pub use editor::*;
mod color_picker;
pub use color_picker::*;
mod pickers;
pub use pickers::*;
mod split;
pub use split::*;
mod anchor;
pub use anchor::*;
mod fields;
pub use fields::*;
#[cfg(feature = "integer-format")]
mod integer_format;
#[cfg(feature = "integer-format")]
pub use integer_format::IntegerFormatter;
mod number;
pub use number::*;
mod button;
pub use button::*;
mod controls;
#[cfg(test)]
mod suggestion_tests;
mod suggestions;
pub use suggestions::{
    SearchSuggestionEvent, SearchSuggestions, WindowsSuggestionEvent, WindowsSuggestions,
};
mod navigation;
pub use navigation::*;
mod otp;
pub use controls::*;
mod dispatch;
mod embedding;
pub use embedding::*;
mod system;
pub use system::*;
mod layout;
pub use layout::*;
mod tokens;
pub use tokens::*;
mod drawing;
mod interactions;
pub use interactions::*;
mod extension;
pub use dispatch::*;
pub use extension::*;
mod virtual_list;
pub use drawing::*;
pub use eidos_state::{
    batch, effect, memo, on_cleanup, signal, untrack, Effect, Memo, Scope, Signal,
};
use std::{
    cell::{Cell, RefCell},
    collections::{BTreeMap, BTreeSet},
    ffi::c_void,
    panic::{catch_unwind, AssertUnwindSafe, Location},
    rc::{Rc, Weak},
    thread::{self, ThreadId},
};
use taffy::prelude::{
    AvailableSpace, Dimension, Display, FlexDirection, LengthPercentage, NodeId, Rect, Size,
    TaffyTree,
};
use taffy::Overflow;
pub use virtual_list::*;

/// Packed RGBA color, with alpha in the least significant byte.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Color(pub u32);
impl From<u32> for Color {
    fn from(value: u32) -> Self {
        Self(value)
    }
}
impl Color {
    pub const fn rgb(value: u32) -> Self {
        Self((value << 8) | 255)
    }
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(u32)]
pub enum MacosBezelStyle {
    Rounded = 1,
    Square = 2,
    Circular = 7,
    Inline = 15,
}
#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Appearance {
    pub mask: u32,
    pub background_rgba: u32,
    pub foreground_rgba: u32,
    pub border_rgba: u32,
    pub font_size: f32,
    pub border_width: f32,
    pub corner_radius: f32,
    pub opacity: f32,
    pub enabled: u8,
    pub android_elevation: f32,
    pub macos_bezel_style: u32,
    pub hover_background_rgba: u32,
    pub font_family: Bytes,
    pub font_weight: u32,
    pub font_italic: u8,
}
#[repr(C)]
#[derive(Clone, Copy, Default, Debug, PartialEq)]
pub struct Bytes {
    pub data: *const u8,
    pub len: usize,
}
impl Bytes {
    fn of(s: &str) -> Self {
        Self {
            data: s.as_ptr(),
            len: s.len(),
        }
    }
}
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct UiSize {
    pub width: f32,
    pub height: f32,
}
#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Frame {
    pub id: u32,
    pub x: f32,
    pub y: f32,
    pub width: f32,
    pub height: f32,
}
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct Command {
    pub op: u32,
    pub id: u32,
    pub parent: i32,
    pub kind: u32,
    pub text: Bytes,
    pub label: Bytes,
    pub checked: u8,
    pub index: u32,
    pub appearance: Appearance,
    pub virtual_info: VirtualInfo,
    pub drawing: DrawingView,
    pub native_extension: ExtensionView,
}
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct Commands {
    pub data: *const Command,
    pub len: usize,
}
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct Frames {
    pub data: *const Frame,
    pub len: usize,
}
pub type Measure = unsafe extern "C" fn(*mut c_void, u32, f32, f32) -> UiSize;
#[derive(Default)]
struct OwnedCommand {
    op: u32,
    id: u32,
    parent: i32,
    kind: u32,
    text: Vec<u8>,
    label: String,
    checked: bool,
    checked_code: Option<u8>,
    index: u32,
    appearance: Appearance,
    font_family: Option<Rc<str>>,
    virtual_info: VirtualInfo,
    drawing: Option<Rc<Drawing>>,
    native_extension: Option<Rc<extension::Snapshot>>,
    image_source: Option<ImageSource>,
}
impl OwnedCommand {
    fn view(&self) -> Command {
        Command {
            op: self.op,
            id: self.id,
            parent: self.parent,
            kind: self.kind,
            text: self.image_source.as_ref().map_or(
                Bytes {
                    data: self.text.as_ptr(),
                    len: self.text.len(),
                },
                |source| {
                    let bytes = source.bytes();
                    Bytes {
                        data: bytes.as_ptr(),
                        len: bytes.len(),
                    }
                },
            ),
            label: Bytes::of(&self.label),
            checked: self.checked_code.unwrap_or(self.checked as u8),
            index: self.index,
            appearance: Appearance {
                font_family: self
                    .font_family
                    .as_deref()
                    .map(Bytes::of)
                    .unwrap_or_default(),
                ..self.appearance
            },
            virtual_info: self.virtual_info,
            drawing: self.drawing.as_ref().map(|d| d.view()).unwrap_or_default(),
            native_extension: self
                .native_extension
                .as_ref()
                .map(|e| e.view())
                .unwrap_or_default(),
        }
    }
}
const SWITCH: u32 = 11;
const SECURE_INPUT: u32 = 12;
const OTP_INPUT: u32 = 13;
const OTP_DISPLAY: u32 = 14;

/// Modifier keys held at submission. Software keyboards may supply none.
#[derive(Debug, Default, Clone, Copy, PartialEq, Eq)]
pub struct SubmitModifiers {
    pub shift: bool,
    pub control: bool,
    pub alt: bool,
    pub command: bool,
}
impl SubmitModifiers {
    fn decode(bits: u8) -> Self {
        Self {
            shift: bits & 1 != 0,
            control: bits & 2 != 0,
            alt: bits & 4 != 0,
            command: bits & 8 != 0,
        }
    }
}
type PlainTabAction = Rc<RefCell<dyn FnMut() -> bool>>;
type SubmitAction = Rc<RefCell<dyn FnMut(SubmitModifiers)>>;
struct CommittedEdit {
    before: Option<String>,
    callback: Box<dyn FnMut(String)>,
}

type Action = Rc<RefCell<dyn FnMut()>>;
#[derive(Clone)]
enum ControlBinding {
    CodeDisplay {
        groups: u32,
    },
    Click(Action, Option<Signal<u8>>),
    Number(Rc<number::NumberBinding>),
    Input {
        value: Signal<String>,
        submit: Option<(SubmitAction, u32)>,
        plain_tab: Option<PlainTabAction>,
        committed: Option<Rc<RefCell<CommittedEdit>>>,
        suggestions: Option<Rc<suggestions::Binding>>,
        placeholder_color: Option<Color>,
        groups: u32,
    },
    Toggle(Rc<RefCell<dyn FnMut(bool)>>),
}
struct Node {
    hidden: bool,
    parent: Option<u32>,
    kind: u32,
    decorative: bool,
    layout: NodeId,
    layout_kind: layout::Layout,
    text: String,
    label: String,
    checked: bool,
    binding: Option<ControlBinding>,
    middle_click: Option<Action>,
    effects: Vec<Effect>,
    origin: &'static Location<'static>,
    appearance: Appearance,
    font_family: Option<Rc<str>>,
    canvas: Option<drawing::CanvasState>,
    virtual_state: Option<Rc<dyn virtual_list::VirtualDriver>>,
    native_extension: Option<extension::ExtensionState>,
    image: Option<image::Binding>,
}
impl Drop for Node {
    fn drop(&mut self) {
        for effect in &self.effects {
            effect.dispose();
        }
        self.binding = None;
    }
}
struct Inner {
    nodes: BTreeMap<u32, Node>,
    tree: TaffyTree<(u32, u32)>,
    next: u32,
    pending: Vec<OwnedCommand>,
    scroll_targets: BTreeMap<u32, (u32, bool)>,
    outgoing: Vec<OwnedCommand>,
    commands: Vec<Command>,
    frames: Vec<Frame>,
    previous: BTreeMap<u32, Frame>,
    split_sizes: BTreeMap<u32, (f32, Signal<bool>)>,
    anchors: BTreeMap<u32, anchor::Anchor>,
    overlays: BTreeMap<u32, overlay::Mounted>,
    context_actions: BTreeMap<u32, Action>,
    navigation_keys: BTreeMap<u32, advanced::KeyBinding>,
    dispatcher: Rc<dispatch::Dispatcher>,
    snapshot: Option<Rc<embedding::SnapshotHandler>>,
    services: system::Services,
    images: image::Pool,
    viewport: Signal<Viewport>,
    tokens: Tokens,
    theme_scheme: Signal<Option<ColorScheme>>,
    environment: Signal<Option<Environment>>,
    windows_palette: Signal<Option<WindowsPalette>>,
    composition: BTreeMap<u32, Signal<bool>>,
    focus: focus::State,
    shortcuts: shortcuts::State,
    menus: menus::State,
    interactions: interactions::State,
    layout_awaiting_updates: bool,
    capabilities: Signal<Option<UiCapabilities>>,
    window_token: u64,
    application_identifier: String,
    native_notified: bool,
}
impl Inner {
    fn scroll_owner(&self, target: u32) -> Option<u32> {
        let mut current = Some(target);
        while let Some(id) = current {
            let node = self.nodes.get(&id)?;
            match node.kind {
                7 => return None,
                6 if id != target => return Some(id),
                _ => current = node.parent,
            }
        }
        None
    }

    fn flush_scroll_targets(&mut self) {
        let targets = std::mem::take(&mut self.scroll_targets);
        if self.dispatcher.is_closing() {
            return;
        }
        for (owner, (id, centered)) in targets {
            if self.scroll_owner(id) == Some(owner) && !self.blocked(id) {
                self.pending.push(OwnedCommand {
                    op: 64,
                    checked: centered,
                    id,
                    index: owner,
                    ..Default::default()
                });
            }
        }
    }

    fn remove(
        &mut self,
        id: u32,
        focus_changes: &mut Vec<Signal<bool>>,
        shortcut_retirements: &mut Vec<Rc<shortcuts::Registration>>,
        menu_retirements: &mut Vec<Rc<menus::Entry>>,
    ) -> Vec<Node> {
        let children: Vec<_> = self
            .nodes
            .get(&id)
            .map(|node| {
                self.tree
                    .children(node.layout)
                    .unwrap()
                    .into_iter()
                    .map(|child| self.tree.get_node_context(child).unwrap().0)
                    .collect()
            })
            .unwrap_or_default();
        let mut removed = Vec::new();
        for child in children {
            removed.extend(self.remove(
                child,
                focus_changes,
                shortcut_retirements,
                menu_retirements,
            ));
        }
        if let Some(node) = self.nodes.remove(&id) {
            self.focus.remove(id, &self.nodes, focus_changes);
            focus_changes.extend(self.composition.remove(&id));
            self.interactions.remove(id, &mut self.pending);
            self.menus
                .remove_container(id, &mut self.pending, menu_retirements);
            self.shortcuts
                .remove_container(id, &mut self.pending, shortcut_retirements);
            self.tree.remove(node.layout).expect("existing layout node");
            // Taffy detaches the child without invalidating the parent's cached size.
            if let Some(parent) = node.parent {
                self.tree.mark_dirty(self.nodes[&parent].layout).unwrap();
            }
            self.previous.remove(&id);
            self.anchors.remove(&id);
            self.overlays.remove(&id);
            self.context_actions.remove(&id);
            self.navigation_keys.remove(&id);
            self.split_sizes.remove(&id);
            self.pending.push(OwnedCommand {
                op: 1,
                id,
                parent: -1,
                kind: node.kind,
                text: Vec::new(),
                label: String::new(),
                checked: false,
                index: 0,
                appearance: Appearance::default(),
                ..OwnedCommand::default()
            });
            if let Some(binding) = &node.image {
                if let Some(release) = self.images.release(binding.resource) {
                    self.pending.push(release);
                }
            }
            removed.push(node);
        }
        removed
    }
    fn text(&mut self, id: u32, value: String) {
        assert!(!value.contains('\0'), "control text cannot contain NUL");
        if let Some(n) = self.nodes.get_mut(&id) {
            if let Some(
                ControlBinding::Input { groups, .. } | ControlBinding::CodeDisplay { groups },
            ) = &n.binding
            {
                assert!(otp::accepts(*groups, value.as_bytes()), "invalid OTP value");
            }
            assert!(
                !matches!(n.kind, CONTENT_BUTTON | ICON),
                "change the child text instead"
            );
            if n.text != value {
                n.text = value.clone();
                self.tree.mark_dirty(n.layout).unwrap();
                let kind = n.kind;
                self.send_text(id, kind, value);
            }
        }
    }
    fn send_text(&mut self, id: u32, kind: u32, value: String) {
        self.pending.push(OwnedCommand {
            op: 2,
            id,
            parent: -1,
            kind,
            text: value.into_bytes(),
            ..OwnedCommand::default()
        });
    }
    fn boolean(&mut self, id: u32, value: bool) {
        if let Some(n) = self.nodes.get_mut(&id) {
            if n.checked != value {
                n.checked = value;
                self.pending.push(OwnedCommand {
                    op: 3,
                    id,
                    parent: -1,
                    kind: n.kind,
                    text: Vec::new(),
                    label: String::new(),
                    checked: value,
                    index: 0,
                    appearance: Appearance::default(),
                    ..OwnedCommand::default()
                });
            }
        }
    }
}
fn remove_nodes(inner: &Rc<RefCell<Inner>>, id: u32) {
    let mut focus_changes = Vec::new();
    let mut shortcut_retirements = Vec::new();
    let mut menu_retirements = Vec::new();
    let removed = inner.borrow_mut().remove(
        id,
        &mut focus_changes,
        &mut shortcut_retirements,
        &mut menu_retirements,
    );
    let states: Vec<_> = removed
        .iter()
        .filter_map(|node| match &node.binding {
            Some(ControlBinding::Click(_, observed)) => observed.clone(),
            _ => None,
        })
        .collect();
    // Retire node effects before notifying surviving focus observers.
    drop(removed);
    interactions::retire_removed(inner);
    for registration in shortcut_retirements {
        registration.dispose();
    }
    for menu in menu_retirements {
        menu.dispose();
    }
    batch(|| {
        for state in states {
            state.set(0);
        }
        for focused in focus_changes {
            focused.set(false);
        }
    });
}
/// Builds a window or embedded view. Each container passes its own construction
/// context to its children. Pass that `&mut Ui` to a function to reuse a section.
pub struct Ui {
    inner: Rc<RefCell<Inner>>,
    parent: u32,
    title: String,
    identifier: String,
    size: UiSize,
    owner: ThreadId,
    busy: Cell<bool>,
    error: RefCell<String>,
    scope: Option<Scope>,
    token_usage: Option<TokenUsage>,
}
impl Drop for Ui {
    fn drop(&mut self) {
        // Construction contexts have no identifier and never own a window root.
        if !self.identifier.is_empty() {
            windows::opener_closed(&self.inner);
            let token = self.inner.borrow().window_token;
            windows::destroyed(token);
        }
        if self.scope.is_some() {
            self.inner.borrow_mut().images.closed = true;
            system::close(self);
            shortcuts::close(&self.inner);
            menus::close(&self.inner);
            interactions::close(&self.inner);
            focus::close(&self.inner);
        }
        // Dispose the scope in one pass before node handles unregister individually.
        if let Some(scope) = self.scope.take() {
            scope.dispose();
        }
    }
}
/// A handle for binding a control's properties. Keeping a handle does not
/// extend the lifetime of the underlying native view.
#[derive(Clone)]
pub struct Element {
    inner: Weak<RefCell<Inner>>,
    id: u32,
}
/// One node returned by [`Ui::inspect`]. Use the source location to find the
/// builder call. Node IDs belong to this instance and can change after a remount.
#[derive(Debug)]
pub struct NodeSnapshot {
    pub id: u32,
    pub parent: Option<u32>,
    pub kind: u32,
    pub text: String,
    pub label: String,
    pub source: &'static str,
    pub line: u32,
}
impl Ui {
    /// Starts a view with the title, identifier and initial logical size from
    /// the package's `[package.metadata.eidos]` table.
    ///
    /// # Panics
    ///
    /// Panics if either dimension is nonpositive or nonfinite, or if the title
    /// contains NUL. The identifier must have at least two dot-separated ASCII
    /// alphanumeric segments starting with letters. Each segment can have up to
    /// 63 characters and the whole identifier up to 128.
    #[track_caller]
    pub fn new(
        title: impl Into<String>,
        identifier: impl Into<String>,
        width: f32,
        height: f32,
    ) -> Self {
        assert!(
            width.is_finite() && height.is_finite() && width > 0. && height > 0.,
            "invalid window size"
        );
        let title = title.into();
        let identifier = identifier.into();
        assert!(!title.contains('\0'), "title cannot contain NUL");
        assert!(
            identifier.len() <= 128
                && identifier.split('.').count() >= 2
                && identifier.split('.').all(|part| !part.is_empty()
                    && part.len() <= 63
                    && part.as_bytes()[0].is_ascii_alphabetic()
                    && part.bytes().all(|c| c.is_ascii_alphanumeric())),
            "invalid application identifier"
        );
        let inner = Rc::new(RefCell::new(Inner {
            nodes: BTreeMap::new(),
            tree: TaffyTree::new(),
            next: 0,
            pending: Vec::new(),
            scroll_targets: BTreeMap::new(),
            outgoing: Vec::new(),
            commands: Vec::new(),
            frames: Vec::new(),
            previous: BTreeMap::new(),
            anchors: BTreeMap::new(),
            overlays: BTreeMap::new(),
            context_actions: BTreeMap::new(),
            navigation_keys: BTreeMap::new(),
            split_sizes: BTreeMap::new(),
            dispatcher: Rc::new(dispatch::Dispatcher::default()),
            snapshot: None,
            services: system::Services::default(),
            images: image::Pool::default(),
            viewport: signal(Viewport { width, height }),
            tokens: Tokens::default(),
            environment: signal(None),
            windows_palette: signal(None),
            theme_scheme: signal(None),
            composition: BTreeMap::new(),
            focus: focus::State::default(),
            shortcuts: shortcuts::State::default(),
            menus: menus::State::default(),
            interactions: interactions::State::default(),
            layout_awaiting_updates: false,
            capabilities: signal(None),
            window_token: 0,
            application_identifier: identifier.clone(),
            native_notified: false,
        }));
        inner.borrow().tokens.attach(&inner);
        windows::register(&inner);
        let mut ui = Self {
            inner,
            parent: 0,
            title,
            identifier,
            size: UiSize { width, height },
            owner: thread::current().id(),
            busy: Cell::new(false),
            error: RefCell::new(String::new()),
            scope: None,
            token_usage: None,
        };
        ui.create(
            0,
            None,
            Style::default(),
            String::new(),
            String::new(),
            false,
            None,
        );
        ui
    }
    fn context(inner: Rc<RefCell<Inner>>, parent: u32, token_usage: Option<TokenUsage>) -> Self {
        Self {
            inner,
            parent,
            title: String::new(),
            identifier: String::new(),
            size: UiSize::default(),
            owner: thread::current().id(),
            busy: Cell::new(false),
            error: RefCell::new(String::new()),
            scope: None,
            token_usage,
        }
    }
    #[track_caller]
    #[allow(clippy::too_many_arguments)]
    fn create(
        &mut self,
        kind: u32,
        parent: Option<u32>,
        style: Style,
        text: String,
        label: String,
        checked: bool,
        binding: Option<ControlBinding>,
    ) -> Element {
        self.create_indexed(kind, parent, style, text, label, checked, binding, 0)
    }
    #[track_caller]
    #[allow(clippy::too_many_arguments)]
    fn create_indexed(
        &mut self,
        kind: u32,
        parent: Option<u32>,
        style: Style,
        text: String,
        label: String,
        checked: bool,
        binding: Option<ControlBinding>,
        hint: u32,
    ) -> Element {
        assert!(
            !text.contains('\0') && !label.contains('\0'),
            "control strings cannot contain NUL"
        );
        let mut inner = self.inner.borrow_mut();
        let decorative = parent.is_some_and(|id| {
            let parent = &inner.nodes[&id];
            parent.decorative || parent.kind == CONTENT_BUTTON
        });
        assert!(
            !decorative || matches!(kind, 0..=2 | 8..=10 | ICON | BADGE),
            "button content cannot contain nested controls"
        );
        assert!(
            !(decorative && kind == 2 && checked),
            "button content cannot contain selectable text"
        );
        let id = inner.next;
        assert!(id < i32::MAX as u32, "native node IDs exhausted");
        inner.next += 1;
        let appearance = style.appearance_for(kind);
        let layout_kind = match kind {
            1 | CONTENT_BUTTON => Layout::Row,
            10 => Layout::Stack,
            _ => Layout::Column,
        };
        let layout_style = style.for_node(&inner, kind, layout_kind, parent);
        let layout = inner
            .tree
            .new_leaf_with_context(layout_style, (id, kind))
            .unwrap();
        if let Some(parent) = parent {
            let p = inner.nodes[&parent].layout;
            inner.tree.add_child(p, layout).unwrap();
        }
        let index = match &binding {
            Some(ControlBinding::Number(binding)) => binding.hints,
            Some(ControlBinding::Input { groups, .. } | ControlBinding::CodeDisplay { groups }) => {
                *groups
            }
            _ => hint,
        };
        inner.nodes.insert(
            id,
            Node {
                hidden: false,
                decorative,
                parent,
                kind,
                layout,
                layout_kind,
                text: text.clone(),
                label: label.clone(),
                checked,
                binding,
                middle_click: None,
                effects: Vec::new(),
                origin: Location::caller(),
                appearance,
                font_family: style.font_family.clone(),
                canvas: None,
                virtual_state: None,
                native_extension: None,
                image: None,
            },
        );
        inner.pending.push(OwnedCommand {
            op: 0,
            id,
            parent: parent.map(|p| p as i32).unwrap_or(-1),
            kind,
            text: text.into_bytes(),
            label,
            checked,
            index,
            appearance: Appearance::default(),
            ..OwnedCommand::default()
        });
        if appearance.mask != 0 {
            inner.pending.push(OwnedCommand {
                op: 5,
                id,
                parent: -1,
                kind,
                text: Vec::new(),
                label: String::new(),
                checked: false,
                index: 0,
                appearance,
                font_family: style.font_family,
                ..OwnedCommand::default()
            });
        }
        Element {
            inner: Rc::downgrade(&self.inner),
            id,
        }
    }
    #[track_caller]
    fn container(&mut self, kind: u32, style: Style, build: impl FnOnce(&mut Ui)) -> Element {
        let element = self.create(
            kind,
            Some(self.parent),
            style,
            String::new(),
            String::new(),
            false,
            None,
        );
        let mut child = Self::context(self.inner.clone(), element.id, self.token_usage.clone());
        build(&mut child);
        element
    }
    /// Arranges children vertically. Use [`style!`] to set padding and gaps.
    #[track_caller]
    pub fn column(&mut self, style: Style, build: impl FnOnce(&mut Ui)) -> Element {
        self.container(0, style, build)
    }
    /// Arranges children horizontally. Use [`Wrap::Wrap`] to allow line breaks.
    #[track_caller]
    pub fn row(&mut self, style: Style, build: impl FnOnce(&mut Ui)) -> Element {
        self.container(1, style, build)
    }
    /// Adds a scroll view with a column for its contents. Give the viewport
    /// a height or a share of the available space with `grow`.
    #[track_caller]
    pub fn scroll(&mut self, style: Style, build: impl FnOnce(&mut Ui)) -> Element {
        self.container(6, style, |ui| {
            ui.column(Style::default(), build);
        })
    }
    /// Shows the string returned by `read` and tracks the signals it reads.
    /// A change to the text also invalidates the label's measured size.
    #[track_caller]
    pub fn text(&mut self, read: impl Fn() -> String + 'static) -> Element {
        self.text_label(read, false)
    }

    /// Show read-only text with native selection and copying. The label wraps
    /// at the available width. Place it outside button content.
    #[track_caller]
    pub fn selectable_text(&mut self, read: impl Fn() -> String + 'static) -> Element {
        self.text_label(read, true)
    }

    #[track_caller]
    fn text_label(&mut self, read: impl Fn() -> String + 'static, selectable: bool) -> Element {
        let element = self.create(
            2,
            Some(self.parent),
            Style::default(),
            String::new(),
            String::new(),
            selectable,
            None,
        );
        element.text(read);
        element
    }
    /// Display a decorative glyph without creating an accessibility or keyboard stop.
    /// Keep meaningful descriptions on the associated control.
    #[track_caller]
    pub fn decorative_text(&mut self, read: impl Fn() -> String + 'static) -> Element {
        let element = self.text(read);
        let mut inner = self.inner.borrow_mut();
        if let Some(node) = inner.nodes.get_mut(&element.id) {
            // A content button already owns its decorations and their input.
            if !node.decorative {
                node.decorative = true;
                inner.pending.push(OwnedCommand {
                    op: 48,
                    id: element.id,
                    kind: 2,
                    ..Default::default()
                });
            }
        }
        element
    }

    /// Calls `clicked` on the UI thread when the user activates the button.
    #[track_caller]
    pub fn button(&mut self, label: impl Into<String>, clicked: impl FnMut() + 'static) -> Element {
        self.create(
            3,
            Some(self.parent),
            Style::default(),
            label.into(),
            String::new(),
            false,
            Some(ControlBinding::Click(Rc::new(RefCell::new(clicked)), None)),
        )
    }
    /// Binds an accessible text field to a string signal in both directions.
    /// Use [`Element::on_submit`] for Return or Done and [`Ui::editor`] for rich text.
    #[track_caller]
    pub fn input(&mut self, label: impl Into<String>, value: Signal<String>) -> Element {
        self.text_field(4, label.into(), value, 0, false)
    }
    /// Creates a native masked field. The label names the field for accessibility.
    /// [`Ui::inspect`] omits the value. The signal and native bridge still carry
    /// the unmasked string, so avoid logging it and clear it when finished.
    #[track_caller]
    pub fn secure_input(&mut self, label: impl Into<String>, value: Signal<String>) -> Element {
        self.text_field(SECURE_INPUT, label.into(), value, 0, false)
    }
    #[track_caller]
    fn text_field(
        &mut self,
        kind: u32,
        label: String,
        value: Signal<String>,
        groups: u32,
        masked: bool,
    ) -> Element {
        let initial = untrack(|| value.get());
        assert!(
            otp::accepts(groups, initial.as_bytes()),
            "invalid OTP value"
        );
        let element = self.create(
            kind,
            Some(self.parent),
            Style::default(),
            initial,
            label,
            masked,
            Some(if kind == OTP_DISPLAY {
                ControlBinding::CodeDisplay { groups }
            } else {
                ControlBinding::Input {
                    value: value.clone(),
                    submit: None,
                    plain_tab: None,
                    committed: None,
                    suggestions: None,
                    placeholder_color: None,
                    groups,
                }
            }),
        );
        element.text(move || value.get());
        element
    }
    /// Binds a labeled on/off control to a Boolean signal in both directions.
    #[track_caller]
    pub fn toggle(&mut self, label: impl Into<String>, value: Signal<bool>) -> Element {
        self.boolean_control(5, label.into(), String::new(), value, |_| {})
    }
    /// Creates a compact native switch. The label supplies its accessible name
    /// without adding visible text. Use [`Ui::toggle`] for a built-in caption.
    #[track_caller]
    pub fn switch(&mut self, label: impl Into<String>, value: Signal<bool>) -> Element {
        self.switch_with_action(label, value, |_| {})
    }
    /// Runs `edited` after a user changes the switch. Initial values and writes
    /// to the signal from Rust (including host snapshots) do not call it.
    #[track_caller]
    pub fn switch_with_action(
        &mut self,
        label: impl Into<String>,
        value: Signal<bool>,
        edited: impl FnMut(bool) + 'static,
    ) -> Element {
        self.boolean_control(SWITCH, String::new(), label.into(), value, edited)
    }
    #[track_caller]
    fn boolean_control(
        &mut self,
        kind: u32,
        text: String,
        label: String,
        value: Signal<bool>,
        mut edited: impl FnMut(bool) + 'static,
    ) -> Element {
        let write = value.clone();
        let element = self.create(
            kind,
            Some(self.parent),
            Style::default(),
            text,
            label,
            untrack(|| value.get()),
            Some(ControlBinding::Toggle(Rc::new(RefCell::new(
                move |checked| {
                    if untrack(|| write.get()) != checked {
                        write.set(checked);
                        edited(checked);
                    }
                },
            )))),
        );
        let weak = element.inner.clone();
        let id = element.id;
        let effect = effect(move || {
            let checked = value.get();
            if let Some(inner) = weak.upgrade() {
                inner.borrow_mut().boolean(id, checked)
            }
        });
        element.retain(effect);
        element
    }
    /// Applies reactive style to the current construction container.
    pub fn style(&self, read: impl Fn() -> Style + 'static) {
        Element {
            inner: Rc::downgrade(&self.inner),
            id: self.parent,
        }
        .style(read);
    }

    /// Mounts the branch only while the condition is true. Unmount disposes its effects.
    #[track_caller]
    pub fn show_when(
        &mut self,
        condition: impl Fn() -> bool + 'static,
        build: impl Fn(&mut Ui) + 'static,
    ) -> Element {
        let holder = self.column(Style::default(), |_| {});
        let weak = holder.inner.clone();
        let parent = holder.id;
        let usage = self.token_usage.clone();
        let mut branch: Option<(Scope, u32)> = None;
        let effect = effect(move || {
            let visible = condition();
            untrack(|| {
                if visible && branch.is_none() {
                    if let Some(inner) = weak.upgrade() {
                        let scope = Scope::detached();
                        let id = scope.run(|| {
                            let mut ui = Ui::context(inner, parent, usage.clone());
                            ui.column(Style::default(), |ui| build(ui)).id
                        });
                        branch = Some((scope, id));
                    }
                } else if !visible {
                    if let Some((scope, id)) = branch.take() {
                        scope.dispose();
                        if let Some(inner) = weak.upgrade() {
                            remove_nodes(&inner, id);
                        }
                    }
                }
            });
        });
        holder.retain(effect);
        holder
    }
    /// Builds one row per unique key. When an item moves, its native views
    /// and local state move with it. Read the supplied item signal in a reactive
    /// closure to receive edits to an existing key.
    ///
    /// This mounts all rows. Use [`Ui::virtual_list`] for a large collection.
    #[track_caller]
    pub fn for_each_keyed<T: Clone + PartialEq + 'static, K: Ord + Clone + 'static>(
        &mut self,
        items: impl Fn() -> Vec<T> + 'static,
        key: impl Fn(&T) -> K + 'static,
        render: impl Fn(&mut Ui, Signal<T>) + 'static,
    ) -> Element {
        self.for_each_keyed_layout(Layout::Column, Style::default(), items, key, render)
    }
    /// Keyed items arranged in a shared layout. Each render scope is one layout item.
    #[track_caller]
    pub fn for_each_keyed_layout<T: Clone + PartialEq + 'static, K: Ord + Clone + 'static>(
        &mut self,
        layout: Layout,
        style: Style,
        items: impl Fn() -> Vec<T> + 'static,
        key: impl Fn(&T) -> K + 'static,
        render: impl Fn(&mut Ui, Signal<T>) + 'static,
    ) -> Element {
        let holder = self.layout_container(layout, style, |_| {});
        let weak = holder.inner.clone();
        let parent = holder.id;
        let usage = self.token_usage.clone();
        let mut rows: BTreeMap<K, (Scope, u32, Signal<T>)> = BTreeMap::new();
        let mut previous_order = Vec::new();
        let effect = effect(move || {
            let items = items();
            untrack(|| {
                let Some(inner) = weak.upgrade() else { return };
                let keyed: Vec<_> = items.into_iter().map(|item| (key(&item), item)).collect();
                let mut keys = BTreeSet::new();
                for (key, _) in &keyed {
                    assert!(keys.insert(key.clone()), "duplicate keyed row");
                }
                let mut ordered = Vec::new();
                for (k, item) in keyed {
                    let id = if let Some((_, id, value)) = rows.get(&k) {
                        value.set(item);
                        *id
                    } else {
                        let scope = Scope::detached();
                        let value = signal(item);
                        let id = scope.run(|| {
                            let mut ui = Ui::context(inner.clone(), parent, usage.clone());
                            ui.column(Style::default(), |ui| render(ui, value.clone()))
                                .id
                        });
                        rows.insert(k, (scope, id, value));
                        id
                    };
                    ordered.push(id);
                }
                let stale: Vec<_> = rows
                    .keys()
                    .filter(|k| !keys.contains(*k))
                    .cloned()
                    .collect();
                for key in stale {
                    let (scope, id, _) = rows.remove(&key).unwrap();
                    scope.dispose();
                    remove_nodes(&inner, id);
                }
                let mut inner = inner.borrow_mut();
                let layouts: Vec<_> = ordered.iter().map(|id| inner.nodes[id].layout).collect();
                let p = inner.nodes[&parent].layout;
                inner.tree.set_children(p, &layouts).unwrap();
                if previous_order != ordered {
                    for (index, &id) in ordered.iter().enumerate() {
                        inner.pending.push(OwnedCommand {
                            op: 4,
                            id,
                            parent: parent as i32,
                            kind: 0,
                            text: Vec::new(),
                            label: String::new(),
                            checked: false,
                            index: index as u32,
                            appearance: Appearance::default(),
                            ..OwnedCommand::default()
                        });
                    }
                    previous_order = ordered;
                }
            });
        });
        holder.retain(effect);
        holder
    }
    /// Copies the current Rust view tree for tests and inspection tools.
    /// Native geometry and frame presentation are outside this snapshot.
    pub fn inspect(&self) -> Vec<NodeSnapshot> {
        self.inner
            .borrow()
            .nodes
            .iter()
            .map(|(&id, n)| NodeSnapshot {
                id,
                parent: n.parent,
                kind: n.kind,
                text: if matches!(n.kind, SECURE_INPUT | OTP_INPUT | OTP_DISPLAY) {
                    String::new()
                } else {
                    n.text.clone()
                },
                label: n.label.clone(),
                source: n.origin.file(),
                line: n.origin.line(),
            })
            .collect()
    }
}
impl Element {
    /// Scrolls the nearest enclosing [Ui::scroll] vertically just enough to
    /// reveal this element after layout, without moving focus. Only the last
    /// request per scroll view in a batch applies. Hidden or removed targets
    /// are ignored. Requests do not cross virtual list boundaries.
    pub fn scroll_into_view(&self) {
        self.reveal_in_scroll(false);
    }

    /// Center the target vertically where possible on AppKit and WinUI without moving focus.
    pub fn scroll_into_view_centered(&self) {
        self.reveal_in_scroll(true);
    }

    fn reveal_in_scroll(&self, centered: bool) {
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        let mut inner = inner.borrow_mut();
        if inner.dispatcher.is_closing() || inner.blocked(self.id) {
            return;
        }
        if let Some(owner) = inner.scroll_owner(self.id) {
            inner.scroll_targets.insert(owner, (self.id, centered));
        }
    }

    /// Registers a Return or Done action on a single-line input or OTP field.
    /// Read the field's signal in the action. Registering again replaces it.
    ///
    /// # Panics
    ///
    /// Panics if the mounted element is not a single-line field.
    #[track_caller]
    pub fn on_submit(&self, mut action: impl FnMut() + 'static) {
        self.register_submit(0, move |_| action());
    }

    /// Sets a stable identifier on the native automation peer. This leaves the spoken name intact.
    pub fn automation_id(&self, identifier: impl Into<String>) {
        let identifier = identifier.into();
        assert!(
            !identifier.trim().is_empty()
                && identifier.len() <= 256
                && !identifier.chars().any(char::is_control),
            "invalid automation identifier"
        );
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        let mut inner = inner.borrow_mut();
        let Some(node) = inner.nodes.get(&self.id) else {
            return;
        };
        let kind = node.kind;
        inner.pending.push(OwnedCommand {
            op: 45,
            id: self.id,
            kind,
            text: identifier.into_bytes(),
            ..Default::default()
        });
    }

    /// Receives completed user edits on input and search fields. The bound signal
    /// still follows marked text. Setting the signal does not invoke this callback.
    pub fn on_committed_edit(&self, action: impl FnMut(String) + 'static) {
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        let mut inner = inner.borrow_mut();
        let Some(node) = inner.nodes.get_mut(&self.id) else {
            return;
        };
        assert!(
            matches!(node.kind, 4 | 17),
            "expected an input or search field"
        );
        let Some(ControlBinding::Input { committed, .. }) = &mut node.binding else {
            unreachable!()
        };
        let previous = committed.replace(Rc::new(RefCell::new(CommittedEdit {
            before: None,
            callback: Box::new(action),
        })));
        drop(inner);
        drop(previous);
    }

    /// Replaces any previous submit handler, including one set by `on_submit`.
    pub fn on_submit_with_modifiers(&self, action: impl FnMut(SubmitModifiers) + 'static) {
        self.register_submit(1, action);
    }

    /// Like `on_submit_with_modifiers` for ordinary inputs, ignoring held Return
    /// repeats on macOS and Windows. Other platforms keep native submit behavior.
    pub fn on_submit_once_with_modifiers(&self, action: impl FnMut(SubmitModifiers) + 'static) {
        self.register_submit(3, action);
    }

    /// Handles unmodified Tab in an ordinary input on macOS and Windows.
    /// Return true to consume it or false to keep native focus navigation.
    /// A later registration replaces this callback.
    /// Other platforms keep native navigation and ignore this registration.
    pub fn on_plain_tab(&self, action: impl FnMut() -> bool + 'static) {
        if cfg!(not(any(target_os = "macos", windows, test))) {
            return;
        }
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        let mut inner = inner.borrow_mut();
        let Some(node) = inner.nodes.get_mut(&self.id) else {
            return;
        };
        assert_eq!(node.kind, 4, "on_plain_tab requires an ordinary input");
        let Some(ControlBinding::Input { plain_tab, .. }) = &mut node.binding else {
            unreachable!()
        };
        let previous = plain_tab.replace(Rc::new(RefCell::new(action)));
        if previous.is_none() {
            inner.pending.push(OwnedCommand {
                op: 62,
                id: self.id,
                ..Default::default()
            });
        }
        drop(inner);
        drop(previous);
    }

    #[track_caller]
    fn register_submit(&self, mode: u32, action: impl FnMut(SubmitModifiers) + 'static) {
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        let mode_supported = if cfg!(any(target_os = "macos", windows)) {
            mode
        } else {
            mode & 1
        };
        let previous = {
            let mut inner = inner.borrow_mut();
            let Some(node) = inner.nodes.get_mut(&self.id) else {
                return;
            };
            if mode == 3 {
                assert_eq!(
                    node.kind, 4,
                    "on_submit_once_with_modifiers requires an ordinary input"
                );
            }
            if let Some(ControlBinding::Number(binding)) = &node.binding {
                let binding = binding.clone();
                drop(inner);
                binding.submit.replace(Some(Rc::new(RefCell::new(action))));
                return;
            }
            let Some(ControlBinding::Input { submit, .. }) = &mut node.binding else {
                panic!("on_submit requires a single-line field");
            };
            submit.replace((Rc::new(RefCell::new(action)), mode_supported))
        };
        if previous
            .as_ref()
            .is_none_or(|(_, old)| *old != mode_supported)
        {
            inner.borrow_mut().pending.push(OwnedCommand {
                op: 31,
                index: mode_supported,
                id: self.id,
                ..Default::default()
            });
        }
    }

    fn retain(&self, effect: Effect) {
        if let Some(inner) = self.inner.upgrade() {
            if let Some(node) = inner.borrow_mut().nodes.get_mut(&self.id) {
                node.effects.push(effect);
            }
        }
    }
    /// Binds the element's text to a calculation for its mounted lifetime.
    pub fn text(&self, read: impl Fn() -> String + 'static) {
        let weak = self.inner.clone();
        let id = self.id;
        let effect = effect(move || {
            let value = read();
            if let Some(inner) = weak.upgrade() {
                inner.borrow_mut().text(id, value);
            }
        });
        self.retain(effect);
    }
    /// Replaces the style whenever a signal read by the closure changes.
    /// Include any dimensions you want to keep. Omitted fields return to
    /// their defaults.
    pub fn style(&self, read: impl Fn() -> Style + 'static) {
        let weak = self.inner.clone();
        let id = self.id;
        let effect = effect(move || {
            let style = read();
            if let Some(inner) = weak.upgrade() {
                let mut inner = inner.borrow_mut();
                if let Some(node) = inner.nodes.get(&id) {
                    let (layout, kind, old) = (node.layout, node.kind, node.appearance);
                    let appearance = style.appearance_for(kind);
                    let mut layout_style =
                        style.for_node(&inner, kind, node.layout_kind, node.parent);
                    if node.hidden {
                        layout_style.display = Display::None;
                    }
                    let step_enabled = match &node.binding {
                        Some(ControlBinding::Number(number)) => number.step_enabled.clone(),
                        _ => None,
                    };
                    if step_enabled.is_some() && style.width.is_none() {
                        layout_style.flex_grow = style.grow.max(1.);
                        layout_style.flex_shrink = style.shrink.max(1.);
                    }
                    if inner.anchors.contains_key(&id) {
                        layout_style.position = taffy::Position::Absolute;
                    }
                    let family_changed = node.font_family != style.font_family;
                    let current = inner.tree.style(layout).unwrap();
                    // The native viewport owns the scrollbar reservation.
                    if kind == 6 {
                        layout_style.scrollbar_width = current.scrollbar_width;
                    }
                    if current != &layout_style {
                        inner.tree.set_style(layout, layout_style).unwrap();
                    }
                    // Keep this input-only property out of every native appearance record.
                    if kind == 4 {
                        if let Some(ControlBinding::Input {
                            placeholder_color, ..
                        }) = inner.nodes.get_mut(&id).unwrap().binding.as_mut()
                        {
                            let next = style.placeholder_color;
                            if *placeholder_color != next {
                                let presence_changed =
                                    placeholder_color.is_some() != next.is_some();
                                *placeholder_color = next;
                                if presence_changed
                                    && cfg!(any(target_os = "ios", target_os = "linux"))
                                {
                                    // These hosts may add/remove the hint when opting in.
                                    inner.tree.mark_dirty(layout).unwrap();
                                }
                                inner.pending.push(OwnedCommand {
                                    op: 49,
                                    id,
                                    kind,
                                    checked: next.is_some(),
                                    index: next.map_or(0, |color| color.0),
                                    ..Default::default()
                                });
                            }
                        }
                    }
                    if appearance != old || family_changed {
                        let node = inner.nodes.get_mut(&id).unwrap();
                        node.appearance = appearance;
                        node.font_family = style.font_family.clone();
                        let intrinsic_mask = (1 << 3)
                            | (1 << 4)
                            | (1 << 12)
                            | (1 << 21)
                            | (1 << 24)
                            | if kind == 2 { 1 << 31 } else { 0 }
                            | (1 << 25)
                            | (1 << 26)
                            | (1 << 14)
                            | (0b1111 << 15)
                            | if cfg!(target_os = "macos") { 1 << 9 } else { 0 };
                        if ((appearance.mask ^ old.mask) & intrinsic_mask) != 0
                            || appearance.font_size != old.font_size
                            || family_changed
                            || appearance.font_weight != old.font_weight
                            || appearance.font_italic != old.font_italic
                            || appearance.border_width != old.border_width
                            || (cfg!(target_os = "macos")
                                && appearance.macos_bezel_style != old.macos_bezel_style)
                        {
                            inner.tree.mark_dirty(layout).unwrap();
                        }
                        inner.pending.push(OwnedCommand {
                            op: 5,
                            id,
                            parent: -1,
                            kind,
                            text: Vec::new(),
                            label: String::new(),
                            checked: false,
                            index: 0,
                            appearance,
                            font_family: style.font_family,
                            ..OwnedCommand::default()
                        });
                        if appearance.mask & 128 != 0
                            && appearance.enabled == 0
                            && !inner.composition.is_empty()
                        {
                            let changes = composition::cancel_blocked(&mut inner);
                            drop(inner);
                            for (state, next) in changes {
                                state.set(next);
                            }
                            if let Some(enabled) = step_enabled {
                                enabled.set(false);
                            }
                        } else if let Some(enabled) = step_enabled {
                            drop(inner);
                            enabled.set(appearance.enabled != 0);
                        }
                    }
                }
            }
        });
        self.retain(effect);
    }
}

/// Expands nested controls into [`Ui`] method calls. Container blocks pass a
/// child builder to their contents. Use `rust { ... }` for local Rust code.
#[macro_export]
macro_rules! ui {
    ($ui:ident, $($body:tt)*) => { $crate::ui!(@items $ui; $($body)*); };
    (@items $ui:ident;) => {};
    (@items $ui:ident; button($label:expr, $action:expr) { $($children:tt)* } $($rest:tt)*) => {{ $ui.button_content($label, $action, |$ui| {$crate::ui!(@items $ui; $($children)*);}); $crate::ui!(@items $ui; $($rest)*); }};
    (@items $ui:ident; column($($styles:tt)*) { $($children:tt)* } $($rest:tt)*) => {{ $ui.column($crate::style!{$($styles)*}, |$ui| {$crate::ui!(@items $ui; $($children)*);}); $crate::ui!(@items $ui; $($rest)*); }};
    (@items $ui:ident; row($($styles:tt)*) { $($children:tt)* } $($rest:tt)*) => {{ $ui.row($crate::style!{$($styles)*}, |$ui| {$crate::ui!(@items $ui; $($children)*);}); $crate::ui!(@items $ui; $($rest)*); }};
    (@items $ui:ident; grid($($styles:tt)*) { $($children:tt)* } $($rest:tt)*) => {{ $ui.grid($crate::style!{$($styles)*}, |$ui| {$crate::ui!(@items $ui; $($children)*);}); $crate::ui!(@items $ui; $($rest)*); }};
    (@items $ui:ident; stack($($styles:tt)*) { $($children:tt)* } $($rest:tt)*) => {{ $ui.stack($crate::style!{$($styles)*}, |$ui| {$crate::ui!(@items $ui; $($children)*);}); $crate::ui!(@items $ui; $($rest)*); }};
    (@items $ui:ident; scroll($($styles:tt)*) { $($children:tt)* } $($rest:tt)*) => {{ $ui.scroll($crate::style!{$($styles)*}, |$ui| {$crate::ui!(@items $ui; $($children)*);}); $crate::ui!(@items $ui; $($rest)*); }};
    (@items $ui:ident; text($text:literal); $($rest:tt)*) => {{ $ui.text(|| $text.to_string()); $crate::ui!(@items $ui; $($rest)*); }};
    (@items $ui:ident; text($text:literal).style($style:expr); $($rest:tt)*) => {{ $ui.text(|| $text.to_string()).style($style); $crate::ui!(@items $ui; $($rest)*); }};
    (@items $ui:ident; $method:ident($($args:expr),* $(,)?).style($style:expr); $($rest:tt)*) => {{ $ui.$method($($args),*).style($style); $crate::ui!(@items $ui; $($rest)*); }};
    (@items $ui:ident; $method:ident($($args:expr),* $(,)?); $($rest:tt)*) => {{ $ui.$method($($args),*); $crate::ui!(@items $ui; $($rest)*); }};
    (@items $ui:ident; rust { $($rust:tt)* } $($rest:tt)*) => {{ $($rust)* $crate::ui!(@items $ui; $($rest)*); }};
    (@style $($key:ident:$value:expr),*) => {$crate::style!{$($key:$value),*}};
    (@set $style:ident,width,$value:expr) => {$style.width=Some($value as f32)};
    (@set $style:ident,height,$value:expr) => {$style.height=Some($value as f32)};
    (@set $style:ident,$key:ident,$value:expr) => {$style.$key=$value as f32};
}
/// Exports the default `eidos_app_create` entry point. Pass a function that
/// takes no arguments and returns a [`Ui`]. Use [`create_app`] directly for
/// additional named factories in the same library.
#[macro_export]
macro_rules! app {
    ($factory:path) => {
        #[no_mangle]
        pub extern "C" fn eidos_app_create() -> *mut $crate::Ui {
            $crate::create_app($factory)
        }
    };
}
/// Runs the factory in an independent scope and transfers ownership to the
/// caller. Returns a null pointer if construction unwinds.
///
/// Pass each successful result to one owning host, or release it exactly
/// once with [`eidos_ui_destroy`] on the thread that created it.
pub fn create_app(factory: impl FnOnce() -> Ui) -> *mut Ui {
    match catch_unwind(AssertUnwindSafe(|| {
        let scope = Scope::detached();
        let mut ui = scope.run(factory);
        ui.scope = Some(scope);
        Box::into_raw(Box::new(ui))
    })) {
        Ok(app) => app,
        Err(_) => {
            let _ = catch_unwind(AssertUnwindSafe(windows::retire_orphans));
            std::ptr::null_mut()
        }
    }
}
fn boundary(app: *mut Ui, call: impl FnOnce(&Ui) -> Result<(), String>) -> i32 {
    if app.is_null() {
        return 0;
    }
    let ui = unsafe { &*app };
    if ui.owner != thread::current().id() {
        return 0;
    }
    if ui.busy.replace(true) {
        return 0;
    }
    let result = catch_unwind(AssertUnwindSafe(|| {
        let result = call(ui);
        windows::fanout(Some(&ui.inner));
        result
    }));
    ui.busy.set(false);
    match result {
        Ok(Ok(())) => 1,
        Ok(Err(error)) => {
            *ui.error.borrow_mut() = error;
            0
        }
        Err(_) => {
            *ui.error.borrow_mut() = "application callback panicked".into();
            0
        }
    }
}
/// # Safety
/// `app` must be null or a live app from `create_app`, used only on its owning thread.
/// Input/output pointers must address valid buffers; callbacks must not reenter.
/// Returned slices are borrowed until the next mutating call. Destroy an app only once.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_destroy(app: *mut Ui) {
    if app.is_null() {
        return;
    }
    let ui = &*app;
    if ui.owner == thread::current().id() && !ui.busy.get() {
        let _ = catch_unwind(AssertUnwindSafe(|| drop(Box::from_raw(app))));
    }
}
/// # Safety
/// `app` must be null or a live app from `create_app`, used only on its owning thread.
/// Input/output pointers must address valid buffers; callbacks must not reenter.
/// Returned slices are borrowed until the next mutating call. Destroy an app only once.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_title(app: *mut Ui) -> Bytes {
    if app.is_null() {
        Bytes::default()
    } else {
        Bytes::of(&(*app).title)
    }
}
/// # Safety
/// `app` must be null or a live app from `create_app`, used only on its owning thread.
/// Input/output pointers must address valid buffers; callbacks must not reenter.
/// Returned slices are borrowed until the next mutating call. Destroy an app only once.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_identifier(app: *mut Ui) -> Bytes {
    if app.is_null() {
        Bytes::default()
    } else {
        Bytes::of(&(*app).identifier)
    }
}
/// # Safety
/// `app` must be null or a live app from `create_app`, used only on its owning thread.
/// Input/output pointers must address valid buffers; callbacks must not reenter.
/// Returned slices are borrowed until the next mutating call. Destroy an app only once.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_initial_size(app: *mut Ui) -> UiSize {
    if app.is_null() {
        UiSize::default()
    } else {
        (*app).size
    }
}
/// # Safety
/// `app` must be null or a live app from `create_app`, used only on its owning thread.
/// Input/output pointers must address valid buffers; callbacks must not reenter.
/// Returned slices are borrowed until the next mutating call. Destroy an app only once.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_last_error(app: *mut Ui) -> Bytes {
    if app.is_null() {
        Bytes::of("application construction failed")
    } else {
        Bytes::of(&(*app).error.borrow())
    }
}
/// # Safety
/// `app` must be null or a live app from `create_app`, used only on its owning thread.
/// Input/output pointers must address valid buffers; callbacks must not reenter.
/// Returned slices are borrowed until the next mutating call. Destroy an app only once.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_updates(app: *mut Ui, out: *mut Commands) -> i32 {
    boundary(app, |ui| {
        if out.is_null() {
            return Err("null command output".into());
        }
        let mut inner = ui.inner.borrow_mut();
        focus::flush_selection(&mut inner);
        inner.flush_scroll_targets();
        inner.outgoing = std::mem::take(&mut inner.pending);
        inner.native_notified = false;
        windows::dispatched(&inner.outgoing);
        menus::dispatched(&inner.menus, &inner.outgoing);
        interactions::dispatched(&inner.interactions, &inner.outgoing);
        inner.layout_awaiting_updates = false;
        inner.commands = inner.outgoing.iter().map(OwnedCommand::view).collect();
        *out = Commands {
            data: inner.commands.as_ptr(),
            len: inner.commands.len(),
        };
        Ok(())
    })
}
/// Synchronously asks a mounted input whether to consume plain Tab.
///
/// # Safety
/// Use a live app on its owning thread and a writable byte for `handled`.
/// Callbacks must not reenter the host boundary.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_plain_tab(app: *mut Ui, id: u32, handled: *mut u8) -> i32 {
    if handled.is_null() {
        return 0;
    }
    *handled = 0;
    boundary(app, |ui| {
        let action = {
            let inner = ui.inner.borrow();
            if inner.dispatcher.is_closing()
                || inner.focus.composing.contains(&id)
                || !interactions::enabled(&inner, id)
            {
                return Ok(());
            }
            let Some(ControlBinding::Input { plain_tab, .. }) = &inner.nodes[&id].binding else {
                return Ok(());
            };
            plain_tab.clone()
        };
        if let Some(action) = action {
            *handled = u8::from(action.borrow_mut()());
        }
        Ok(())
    })
}

/// # Safety
/// `app` must be null or a live app from `create_app`, used only on its owning thread.
/// Input/output pointers must address valid buffers; callbacks must not reenter.
/// Returned slices are borrowed until the next mutating call. Destroy an app only once.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_event(
    app: *mut Ui,
    id: u32,
    kind: u32,
    text: Bytes,
    checked: u8,
) -> i32 {
    boundary(app, |ui| {
        if matches!(kind, 5 | 6) {
            return overlay::event(ui, id, kind, text, checked);
        }
        if ui.inner.borrow().blocked(id) || ui.inner.borrow().dispatcher.is_closing() {
            return Ok(());
        }
        if kind == 13 {
            return focus::hover(ui, id, text, checked);
        }
        if kind == 12 {
            if text.len != 0 || checked != 0 {
                return Err("invalid middle click payload".into());
            }
            let action = {
                let inner = ui.inner.borrow();
                if !interactions::enabled(&inner, id) {
                    return Ok(());
                }
                inner.nodes[&id].middle_click.clone()
            };
            if let Some(action) = action {
                action.borrow_mut()();
            }
            return Ok(());
        }
        if kind == 14 {
            return composition::event(ui, id, text, checked);
        }
        if matches!(kind, 8..=11) {
            return suggestions::event(ui, id, kind, text, checked);
        }
        if kind == 7 {
            return advanced::key_event(ui, id, text, checked);
        }
        if kind == 4 {
            return button::update(ui, id, text, checked);
        }
        let handler = {
            let inner = ui.inner.borrow();
            let node = inner.nodes.get(&id).ok_or("event for removed node")?;
            let mut ancestor = Some(id);
            while let Some(id) = ancestor {
                let node = &inner.nodes[&id];
                if node.appearance.mask & (1 << 7) != 0 && node.appearance.enabled == 0 {
                    return Err("control is disabled".into());
                }
                ancestor = node.parent;
            }
            node.binding.clone().ok_or("control has no event handler")?
        };
        match (handler, kind) {
            (ControlBinding::Click(clicked, _), 0) => clicked.borrow_mut()(),
            (ControlBinding::Number(binding), 3) if text.len == 0 && checked <= 15 => {
                (binding.commit)();
                let submit = binding.submit.borrow().clone();
                if let Some(action) = submit {
                    action.borrow_mut()(SubmitModifiers::decode(checked));
                }
            }
            (binding @ (ControlBinding::Input { .. } | ControlBinding::Number(_)), 1) => {
                if text.len > 0 && text.data.is_null() {
                    return Err("null text input".into());
                }
                let bytes = if text.len == 0 {
                    &[]
                } else {
                    std::slice::from_raw_parts(text.data, text.len)
                };
                if bytes.contains(&0) {
                    return Err("input cannot contain NUL".into());
                }
                let text = std::str::from_utf8(bytes).map_err(|_| "input is not UTF-8")?;
                match binding {
                    ControlBinding::Number(binding) => (binding.edit)(text),
                    ControlBinding::Input {
                        value,
                        groups,
                        committed,
                        ..
                    } => {
                        if !otp::accepts(groups, bytes) {
                            return Err("invalid OTP edit".into());
                        }
                        if checked > 2 {
                            return Err("invalid edit phase".into());
                        }
                        let observed = {
                            let mut inner = ui.inner.borrow_mut();
                            let observed = inner.composition.get(&id).cloned();
                            if checked == 1 {
                                inner.focus.composing.insert(id);
                                inner.focus.selection = None;
                            } else if !inner.focus.composing.remove(&id)
                                && checked == 2
                                && observed.is_some()
                            {
                                return Ok(());
                            }
                            observed
                        };
                        let publish = || -> Result<(), String> {
                            if let Some(state) = &observed {
                                state.set(checked == 1);
                            }
                            if let Some(observer) = committed {
                                let notify = {
                                    let mut edit = observer.borrow_mut();
                                    if checked == 1 {
                                        edit.before.get_or_insert_with(|| value.get());
                                        false
                                    } else if let Some(before) = edit.before.take() {
                                        before != text
                                    } else if checked == 2 {
                                        return Ok(());
                                    } else {
                                        value.with(|old| old != text)
                                    }
                                };
                                value.set(text.into());
                                if notify && ui.inner.borrow().nodes.contains_key(&id) {
                                    let deferred = ui.inner.borrow().nodes[&id].text != text;
                                    (observer.borrow_mut().callback)(text.to_owned());
                                    // A deferred binding can normalize back to the cached value.
                                    // Only the native editor still contains the rejected edit.
                                    if deferred && value.with(|final_text| final_text != text) {
                                        let mut inner = ui.inner.borrow_mut();
                                        if let Some(node) = inner.nodes.get(&id) {
                                            let kind = node.kind;
                                            if value.with(|final_text| *final_text == node.text) {
                                                inner.send_text(id, kind, value.get());
                                            }
                                        }
                                    }
                                }
                            } else if checked != 2 || observed.is_some() {
                                value.set(text.into());
                            }
                            Ok(())
                        };
                        if observed.is_some() {
                            batch(publish)?;
                        } else {
                            publish()?;
                        }
                    }
                    _ => unreachable!(),
                }
            }
            (ControlBinding::Toggle(edited), 2) if checked <= 1 => {
                edited.borrow_mut()(checked != 0)
            }
            (
                ControlBinding::Input {
                    submit: Some((submit, _)),
                    committed,
                    suggestions,
                    ..
                },
                3,
            ) if text.len == 0 && checked <= 15 => {
                if committed.is_some_and(|edit| edit.borrow().before.is_some())
                    || ((suggestions.is_some() || ui.inner.borrow().composition.contains_key(&id))
                        && ui.inner.borrow().focus.composing.contains(&id))
                {
                    return Ok(());
                }
                submit.borrow_mut()(SubmitModifiers::decode(checked))
            }
            _ => return Err("invalid event for control".into()),
        };
        Ok(())
    })
}
/// # Safety
/// `app` must be null or a live app from `create_app`, used only on its owning thread.
/// Input/output pointers must address valid buffers; callbacks must not reenter.
/// Returned slices are borrowed until the next mutating call. Destroy an app only once.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_invalidate_measurements(app: *mut Ui) -> i32 {
    boundary(app, |ui| {
        let mut inner = ui.inner.borrow_mut();
        let nodes: Vec<_> = inner.nodes.values().map(|n| n.layout).collect();
        for node in nodes {
            inner.tree.mark_dirty(node).unwrap();
        }
        Ok(())
    })
}
/// Reserve horizontal space for a vertical scrollbar in an ordinary [Ui::scroll].
/// Pass zero when the scrollbar overlays the content or is absent.
///
/// # Safety
/// Use a live app on its owning thread outside layout and borrowed batches.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_set_scrollbar_width(app: *mut Ui, id: u32, width: f32) -> i32 {
    boundary(app, |ui| {
        if !width.is_finite() || width < 0. {
            return Err("invalid scrollbar width".into());
        }
        let mut inner = ui.inner.borrow_mut();
        let layout = inner
            .nodes
            .get(&id)
            .filter(|node| node.kind == 6)
            .ok_or("scrollbar width requires a mounted scroll view")?
            .layout;
        let current = inner.tree.style(layout).map_err(|e| e.to_string())?;
        if current.scrollbar_width != width {
            let mut style = current.clone();
            style.scrollbar_width = width;
            inner
                .tree
                .set_style(layout, style)
                .map_err(|e| e.to_string())?;
        }
        Ok(())
    })
}
/// # Safety
/// `app` must be null or a live app from `create_app`, used only on its owning thread.
/// Input/output pointers must address valid buffers; callbacks must not reenter.
/// Returned slices are borrowed until the next mutating call. Destroy an app only once.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_layout(
    app: *mut Ui,
    width: f32,
    height: f32,
    measure: Option<Measure>,
    context: *mut c_void,
    out: *mut Frames,
) -> i32 {
    layout_root(app, width, RootHeight::Fixed(height), measure, context, out)
}

/// # Safety
/// Same requirements as [eidos_ui_layout]. `preferred` must point to writable storage.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_layout_intrinsic(
    app: *mut Ui,
    width: f32,
    measure: Option<Measure>,
    context: *mut c_void,
    out: *mut Frames,
    preferred: *mut UiSize,
) -> i32 {
    layout_root(
        app,
        width,
        RootHeight::Intrinsic(preferred),
        measure,
        context,
        out,
    )
}

#[derive(Clone, Copy)]
enum RootHeight {
    Fixed(f32),
    Intrinsic(*mut UiSize),
}

unsafe fn layout_root(
    app: *mut Ui,
    width: f32,
    mode: RootHeight,
    measure: Option<Measure>,
    context: *mut c_void,
    out: *mut Frames,
) -> i32 {
    boundary(app, |ui| {
        let (height, dimension, space) = match mode {
            RootHeight::Fixed(h) => (h, Dimension::length(h), AvailableSpace::Definite(h)),
            RootHeight::Intrinsic(preferred) => {
                if preferred.is_null() {
                    return Err("missing preferred size output".into());
                }
                (0., Dimension::auto(), AvailableSpace::MaxContent)
            }
        };
        if out.is_null() || !width.is_finite() || !height.is_finite() || width < 0. || height < 0. {
            return Err("invalid layout arguments".into());
        }
        let viewport = ui.inner.borrow().viewport.clone();
        let available = Viewport { width, height };
        let viewport_changed = viewport.get() != available;
        viewport.set(available);
        let mut inner = ui.inner.borrow_mut();
        // Native measurement must see viewport-driven creations and property updates first.
        inner.layout_awaiting_updates |= viewport_changed
            && inner
                .pending
                .iter()
                .any(|c| c.op <= 8 || matches!(c.op, 46 | 49));
        if inner.layout_awaiting_updates {
            if let RootHeight::Intrinsic(preferred) = mode {
                *preferred = UiSize { width, height: -1. };
            }
            inner.frames.clear();
            *out = Frames {
                data: inner.frames.as_ptr(),
                len: 0,
            };
            return Ok(());
        }
        let root = inner.nodes[&0].layout;
        let mut style = inner.tree.style(root).unwrap().clone();
        let size = Size {
            width: Dimension::length(width),
            height: dimension,
        };
        if style.size != size {
            style.size = size;
            inner.tree.set_style(root, style).unwrap();
        }
        if !inner.tree.dirty(root).map_err(|error| error.to_string())? {
            if let RootHeight::Intrinsic(preferred) = mode {
                *preferred = UiSize {
                    width,
                    height: inner.previous[&0].height,
                };
            }
            inner.frames.clear();
            *out = Frames {
                data: inner.frames.as_ptr(),
                len: 0,
            };
            return Ok(());
        }
        let canvas_sizes: BTreeMap<_, _> = inner
            .nodes
            .iter()
            .filter_map(|(&id, n)| {
                n.canvas.as_ref().map(|c| {
                    (
                        id,
                        UiSize {
                            width: c.drawing.view().width,
                            height: c.drawing.view().height,
                        },
                    )
                })
            })
            .collect();
        let invalid_measurement = Cell::new(false);
        let state = &mut *inner;
        state
            .tree
            .compute_layout_with_measure(
                root,
                Size {
                    width: AvailableSpace::Definite(width),
                    height: space,
                },
                |known, available, _, id, style| {
                    let constraint = |known: Option<f32>, space: AvailableSpace| {
                        known.unwrap_or(match space {
                            AvailableSpace::Definite(v) => v,
                            AvailableSpace::MinContent => 0.,
                            _ => -1.,
                        })
                    };
                    let measured = match (measure, id) {
                        (Some(callback), Some(node))
                            if matches!(
                                node.1,
                                2..=5
                                    | 9
                                    | SWITCH
                                    | SECURE_INPUT
                                    | OTP_INPUT
                                    | OTP_DISPLAY
                                    | SEARCH_FIELD
                                    | NUMBER_FIELD
                                    | RADIO_MARK
                                    | CHECK_MARK
                                    | BADGE
                            ) =>
                        {
                            // A trimmed line can occupy less than its cap. Measure the
                            // content box before Taffy allocates the intrinsic track.
                            let mut width = constraint(known.width, available.width);
                            if node.1 == 2
                                && known.width.is_none()
                                && available.width == AvailableSpace::MaxContent
                                && style.size.width.is_auto()
                            {
                                if let Some(cap) = style.max_size.width.into_option() {
                                    if state.nodes[&node.0].appearance.mask & (1 << 24) != 0 {
                                        let padding = style.padding.left.into_raw().value()
                                            + style.padding.right.into_raw().value();
                                        width = (cap - padding).max(0.);
                                    }
                                }
                            }
                            callback(
                                context,
                                node.0,
                                width,
                                constraint(known.height, available.height),
                            )
                        }
                        (_, Some(node)) if node.1 == 8 => {
                            canvas_sizes.get(&node.0).copied().unwrap_or_default()
                        }
                        _ => UiSize::default(),
                    };
                    if !measured.width.is_finite()
                        || !measured.height.is_finite()
                        || measured.width < 0.
                        || measured.height < 0.
                    {
                        invalid_measurement.set(true);
                    }
                    Size {
                        width: known.width.unwrap_or(if measured.width.is_finite() {
                            measured.width.max(0.)
                        } else {
                            0.
                        }),
                        height: known.height.unwrap_or(if measured.height.is_finite() {
                            measured.height.max(0.)
                        } else {
                            0.
                        }),
                    }
                },
            )
            .map_err(|e| e.to_string())?;
        if invalid_measurement.get() {
            let layouts: Vec<_> = inner.nodes.values().map(|node| node.layout).collect();
            for layout in layouts {
                inner.tree.mark_dirty(layout).unwrap();
            }
            return Err("native measurement must be finite and nonnegative".into());
        }
        let mut absolute = BTreeMap::<u32, Frame>::new();
        let mut changed = Vec::new();
        let mut hidden = BTreeSet::new();
        for (&id, node) in &inner.nodes {
            if node.hidden || node.parent.is_some_and(|id| hidden.contains(&id)) {
                hidden.insert(id);
                if let Some(frame) = inner.previous.get(&id) {
                    absolute.insert(id, *frame);
                }
                continue;
            }
            let layout = inner.tree.layout(node.layout).unwrap();
            let parent = node
                .parent
                .and_then(|id| absolute.get(&id))
                .copied()
                .unwrap_or_default();
            let mut frame = Frame {
                id,
                x: parent.x + layout.location.x,
                y: parent.y + layout.location.y,
                width: layout.size.width,
                height: layout.size.height,
            };
            if let Some(overlay) = inner.overlays.get(&id) {
                overlay.place(parent, &absolute, &mut frame);
            }
            if let Some(anchor) = inner.anchors.get(&id) {
                anchor.place(parent, &absolute, &mut frame);
            }
            if ![frame.x, frame.y, frame.width, frame.height]
                .iter()
                .all(|v| v.is_finite())
                || frame.width < 0.
                || frame.height < 0.
            {
                return Err("layout produced invalid geometry".into());
            }
            if inner.previous.get(&id) != Some(&frame) {
                changed.push(frame);
            }
            absolute.insert(id, frame);
        }
        let virtual_drivers: Vec<_> = inner
            .nodes
            .values()
            .filter_map(|n| n.virtual_state.clone())
            .collect();
        let virtual_frames = if virtual_drivers.is_empty() {
            None
        } else {
            Some(absolute.clone())
        };
        if let RootHeight::Intrinsic(preferred) = mode {
            *preferred = UiSize {
                width,
                height: absolute[&0].height,
            };
        }
        let resized: Vec<_> = inner
            .split_sizes
            .iter()
            .filter_map(|(id, (limit, compact))| {
                let width = absolute.get(id)?.width;
                let next = width < *limit;
                (!hidden.contains(id) && compact.get() != next).then(|| (compact.clone(), next))
            })
            .collect();
        inner.previous = absolute;
        inner.frames = changed;
        *out = Frames {
            data: inner.frames.as_ptr(),
            len: inner.frames.len(),
        };
        drop(inner);
        if !resized.is_empty() {
            batch(|| {
                for (compact, next) in resized {
                    compact.set(next)
                }
            });
        }
        if let Some(frames) = virtual_frames {
            for driver in virtual_drivers {
                driver.measured(&frames);
            }
        }
        Ok(())
    })
}

/// Builds a [`Style`] from named fields. Only platform-specific capabilities
/// take a prefix. Shared fields use the same name on every platform.
///
/// ```compile_fail
/// let invalid = eidos::style! { macos::background: 0xffffffffu32 };
/// ```
#[macro_export]
macro_rules! style {
    () => { $crate::Style::default() };
    (@fields $style:ident;) => {};
    (@fields $style:ident; apple::glass: $value:expr $(, $($rest:tt)*)?) => {{ $style.apple_glass=$value; $crate::style!(@fields $style; $($($rest)*)?); }};
    (@fields $style:ident; android::elevation: $value:expr $(, $($rest:tt)*)?) => {{ $style.android_elevation=Some($value as f32); $crate::style!(@fields $style; $($($rest)*)?); }};
    (@fields $style:ident; macos::bezel_style: $value:expr $(, $($rest:tt)*)?) => {{ $style.macos_bezel_style=Some($value); $crate::style!(@fields $style; $($($rest)*)?); }};
    (@fields $style:ident; $platform:ident :: $field:ident: $value:expr $(, $($rest:tt)*)?) => { compile_error!("prefixes are only supported for apple::glass, android::elevation and macos::bezel_style; shared properties are unprefixed") };
    (@fields $style:ident; $field:ident: $value:expr $(, $($rest:tt)*)?) => {{ $crate::style!(@assign $style,$field,$value); $crate::style!(@fields $style; $($($rest)*)?); }};
    (@assign $style:ident,background,$value:expr) => {$style.background=Some($crate::Color::from($value))};
    (@assign $style:ident,hover_background,$value:expr) => {$style.hover_background=Some($crate::Color::from($value))};
    (@assign $style:ident,button_variant,$value:expr) => {$style.button_variant=$value};
    (@assign $style:ident,button_leading,$value:expr) => {$style.button_leading=$value};
    (@assign $style:ident,button_trailing,$value:expr) => {$style.button_trailing=$value};
    (@assign $style:ident,tabular_digits,$value:expr) => {$style.tabular_digits=$value};
    (@assign $style:ident,secondary_text,$value:expr) => {$style.secondary_text=$value};
    (@assign $style:ident,windows_inner_border_background,$value:expr) => {$style.windows_inner_border_background=$value};
    (@assign $style:ident,apple_preserve_disabled_content,$value:expr) => {$style.apple_preserve_disabled_content=$value};
    (@assign $style:ident,macos_label_foreground,$value:expr) => {$style.macos_label_foreground=$value};
    (@assign $style:ident,macos_inherit_selection_foreground,$value:expr) => {$style.macos_inherit_selection_foreground=$value};
    (@assign $style:ident,macos_select_all_on_submit,$value:expr) => {$style.macos_select_all_on_submit=$value};
    (@assign $style:ident,inset_free_text,$value:expr) => {$style.inset_free_text=$value};
    (@assign $style:ident,middle_ellipsis,$value:expr) => {$style.middle_ellipsis=$value};
    (@assign $style:ident,character_ellipsis,$value:expr) => {$style.character_ellipsis=$value};
    (@assign $style:ident,placeholder_color,$value:expr) => {$style.placeholder_color=Some($crate::Color::from($value))};
    (@assign $style:ident,secondary_placeholder,$value:expr) => {$style.secondary_placeholder=$value};
    (@assign $style:ident,focus_border,$value:expr) => {$style.focus_border=$value};
    (@assign $style:ident,error_text,$value:expr) => {$style.error_text=$value};
    (@assign $style:ident,foreground,$value:expr) => {$style.foreground=Some($crate::Color::from($value))};
    (@assign $style:ident,border_color,$value:expr) => {$style.border_color=Some($crate::Color::from($value))};
    (@assign $style:ident,enabled,$value:expr) => {$style.enabled=Some($value)};
    (@assign $style:ident,min_width,$value:expr) => {$style.min_width=Some($value as f32)};
    (@assign $style:ident,min_height,$value:expr) => {$style.min_height=Some($value as f32)};
    (@assign $style:ident,max_width,$value:expr) => {$style.max_width=Some($value as f32)};
    (@assign $style:ident,max_height,$value:expr) => {$style.max_height=Some($value as f32)};
    (@assign $style:ident,gap_x,$value:expr) => {$style.gap_x=Some($value as f32)};
    (@assign $style:ident,gap_y,$value:expr) => {$style.gap_y=Some($value as f32)};
    (@assign $style:ident,padding_x,$value:expr) => {$style.padding_x=Some($value as f32)};
    (@assign $style:ident,padding_y,$value:expr) => {$style.padding_y=Some($value as f32)};
    (@assign $style:ident,left,$value:expr) => {$style.left=Some($value as f32)};
    (@assign $style:ident,right,$value:expr) => {$style.right=Some($value as f32)};
    (@assign $style:ident,top,$value:expr) => {$style.top=Some($value as f32)};
    (@assign $style:ident,bottom,$value:expr) => {$style.bottom=Some($value as f32)};
    (@assign $style:ident,align,$value:expr) => {$style.align=Some($value)};
    (@assign $style:ident,align_self,$value:expr) => {$style.align_self=Some($value)};
    (@assign $style:ident,justify,$value:expr) => {$style.justify=Some($value)};
    (@assign $style:ident,justify_items,$value:expr) => {$style.justify_items=Some($value)};
    (@assign $style:ident,justify_self,$value:expr) => {$style.justify_self=Some($value)};
    (@assign $style:ident,align_content,$value:expr) => {$style.align_content=Some($value)};
    (@assign $style:ident,wrap,$value:expr) => {$style.wrap=$value};
    (@assign $style:ident,position,$value:expr) => {$style.position=$value};
    (@assign $style:ident,grid_columns,$value:expr) => {$style.grid_columns=$value};
    (@assign $style:ident,grid_rows,$value:expr) => {$style.grid_rows=$value};
    (@assign $style:ident,grid_auto_column,$value:expr) => {$style.grid_auto_column=$value};
    (@assign $style:ident,grid_auto_row,$value:expr) => {$style.grid_auto_row=$value};
    (@assign $style:ident,grid_flow,$value:expr) => {$style.grid_flow=$value};
    (@assign $style:ident,grid_column,$value:expr) => {$style.grid_column=$value};
    (@assign $style:ident,grid_row,$value:expr) => {$style.grid_row=$value};
    (@assign $style:ident,width,$value:expr) => {$style.width=Some($value as f32)};
    (@assign $style:ident,height,$value:expr) => {$style.height=Some($value as f32)};
    (@assign $style:ident,font_size,$value:expr) => {$style.font_size=Some($value as f32)};
    (@assign $style:ident,font_family,$value:expr) => {$style.font_family=Some(($value).into())};
    (@assign $style:ident,font_weight,$value:expr) => {$style.font_weight=Some($value)};
    (@assign $style:ident,font_italic,$value:expr) => {$style.font_italic=Some($value)};
    (@assign $style:ident,font,$value:expr) => {$style.set_font($value)};
    (@assign $style:ident,border_width,$value:expr) => {$style.border_width=Some($value as f32)};
    (@assign $style:ident,radius,$value:expr) => {$style.radius=Some($value as f32)};
    (@assign $style:ident,opacity,$value:expr) => {$style.opacity=Some($value as f32)};
    (@assign $style:ident,$field:ident,$value:expr) => {$style.$field=$value as f32};
    ($($items:tt)*) => {{ let mut style=$crate::Style::default(); $crate::style!(@fields style; $($items)*); style }};

}

#[cfg(test)]
mod tests {
    use super::*;
    fn commands(ui: &mut Ui) -> Vec<(u32, u32, String)> {
        let mut out = Commands::default();
        assert_eq!(unsafe { eidos_ui_updates(ui, &mut out) }, 1);
        unsafe { std::slice::from_raw_parts(out.data, out.len) }
            .iter()
            .map(|command| {
                (
                    command.op,
                    command.id,
                    unsafe {
                        std::str::from_utf8(std::slice::from_raw_parts(
                            command.text.data,
                            command.text.len,
                        ))
                    }
                    .unwrap()
                    .to_owned(),
                )
            })
            .collect()
    }
    #[test]
    fn conditional_container_style_fills_and_resizes_without_changing_defaults() {
        unsafe extern "C" fn measure(_: *mut c_void, _: u32, _: f32, _: f32) -> UiSize {
            UiSize {
                width: 80.,
                height: 20.,
            }
        }
        for fill in [false, true] {
            let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
            ui.show_when(
                || true,
                move |ui| {
                    if fill {
                        ui.style(|| style! {grow:1});
                    }
                    ui.text(|| "Native measured content".into())
                        .style(|| style! {grow:1});
                },
            )
            .style(|| style! {grow:1});
            let id = ui.inspect().iter().find(|n| n.kind == 2).unwrap().id;
            commands(&mut ui);
            for height in [300., 500.] {
                let mut frames = Frames::default();
                assert_eq!(
                    unsafe {
                        eidos_ui_layout(
                            &mut ui,
                            400.,
                            height,
                            Some(measure),
                            std::ptr::null_mut(),
                            &mut frames,
                        )
                    },
                    1
                );
                let frames = unsafe { std::slice::from_raw_parts(frames.data, frames.len) };
                if let Some(frame) = frames.iter().find(|f| f.id == id) {
                    assert_eq!(frame.height, if fill { height } else { 20. });
                } else {
                    assert!(!fill, "growing content needs a resized frame");
                }
            }
        }
    }

    #[test]
    fn app_scope_cleanup_precedes_native_node_handler_release() {
        struct Marker(Rc<RefCell<Vec<&'static str>>>);
        impl Drop for Marker {
            fn drop(&mut self) {
                self.0.borrow_mut().push("handler");
            }
        }
        let order = Rc::new(RefCell::new(Vec::new()));
        let log = order.clone();
        let app = create_app(move || {
            let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
            let marker = Marker(log.clone());
            ui.button("Retained handler", move || {
                let _ = &marker;
            });
            on_cleanup(move || log.borrow_mut().push("scope"));
            ui
        });
        assert!(!app.is_null());
        unsafe {
            eidos_ui_destroy(app);
        }
        assert_eq!(*order.borrow(), ["scope", "handler"]);
    }
    #[test]
    fn panicking_app_cleanup_still_releases_native_handlers() {
        let probe = Rc::new(RefCell::new(Weak::<()>::new()));
        let output = probe.clone();
        let app = create_app(move || {
            let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
            let model = Rc::new(());
            *output.borrow_mut() = Rc::downgrade(&model);
            ui.button("Retained", move || {
                let _ = &model;
            });
            on_cleanup(|| panic!("cleanup failure"));
            ui
        });
        assert!(probe.borrow().upgrade().is_some());
        unsafe {
            eidos_ui_destroy(app);
        }
        assert!(probe.borrow().upgrade().is_none());
    }
    #[test]
    fn switch_edits_update_the_signal_without_echoing_snapshots() {
        let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
        let value = signal(false);
        let incoming = value.clone();
        ui.on_snapshot(move |bytes| {
            incoming.set(bytes == [1]);
            Ok(())
        });
        let observed = value.clone();
        let intents = ui.host_intents();
        let switch = ui.switch_with_action("Alerts", value.clone(), move |checked| {
            assert_eq!(observed.get(), checked);
            intents.send([checked as u8]);
        });
        let toggle = ui.toggle("Visible", value.clone());
        let nodes = ui.inspect();
        let n = nodes.iter().find(|n| n.id == switch.id).unwrap();
        assert_eq!(n.kind, SWITCH);
        assert_eq!(n.label, "Alerts");
        assert!(n.text.is_empty());
        assert_eq!(
            nodes.iter().find(|n| n.id == toggle.id).unwrap().text,
            "Visible"
        );
        assert!(!commands(&mut ui).iter().any(|c| c.0 == 30));
        assert_eq!(unsafe { eidos_ui_snapshot(&mut ui, Bytes::of("\x01")) }, 1);
        assert!(value.get());
        let updates = commands(&mut ui);
        assert_eq!(updates.iter().filter(|c| c.0 == 3).count(), 2);
        assert!(!updates.iter().any(|c| c.0 == 30));
        for _ in 0..2 {
            assert_eq!(
                unsafe { eidos_ui_event(&mut ui, switch.id, 2, Bytes::default(), 0) },
                1
            );
        }
        assert!(!value.get());
        assert_eq!(
            commands(&mut ui)
                .iter()
                .filter(|c| c.0 == 30 && c.2 == "\0")
                .count(),
            1
        );
        switch.style(|| style! { enabled: false });
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, switch.id, 2, Bytes::default(), 1) },
            0
        );
        assert!(!value.get());
    }

    #[test]
    fn submit_reads_current_input_and_secure_inspection_is_redacted() {
        for secure in [false, true] {
            let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
            let value = signal(String::from("initial"));
            let field = if secure {
                ui.secure_input("Code", value.clone())
            } else {
                ui.input("Code", value.clone())
            };
            let snapshot = || ui.inspect().into_iter().find(|n| n.id == field.id).unwrap();
            assert_eq!(snapshot().text, if secure { "" } else { "initial" });
            assert_eq!(snapshot().label, "Code");
            if secure {
                assert!(matches!(
                    field.drag_source(|| DragData::Text("sample".into())),
                    Err(TransferError::Unsupported)
                ));
            }
            let submit =
                |ui: &mut Ui| unsafe { eidos_ui_event(ui, field.id, 3, Bytes::default(), 0) };
            assert_eq!(submit(&mut ui), 0);
            field.on_submit(|| panic!("replaced callback"));
            let read = value.clone();
            field.on_submit(move || {
                assert!(read.get() == "edited");
                read.set(String::new());
            });
            assert_eq!(commands(&mut ui).iter().filter(|c| c.0 == 31).count(), 1);
            assert_eq!(
                unsafe { eidos_ui_event(&mut ui, field.id, 1, Bytes::of("edited"), 0) },
                1
            );
            assert!(value.get() == "edited");
            if secure {
                assert!(!format!("{:?}", ui.inspect()).contains("edited"));
            }
            assert_eq!(
                unsafe { eidos_ui_event(&mut ui, field.id, 3, Bytes::of("extra"), 0) },
                0
            );
            assert_eq!(submit(&mut ui), 1);
            assert!(value.get().is_empty());
            field.style(|| style! { enabled: false });
            assert_eq!(submit(&mut ui), 0);
        }
    }

    #[test]
    fn normalized_commits_restore_the_native_editor_even_when_the_model_is_unchanged() {
        for search in [false, true] {
            for observe in [false, true] {
                let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
                let value = signal(String::from("🌏"));
                let field = if search {
                    ui.search_field("Search", value.clone())
                } else {
                    ui.input("Name", value.clone())
                };
                let _composition = observe.then(|| field.is_composing());
                let normalized = value.clone();
                field.on_committed_edit(move |text| {
                    normalized.set(text.trim_end_matches('x').to_owned());
                });
                commands(&mut ui);
                batch(|| unsafe {
                    assert_eq!(eidos_ui_event(&mut ui, field.id, 1, Bytes::of("🌏x"), 0), 1);
                });
                assert_eq!(value.get(), "🌏");
                assert_eq!(commands(&mut ui), [(2, field.id, "🌏".to_owned())]);
                unsafe {
                    assert_eq!(eidos_ui_event(&mut ui, field.id, 1, Bytes::of("🌏x"), 1), 1);
                }
                assert_eq!(value.get(), "🌏x");
                commands(&mut ui);
                unsafe {
                    assert_eq!(eidos_ui_event(&mut ui, field.id, 1, Bytes::of("🌏x"), 2), 1);
                }
                assert_eq!(commands(&mut ui), [(2, field.id, "🌏".to_owned())]);
                unsafe {
                    assert_eq!(eidos_ui_event(&mut ui, field.id, 1, Bytes::of("🌏x"), 2), 1);
                }
                assert!(commands(&mut ui).is_empty());
            }
        }
    }

    #[test]
    fn committed_edits_separate_preedit_from_submit_and_snapshots() {
        for search in [false, true] {
            let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
            let value = signal(String::new());
            let field = if search {
                ui.search_field("Search", value.clone())
            } else {
                ui.input("Search", value.clone())
            };
            let commits = Rc::new(RefCell::new(Vec::new()));
            let edits = commits.clone();
            field.on_committed_edit(move |text| edits.borrow_mut().push(text));
            let submissions = Rc::new(RefCell::new(Vec::new()));
            let log = submissions.clone();
            field.on_submit(|| panic!("stale submit"));
            field.on_submit_with_modifiers(move |m| log.borrow_mut().push(m));
            let mut edit = |text: &str, phase| unsafe {
                assert_eq!(
                    eidos_ui_event(&mut ui, field.id, 1, Bytes::of(text), phase),
                    1
                );
            };
            edit("ni", 1);
            edit("に", 1);
            assert_eq!(value.get(), "に");
            value.set("external".into());
            assert!(commits.borrow().is_empty());
            edit("日本", 0);
            edit("日本", 2);
            edit("中文", 1);
            edit("中文", 2);
            edit("中文", 0);
            edit("new", 1);
            edit("中文", 0);
            edit("", 0);
            assert_eq!(&*commits.borrow(), &["日本", "中文", ""]);
            for bits in [0, 1, 14] {
                assert_eq!(
                    unsafe { eidos_ui_event(&mut ui, field.id, 3, Bytes::default(), bits) },
                    1
                );
            }
            assert_eq!(
                &*submissions.borrow(),
                &[
                    SubmitModifiers::default(),
                    SubmitModifiers {
                        shift: true,
                        ..Default::default()
                    },
                    SubmitModifiers {
                        control: true,
                        alt: true,
                        command: true,
                        shift: false
                    }
                ]
            );
            assert_eq!(
                unsafe { eidos_ui_event(&mut ui, field.id, 3, Bytes::default(), 16) },
                0
            );
            assert_eq!(unsafe { dispatch::eidos_ui_lifecycle(&mut ui, 5) }, 1);
            unsafe {
                eidos_ui_event(&mut ui, field.id, 1, Bytes::of("late"), 0);
            }
            assert_eq!(commits.borrow().len(), 3);
        }
    }

    #[test]
    fn ordinary_submit_once_replaces_and_resets_repeat_policy() {
        let mut ui = Ui::new("Test", "dev.eidos.test", 340., 200.);
        let field = ui.input("Title", signal(String::new()));
        field.on_submit_with_modifiers(|_| panic!("replaced"));
        field.on_submit_once_with_modifiers(|_| panic!("replaced"));
        let called = signal(false);
        let capture = called.clone();
        field.on_submit_once_with_modifiers(move |m| {
            assert!(m.alt && !m.shift && !m.control && !m.command);
            capture.set(true);
        });
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, field.id, 3, Bytes::default(), 4) },
            1
        );
        assert!(called.get());
        field.on_submit_with_modifiers(|_| {});
        field.on_submit(|| {});
        let modes: Vec<_> = ui
            .inner
            .borrow()
            .pending
            .iter()
            .filter(|c| c.op == 31)
            .map(|c| c.index)
            .collect();
        if cfg!(any(target_os = "macos", windows)) {
            assert_eq!(modes, [1, 3, 1, 0]);
        } else {
            assert_eq!(modes, [1, 0]);
        }
    }

    #[test]
    fn middle_click_is_separate_and_requires_a_live_enabled_button() {
        let mut ui = Ui::new("Test", "dev.eidos.test", 340., 200.);
        let primary = signal(0);
        let middle = signal(0);
        let visible = signal(true);
        let enabled = signal(true);
        let event = |ui: &mut Ui, id, kind| {
            assert_eq!(unsafe { eidos_ui_event(ui, id, kind, Bytes::of(""), 0) }, 1);
        };
        for content in [false, true] {
            let count = primary.clone();
            let click = move || count.update(|n| *n += 1);
            let button = if content {
                ui.button_content("Open", click, |ui| {
                    ui.text(|| "Title".into());
                })
            } else {
                ui.button("Open", click)
            };
            event(&mut ui, button.id, 12);
            button.on_middle_click(|| panic!("replaced"));
            let count = middle.clone();
            button.on_middle_click(move || count.update(|n| *n += 1));
            let read = enabled.clone();
            button.style(move || style! {enabled: read.get()});
            let read = visible.clone();
            button.visible(move || read.get());
            event(&mut ui, button.id, 12);
            assert_eq!(primary.get(), i32::from(content));
            event(&mut ui, button.id, 0);
            enabled.set(false);
            event(&mut ui, button.id, 12);
            enabled.set(true);
            visible.set(false);
            event(&mut ui, button.id, 12);
            visible.set(true);
        }
        assert_eq!(
            ui.inner
                .borrow()
                .pending
                .iter()
                .filter(|c| c.op == 63)
                .count(),
            2
        );
        assert_eq!(primary.get(), 2);
        assert_eq!(middle.get(), 2);
        let button = ui.button("Last", || {});
        button.on_middle_click(|| panic!("closing"));
        assert_eq!(unsafe { dispatch::eidos_ui_lifecycle(&mut ui, 5) }, 1);
        event(&mut ui, button.id, 12);
    }

    #[test]
    fn middle_click_handler_drops_on_unmount_and_ignores_late_events() {
        let mut ui = Ui::new("Test", "dev.eidos.test", 340., 200.);
        let mounted = signal(true);
        let show = mounted.clone();
        let held = Rc::new(());
        let weak = Rc::downgrade(&held);
        let id = Rc::new(Cell::new(0));
        let target = id.clone();
        ui.show_when(
            move || show.get(),
            move |ui| {
                let button = ui.button("Open", || {});
                target.set(button.id);
                let guard = weak.upgrade().unwrap();
                button.on_middle_click(move || {
                    let _ = &guard;
                    panic!("stale action");
                });
            },
        );
        assert_eq!(Rc::strong_count(&held), 2);
        mounted.set(false);
        assert_eq!(Rc::strong_count(&held), 1);
        mounted.set(true);
        let old = id.get();
        mounted.set(false);
        mounted.set(true);
        assert_ne!(id.get(), old);
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, old, 12, Bytes::of(""), 0) },
            1
        );
    }

    #[test]
    fn plain_tab_queries_live_handler_only_for_eligible_inputs() {
        let mut ui = Ui::new("Test", "dev.eidos.test", 340., 200.);
        let value = signal(String::new());
        let field = ui.input("Title", value.clone());
        let tab = |ui: &mut Ui, id| {
            let mut handled = 99;
            assert_eq!(unsafe { eidos_ui_plain_tab(ui, id, &mut handled) }, 1);
            handled
        };
        assert_eq!(tab(&mut ui, field.id), 0);
        field.on_plain_tab(|| panic!("replaced"));
        let ready = signal(false);
        let read = ready.clone();
        let write = value.clone();
        field.on_plain_tab(move || {
            if !read.get() {
                return false;
            }
            write.set("completed".into());
            true
        });
        assert_eq!(
            ui.inner
                .borrow()
                .pending
                .iter()
                .filter(|c| c.op == 62)
                .count(),
            1
        );
        assert_eq!(tab(&mut ui, field.id), 0);
        ready.set(true);
        assert_eq!(tab(&mut ui, field.id), 1);
        assert_eq!(value.get(), "completed");
        field.on_plain_tab(|| panic!("ineligible"));
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, field.id, 1, Bytes::of("あ"), 1) },
            1
        );
        assert_eq!(tab(&mut ui, field.id), 0);
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, field.id, 1, Bytes::of("あ"), 2) },
            1
        );
        let visible = signal(false);
        let read = visible.clone();
        field.visible(move || read.get());
        assert_eq!(tab(&mut ui, field.id), 0);
        visible.set(true);
        let enabled = signal(false);
        let read = enabled.clone();
        field.style(move || style! { enabled: read.get() });
        assert_eq!(tab(&mut ui, field.id), 0);
        enabled.set(true);
        assert_eq!(unsafe { dispatch::eidos_ui_lifecycle(&mut ui, 5) }, 1);
        assert_eq!(tab(&mut ui, field.id), 0);
    }

    #[test]
    fn plain_tab_releases_unmounted_handler_and_passes_stale_events() {
        let mut ui = Ui::new("Test", "dev.eidos.test", 340., 200.);
        let mounted = signal(true);
        let show = mounted.clone();
        let held = Rc::new(());
        let weak = Rc::downgrade(&held);
        let id = Rc::new(Cell::new(0));
        let target = id.clone();
        ui.show_when(
            move || show.get(),
            move |ui| {
                let field = ui.input("Title", signal(String::new()));
                target.set(field.id);
                let guard = weak.upgrade().unwrap();
                field.on_plain_tab(move || {
                    let _ = &guard;
                    true
                });
            },
        );
        assert_eq!(Rc::strong_count(&held), 2);
        mounted.set(false);
        assert_eq!(Rc::strong_count(&held), 1);
        let mut handled = 1;
        assert_eq!(
            unsafe { eidos_ui_plain_tab(&mut ui, id.get(), &mut handled) },
            1
        );
        assert_eq!(handled, 0);
    }

    #[test]
    fn submit_mode_is_opt_in_and_replacement_keeps_one_handler() {
        let mut ui = Ui::new("Library", "dev.eidos.library", 340., 200.);
        let field = ui.search_field("Library", signal(String::new()));
        let calls = signal(0);
        field.on_submit(|| panic!("replaced"));
        field.on_submit(|| panic!("replaced"));
        field.on_submit_with_modifiers(|_| panic!("replaced"));
        let count = calls.clone();
        field.on_submit(move || count.update(|n| *n += 1));
        let modes: Vec<_> = ui
            .inner
            .borrow()
            .pending
            .iter()
            .filter(|command| command.op == 31)
            .map(|command| command.index)
            .collect();
        assert_eq!(modes, [0, 1, 0]);
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, field.id, 3, Bytes::default(), 1) },
            1
        );
        assert_eq!(calls.get(), 1);
    }

    #[test]
    fn marked_submission_and_teardown_are_host_local() {
        fn mounted(events: Rc<RefCell<Vec<String>>>) -> (Ui, u32) {
            let mut ui = Ui::new("Library", "dev.eidos.library", 340., 200.);
            let field = ui.search_field("Library", signal(String::new()));
            field.automation_id("library.query");
            let edits = events.clone();
            field.on_committed_edit(move |text| edits.borrow_mut().push(text));
            field.on_submit_with_modifiers(move |_| events.borrow_mut().push("submit".into()));
            (ui, field.id)
        }
        let a = Rc::new(RefCell::new(vec![]));
        let b = Rc::new(RefCell::new(vec![]));
        let (mut one, id) = mounted(a.clone());
        let (mut two, other) = mounted(b.clone());
        assert_eq!(id, other);
        unsafe {
            assert_eq!(eidos_ui_event(&mut one, id, 1, Bytes::of("日"), 1), 1);
            assert_eq!(eidos_ui_event(&mut one, id, 3, Bytes::default(), 1), 1);
            assert!(a.borrow().is_empty());
            assert_eq!(dispatch::eidos_ui_lifecycle(&mut one, 5), 1);
            eidos_ui_event(&mut one, id, 1, Bytes::of("日本"), 2);
            drop(one);
            assert_eq!(Rc::strong_count(&a), 1);
            assert!(a.borrow().is_empty());
            assert_eq!(eidos_ui_event(&mut two, id, 1, Bytes::of("東京"), 0), 1);
            assert_eq!(eidos_ui_event(&mut two, id, 3, Bytes::default(), 1), 1);
            assert_eq!(&*b.borrow(), &["東京", "submit"]);
        }
    }

    #[test]
    fn automation_identity_survives_updates_and_remounts_without_changing_names() {
        let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
        let visible = signal(true);
        let show = visible.clone();
        let value = signal(String::new());
        let query = value.clone();
        let current = Rc::new(Cell::new(0));
        let mounted = current.clone();
        ui.show_when(
            move || show.get(),
            move |ui| {
                let field = ui.search_field("Search documents", query.clone());
                field.automation_id("library.query");
                field.on_committed_edit(|_| panic!("stale edit"));
                mounted.set(field.id);
            },
        );
        let first = current.get();
        value.set("title".into());
        assert_eq!(current.get(), first);
        for _ in 0..2 {
            let id = current.get();
            assert_eq!(
                ui.inspect().into_iter().find(|n| n.id == id).unwrap().label,
                "Search documents"
            );
            assert!(ui
                .inner
                .borrow()
                .pending
                .iter()
                .any(|c| c.op == 45 && c.id == id && c.text == b"library.query"));
            visible.set(false);
            assert_eq!(
                unsafe { eidos_ui_event(&mut ui, id, 1, Bytes::of("gone"), 0) },
                0
            );
            visible.set(true);
            assert_ne!(current.get(), id);
        }
    }

    #[test]
    fn unmount_drops_submit_callbacks_and_rejects_late_events() {
        let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
        let mounted = signal(true);
        let show = mounted.clone();
        let held = Rc::new(());
        let weak = Rc::downgrade(&held);
        let id = Rc::new(Cell::new(0));
        let target = id.clone();
        ui.show_when(
            move || show.get(),
            move |ui| {
                let field = ui.secure_input("Code", signal(String::new()));
                target.set(field.id);
                let guard = weak.upgrade().unwrap();
                field.on_submit(move || {
                    let _ = &guard;
                });
            },
        );
        assert_eq!(Rc::strong_count(&held), 2);
        mounted.set(false);
        assert_eq!(Rc::strong_count(&held), 1);
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, id.get(), 3, Bytes::default(), 0) },
            0
        );
    }

    #[test]
    fn typed_events_drive_binary_updates_and_reject_bad_events() {
        let count = signal(0);
        let name = signal("Ada".to_string());
        let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
        let c = count.clone();
        ui.text(move || format!("Count {}", c.get()));
        let c = count.clone();
        let button = ui.button("Add", move || c.update(|v| *v += 1));
        let input = ui.input("Name", name.clone());
        commands(&mut ui);
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, button.id, 0, Bytes::default(), 0) },
            1
        );
        assert!(commands(&mut ui)
            .iter()
            .any(|(_, _, text)| text == "Count 1"));
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, input.id, 1, Bytes::of("日本語"), 0) },
            1
        );
        assert_eq!(name.get(), "日本語");
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, input.id, 0, Bytes::default(), 0) },
            0
        );
        let invalid = [255];
        assert_eq!(
            unsafe {
                eidos_ui_event(
                    &mut ui,
                    input.id,
                    1,
                    Bytes {
                        data: invalid.as_ptr(),
                        len: 1,
                    },
                    0,
                )
            },
            0
        );
    }
    #[test]
    fn conditional_mounts_dispose_subscriptions_and_callbacks() {
        let visible = signal(false);
        let source = signal(0);
        let runs = Rc::new(Cell::new(0));
        let cleanups = Rc::new(Cell::new(0));
        let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
        let condition = visible.clone();
        let s = source.clone();
        let r = runs.clone();
        let c = cleanups.clone();
        ui.show_when(
            move || condition.get(),
            move |ui| {
                let c = c.clone();
                on_cleanup(move || c.set(c.get() + 1));
                let s = s.clone();
                let r = r.clone();
                ui.text(move || {
                    r.set(r.get() + 1);
                    s.get().to_string()
                });
            },
        );
        commands(&mut ui);
        for i in 1..=4 {
            visible.set(true);
            assert!(commands(&mut ui).iter().any(|(op, _, _)| *op == 0));
            source.set(i);
            assert!(!commands(&mut ui).is_empty());
            visible.set(false);
            assert!(commands(&mut ui).iter().any(|(op, _, _)| *op == 1));
            let before = runs.get();
            source.set(i + 100);
            assert_eq!(runs.get(), before);
            assert!(commands(&mut ui).is_empty());
        }
        assert_eq!(cleanups.get(), 4);
    }
    #[test]
    fn keyed_reorder_retains_ids_and_removal_releases_rows() {
        let keys = signal(vec![1, 2, 3]);
        let source = signal(0);
        let cleanup = Rc::new(Cell::new(0));
        let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
        let list = keys.clone();
        let s = source.clone();
        let c = cleanup.clone();
        ui.for_each_keyed(
            move || list.get(),
            |id| *id,
            move |ui, id| {
                let c = c.clone();
                on_cleanup(move || c.set(c.get() + 1));
                let s = s.clone();
                ui.text(move || format!("{}:{}", id.get(), s.get()));
            },
        );
        commands(&mut ui);
        let before: BTreeMap<_, _> = ui
            .inspect()
            .into_iter()
            .filter(|n| n.kind == 2)
            .map(|n| (n.text, n.id))
            .collect();
        keys.set(vec![3, 1, 2]);
        let change = commands(&mut ui);
        assert!(change.iter().any(|(op, _, _)| *op == 4));
        assert!(!change.iter().any(|(op, _, _)| *op == 0 || *op == 1));
        source.set(1);
        let change = commands(&mut ui);
        assert_eq!(change.iter().filter(|(op, _, _)| *op == 2).count(), 3);
        let after: BTreeMap<_, _> = ui
            .inspect()
            .into_iter()
            .filter(|n| n.kind == 2)
            .map(|n| (n.text.replace(":1", ":0"), n.id))
            .collect();
        assert_eq!(before, after);
        keys.set(vec![1]);
        assert_eq!(cleanup.get(), 2);
        assert!(commands(&mut ui).iter().any(|(op, _, _)| *op == 1));
        source.set(2);
        assert_eq!(
            commands(&mut ui)
                .iter()
                .filter(|(op, _, _)| *op == 2)
                .count(),
            1
        );
        let snapshot = ui.inspect().len();
        assert!(catch_unwind(AssertUnwindSafe(|| keys.set(vec![1, 1]))).is_err());
        assert_eq!(ui.inspect().len(), snapshot);
        assert!(commands(&mut ui).is_empty());
    }
    #[test]
    fn same_key_model_replacement_updates_properties_and_retains_local_state() {
        let models = signal(vec![(1, "First".to_string())]);
        let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
        let source = models.clone();
        ui.for_each_keyed(
            move || source.get(),
            |item| item.0,
            |ui, row| {
                let local = signal(0);
                let read = local.clone();
                ui.text(move || format!("{} / {}", row.get().1, read.get()));
                ui.button("Local", move || local.update(|value| *value += 1));
            },
        );
        commands(&mut ui);
        let button = ui
            .inspect()
            .into_iter()
            .find(|node| node.kind == 3)
            .unwrap()
            .id;
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, button, 0, Bytes::default(), 0) },
            1
        );
        commands(&mut ui);
        models.set(vec![(1, "Replaced".to_string())]);
        let changes = commands(&mut ui);
        assert!(changes
            .iter()
            .any(|(op, _, text)| *op == 2 && text == "Replaced / 1"));
        assert!(!changes.iter().any(|(op, _, _)| *op == 0 || *op == 1));
    }
    #[test]
    fn removed_callbacks_release_models_and_factory_panic_releases_scope() {
        let visible = signal(true);
        let weak = Rc::new(RefCell::new(Weak::<()>::new()));
        let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
        let condition = visible.clone();
        let probe = weak.clone();
        ui.show_when(
            move || condition.get(),
            move |ui| {
                let model = Rc::new(());
                *probe.borrow_mut() = Rc::downgrade(&model);
                ui.button("Retain", move || {
                    let _ = &model;
                });
            },
        );
        assert!(weak.borrow().upgrade().is_some());
        visible.set(false);
        assert!(weak.borrow().upgrade().is_none());
        let probe = weak.clone();
        let app = create_app(move || {
            let model = Rc::new(());
            *probe.borrow_mut() = Rc::downgrade(&model);
            effect(move || {
                let _ = &model;
            });
            panic!("construction failure");
        });
        assert!(app.is_null());
        assert!(weak.borrow().upgrade().is_none());
    }
    #[test]
    fn reactive_appearance_snapshots_reset_and_color_changes_skip_measurement() {
        unsafe extern "C" fn counting(context: *mut c_void, _: u32, _: f32, _: f32) -> UiSize {
            let calls = &*(context as *const Cell<u32>);
            calls.set(calls.get() + 1);
            UiSize {
                width: 80.,
                height: 20.,
            }
        }
        let custom = signal(true);
        let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
        let theme = custom.clone();
        ui.text(|| "Styled".into()).style(move || {
            if theme.get() {
                style! {background:0x123456ffu32,foreground:0xffffffffu32}
            } else {
                Style::default()
            }
        });
        let mut updates = Commands::default();
        assert_eq!(unsafe { eidos_ui_updates(&mut ui, &mut updates) }, 1);
        let data = unsafe { std::slice::from_raw_parts(updates.data, updates.len) };
        let style = data.iter().find(|c| c.op == 5).unwrap();
        assert_eq!(style.appearance.mask, 3);
        let calls = Cell::new(0);
        let mut frames = Frames::default();
        let context = &calls as *const _ as *mut c_void;
        assert_eq!(
            unsafe { eidos_ui_layout(&mut ui, 400., 300., Some(counting), context, &mut frames) },
            1
        );
        let before = calls.get();
        custom.set(false);
        assert_eq!(unsafe { eidos_ui_updates(&mut ui, &mut updates) }, 1);
        let data = unsafe { std::slice::from_raw_parts(updates.data, updates.len) };
        assert_eq!(data.iter().find(|c| c.op == 5).unwrap().appearance.mask, 0);
        assert_eq!(
            unsafe { eidos_ui_layout(&mut ui, 400., 300., Some(counting), context, &mut frames) },
            1
        );
        assert_eq!(calls.get(), before);
        assert_eq!(frames.len, 0);
    }
    #[test]
    fn validates_native_boundaries_and_disabled_ancestors() {
        assert!(catch_unwind(|| Ui::new("Bad\0title", "dev.eidos.test", 400., 300.)).is_err());
        assert!(catch_unwind(|| Ui::new("Bad", "dev.eidos.test", f32::NAN, 300.)).is_err());
        assert!(catch_unwind(|| style! {opacity:2}.appearance()).is_err());
        assert!(catch_unwind(|| style! {font_size:0}.appearance()).is_err());
        let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
        let called = Rc::new(Cell::new(false));
        let action = called.clone();
        let mut button_id = 0;
        ui.column(style! {enabled:false}, |ui| {
            button_id = ui.button("Disabled", move || action.set(true)).id;
        });
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, button_id, 0, Bytes::default(), 0) },
            0
        );
        assert!(!called.get());
        unsafe extern "C" fn bad(_: *mut c_void, _: u32, _: f32, _: f32) -> UiSize {
            UiSize {
                width: f32::NAN,
                height: 20.,
            }
        }
        let mut frames = Frames::default();
        assert_eq!(
            unsafe {
                eidos_ui_layout(
                    &mut ui,
                    400.,
                    300.,
                    Some(bad),
                    std::ptr::null_mut(),
                    &mut frames,
                )
            },
            0
        );
        assert_eq!(
            unsafe {
                eidos_ui_layout(
                    &mut ui,
                    400.,
                    300.,
                    Some(measure),
                    std::ptr::null_mut(),
                    &mut frames,
                )
            },
            1
        );
    }
    unsafe extern "C" fn measure(_: *mut c_void, _: u32, _: f32, _: f32) -> UiSize {
        UiSize {
            width: 80.,
            height: 20.,
        }
    }
    #[test]
    fn layout_returns_changed_absolute_frames_and_caches_unchanged_layout() {
        let mut ui = Ui::new("Test", "dev.eidos.test", 400., 300.);
        ui.column(
            Style {
                padding: 10.,
                ..Style::default()
            },
            |ui| {
                ui.text(|| "Hello".into());
            },
        );
        let mut frames = Frames::default();
        assert_eq!(
            unsafe {
                eidos_ui_layout(
                    &mut ui,
                    400.,
                    300.,
                    Some(measure),
                    std::ptr::null_mut(),
                    &mut frames,
                )
            },
            1
        );
        assert_eq!(frames.len, 3);
        let values = unsafe { std::slice::from_raw_parts(frames.data, frames.len) };
        assert_eq!(values[0].width, 400.);
        assert_eq!(values[2].x, 10.);
        assert_eq!(
            unsafe {
                eidos_ui_layout(
                    &mut ui,
                    400.,
                    300.,
                    Some(measure),
                    std::ptr::null_mut(),
                    &mut frames,
                )
            },
            1
        );
        assert_eq!(frames.len, 0);
    }
}
