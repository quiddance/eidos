//! Root-level presentations with native dismissal and ordinary Eidos content.
use super::*;
use std::time::Duration;

pub(super) const SCRIM: u32 = 22;

impl Ui {
    /// A transparent pointer shield for [Ui::stack]. Place it after the
    /// content it covers and before the panel. Windows calls the handler on
    /// matching pointer release, macOS on primary click. The owner decides when to hide it.
    /// Provide a keyboard and accessible dismissal action in the panel.
    #[track_caller]
    pub fn scrim(&mut self, dismiss: impl FnMut() + 'static) -> Element {
        self.create(
            SCRIM,
            Some(self.parent),
            Style::default(),
            String::new(),
            String::new(),
            false,
            Some(ControlBinding::Click(Rc::new(RefCell::new(dismiss)), None)),
        )
    }
}

/// Presentation options shared by popovers, dialogs, sheets and drawers.
#[derive(Clone)]
pub struct Overlay {
    label: String,
    opener: Option<Element>,
    width: Option<f32>,
    outside: Option<Rc<dyn Fn() -> bool>>,
}
impl Overlay {
    pub fn new(label: impl Into<String>) -> Self {
        let label = label.into();
        assert!(
            !label.trim().is_empty() && !label.contains('\0'),
            "overlays require an accessible name"
        );
        Self {
            label,
            opener: None,
            width: None,
            outside: None,
        }
    }
    /// Return focus to this control after dismissal.
    pub fn opener(mut self, target: &Element) -> Self {
        self.opener = Some(target.clone());
        self
    }
    /// Preferred width in logical units, limited by the current viewport.
    pub fn width(mut self, width: f32) -> Self {
        assert!(width.is_finite() && width > 0.);
        self.width = Some(width);
        self
    }
    /// Allow or prevent dismissal when the user presses the backdrop.
    pub fn dismiss_on_outside(self, allowed: bool) -> Self {
        self.dismiss_on_outside_when(move || allowed)
    }
    /// Reads the current policy each time the overlay opens.
    pub fn dismiss_on_outside_when(mut self, allowed: impl Fn() -> bool + 'static) -> Self {
        self.outside = Some(Rc::new(allowed));
        self
    }
}
impl From<&str> for Overlay {
    fn from(value: &str) -> Self {
        Self::new(value)
    }
}
impl From<String> for Overlay {
    fn from(value: String) -> Self {
        Self::new(value)
    }
}

/// A short, noninteractive status message. The default duration is three seconds.
pub struct Toast {
    message: String,
    timeout: u32,
}
impl Toast {
    pub fn new(message: impl Into<String>) -> Self {
        Self {
            message: message.into(),
            timeout: 3000,
        }
    }
    /// A zero duration leaves dismissal to the supplied signal.
    pub fn duration(mut self, value: Duration) -> Self {
        self.timeout = if value.is_zero() {
            0
        } else {
            value.as_millis().clamp(1, i32::MAX as u128) as u32
        };
        self
    }
}
impl From<&str> for Toast {
    fn from(value: &str) -> Self {
        Self::new(value)
    }
}
impl From<String> for Toast {
    fn from(value: String) -> Self {
        Self::new(value)
    }
}

#[derive(Clone, Copy, PartialEq, Eq)]
#[repr(u32)]
enum Kind {
    Popover = 1,
    Dialog,
    Sheet,
    Toast,
    Drawer,
}
pub(super) struct Mounted {
    kind: Kind,
    owner: u32,
    opener: Option<u32>,
    open: Signal<bool>,
}
impl Mounted {
    fn hidden(&self, inner: &Inner) -> bool {
        inner.hidden(self.owner) || self.opener.is_some_and(|id| inner.hidden(id))
    }
    pub(super) fn place(&self, root: Frame, frames: &BTreeMap<u32, Frame>, frame: &mut Frame) {
        let dx = (root.width - frame.width).max(0.);
        let dy = (root.height - frame.height).max(0.);
        frame.x = root.x + dx / 2.;
        frame.y = root.y + dy / 2.;
        match self.kind {
            Kind::Popover => {
                if let Some(id) = self.opener.filter(|id| frames.contains_key(id)) {
                    anchor::Anchor {
                        id,
                        side: AnchorSide::Below,
                        gap: 8.,
                    }
                    .place(root, frames, frame);
                    let inset = 8f32.min(dx / 2.).min(dy / 2.);
                    frame.x = frame.x.clamp(root.x + inset, root.x + dx - inset);
                    frame.y = frame.y.clamp(root.y + inset, root.y + dy - inset);
                }
            }
            Kind::Drawer => {
                frame.x = root.x + dx;
                frame.y = root.y;
            }
            Kind::Sheet if root.width < 600. => frame.y = root.y + dy,
            Kind::Toast => frame.y = root.y + (dy - 24.).max(0.),
            _ => {}
        }
    }
}
impl Inner {
    fn modal(&self) -> Option<u32> {
        self.overlays
            .iter()
            .rev()
            .find_map(|(id, v)| (v.kind != Kind::Toast).then_some(*id))
    }
    pub(super) fn covered(&self, id: u32) -> bool {
        let Some(top) = self.modal() else {
            return false;
        };
        let mut current = Some(id);
        while let Some(id) = current {
            if id == top {
                return false;
            }
            current = self.nodes.get(&id).and_then(|n| n.parent);
        }
        true
    }
    pub(super) fn blocked(&self, id: u32) -> bool {
        self.hidden(id) || self.covered(id)
    }
    pub(super) fn hidden_overlays(&self) -> Vec<Signal<bool>> {
        self.overlays
            .values()
            .filter(|m| m.hidden(self))
            .map(|m| m.open.clone())
            .collect()
    }
}

pub(super) fn event(ui: &Ui, id: u32, kind: u32, text: Bytes, checked: u8) -> Result<(), String> {
    if text.len != 0 || checked != 0 {
        return Err("invalid overlay event".into());
    }
    let inner = ui.inner.borrow();
    if inner.dispatcher.is_closing() {
        return Ok(());
    }
    if kind == 5 {
        let Some(m) = inner.overlays.get(&id) else {
            return Ok(());
        };
        if m.kind != Kind::Toast && inner.modal() != Some(id) {
            return Ok(());
        }
        let open = m.open.clone();
        drop(inner);
        open.set(false);
    } else {
        if inner.blocked(id) {
            return Ok(());
        }
        let mut current = Some(id);
        while let Some(node) = current.and_then(|key| inner.nodes.get(&key)) {
            if node.appearance.mask & 128 != 0 && node.appearance.enabled == 0 {
                return Ok(());
            }
            current = node.parent;
        }
        let handler = inner.context_actions.get(&id).cloned();
        drop(inner);
        if let Some(handler) = handler {
            handler.borrow_mut()();
        }
    }
    Ok(())
}

impl Ui {
    /// Presents a native popup menu on primary activation.
    pub fn dropdown<K: Clone + Eq + 'static>(
        &mut self,
        label: impl Into<String>,
        read: impl Fn() -> Vec<MenuItem<K>> + 'static,
        action: impl FnMut(K) + 'static,
    ) -> Element {
        self.dropdown_with_role(actions::ButtonRole::Menu, label, read, action)
    }
    pub(super) fn dropdown_with_role<K: Clone + Eq + 'static>(
        &mut self,
        role: actions::ButtonRole,
        label: impl Into<String>,
        read: impl Fn() -> Vec<MenuItem<K>> + 'static,
        action: impl FnMut(K) + 'static,
    ) -> Element {
        let menu = self.menu(read, action);
        let label = label.into();
        assert!(!label.trim().is_empty(), "a dropdown needs a name");
        let button = self.create_indexed(
            3,
            Some(self.parent),
            Style::default(),
            label,
            String::new(),
            false,
            None,
            role as u32,
        );
        let target = button.clone();
        let show: Action = Rc::new(RefCell::new(move || {
            let _ = menu.show(&target);
        }));
        self.inner
            .borrow_mut()
            .nodes
            .get_mut(&button.id)
            .unwrap()
            .binding = Some(ControlBinding::Click(show, None));
        button
    }
    /// Binds secondary activation to a native menu without replacing primary activation.
    pub fn context_menu<K: Clone + Eq + 'static>(
        &mut self,
        target: &Element,
        read: impl Fn() -> Vec<MenuItem<K>> + 'static,
        action: impl FnMut(K) + 'static,
    ) -> Menu<K> {
        self.check_opener(target);
        let id = target.id;
        let target = target.clone();
        let mut context = Ui::context(self.inner.clone(), id, self.token_usage.clone());
        let menu = context.menu(read, action);
        let show = menu.clone();
        let mut inner = self.inner.borrow_mut();
        assert!(
            !inner.context_actions.contains_key(&id),
            "only one context menu per element"
        );
        inner.context_actions.insert(
            id,
            Rc::new(RefCell::new(move || {
                let _ = show.show(&target);
            })),
        );
        let kind = inner.nodes[&id].kind;
        inner.pending.push(OwnedCommand {
            op: 39,
            id,
            kind,
            ..Default::default()
        });
        menu
    }
    fn check_opener(&self, target: &Element) {
        assert!(
            target.inner.ptr_eq(&Rc::downgrade(&self.inner))
                && self
                    .inner
                    .borrow()
                    .nodes
                    .get(&target.id)
                    .is_some_and(|n| !n.decorative),
            "expected a mounted control in this view"
        );
    }
    /// Opens a scrollable surface next to the anchor, flipping at viewport edges.
    pub fn popover(
        &mut self,
        anchor: &Element,
        options: impl Into<Overlay>,
        open: Signal<bool>,
        build: impl Fn(&mut Ui) + 'static,
    ) {
        self.present(Kind::Popover, options.into().opener(anchor), open, 0, build);
    }
    /// Opens a centered modal. A backdrop click leaves the dialog open by default.
    pub fn dialog(
        &mut self,
        options: impl Into<Overlay>,
        open: Signal<bool>,
        build: impl Fn(&mut Ui) + 'static,
    ) {
        self.present(Kind::Dialog, options.into(), open, 0, build);
    }
    /// Opens a modal sheet at the bottom on compact widths and centered otherwise.
    pub fn sheet(
        &mut self,
        options: impl Into<Overlay>,
        open: Signal<bool>,
        build: impl Fn(&mut Ui) + 'static,
    ) {
        self.present(Kind::Sheet, options.into(), open, 0, build);
    }
    /// Opens a full-height modal column on the right. Add a scroll view
    /// around any content that should scroll independently of the header.
    pub fn drawer(
        &mut self,
        options: impl Into<Overlay>,
        open: Signal<bool>,
        build: impl Fn(&mut Ui) + 'static,
    ) {
        self.present(Kind::Drawer, options.into(), open, 0, build);
    }
    /// Shows a nonmodal message. The host writes false on expiry.
    pub fn toast(&mut self, toast: impl Into<Toast>, open: Signal<bool>) {
        let toast = toast.into();
        let message = toast.message;
        self.present(
            Kind::Toast,
            Overlay::new(message.clone()),
            open,
            toast.timeout,
            move |ui| {
                let message = message.clone();
                ui.text(move || message.clone())
                    .style(|| style! {align_self:Align::Center});
            },
        );
    }

    fn present(
        &mut self,
        kind: Kind,
        options: Overlay,
        open: Signal<bool>,
        timeout: u32,
        build: impl Fn(&mut Ui) + 'static,
    ) {
        if let Some(target) = &options.opener {
            self.check_opener(target)
        }
        let owner = self.parent;
        let opener = options.opener.as_ref().map(|e| e.id);
        let weak = Rc::downgrade(&self.inner);
        let registration = Element {
            inner: weak.clone(),
            id: opener.unwrap_or(owner),
        };
        let usage = self.token_usage.clone();
        registration.retain(effect(move || {
            if !open.get() {
                return;
            }
            let Some(inner) = weak.upgrade() else { return };
            let mounted = Mounted {
                kind,
                owner,
                opener,
                open: open.clone(),
            };
            if mounted.hidden(&inner.borrow()) {
                return;
            }
            untrack(|| {
                // The lifetime follows the declaring scope. A direct child of the
                // root can extend beyond a scroller or a narrow split pane.
                let mut root = Ui::context(inner.clone(), 0, usage.clone());
                let panel = root.column(style! { position: Position::Absolute }, |_| {});
                let id = panel.id;
                let cleanup = weak.clone();
                on_cleanup(move || {
                    if let Some(inner) = cleanup.upgrade() {
                        remove_nodes(&inner, id);
                    }
                });
                inner.borrow_mut().overlays.insert(id, mounted);
                let mut content = Ui::context(inner.clone(), id, usage.clone());
                content.overlay_body(kind, options.width, &build);
                let outside = options.outside.as_ref().map_or(
                    matches!(kind, Kind::Sheet | Kind::Popover | Kind::Drawer),
                    |read| read(),
                );
                let mut inner = inner.borrow_mut();
                // A nested panel can be open on its very first render. Present
                // the owner before its descendants on every native host.
                let before = inner
                    .pending
                    .iter()
                    .position(|c| c.op == 38 && c.id > id)
                    .unwrap_or(inner.pending.len());
                inner.pending.insert(
                    before,
                    OwnedCommand {
                        op: 38,
                        id,
                        kind: kind as u32,
                        parent: opener.map_or(-1, |v| v as i32),
                        checked: outside,
                        index: timeout,
                        label: options.label.clone(),
                        ..Default::default()
                    },
                );
                let mut changes = focus::clear_hidden(&mut inner);
                changes.extend(composition::cancel_blocked(&mut inner));
                drop(inner);
                for (signal, focused) in changes {
                    signal.set(focused);
                }
            })
        }));
    }

    fn overlay_body(&mut self, kind: Kind, width: Option<f32>, build: &impl Fn(&mut Ui)) {
        let viewport = self.viewport();
        let tokens = self.tokens();
        let preferred = width.unwrap_or(match kind {
            Kind::Popover => 300.,
            Kind::Dialog => 400.,
            Kind::Sheet => 520.,
            Kind::Toast => 320.,
            Kind::Drawer => 360.,
        });
        self.style(move || {
            let size = viewport.get();
            if kind == Kind::Drawer {
                let strip = 48f32.min(size.width / 2.);
                let width = preferred.min(size.width - strip);
                let mut style = style! { position: Position::Absolute, top: 0, bottom: 0, width: width, min_width: 0, min_height: 0 };
                style.background = tokens.color("overlay/surface");
                style.radius = Some(0.);
                return style;
            }
            let width = if kind == Kind::Sheet && size.width < 600. {
                size.width
            } else {
                preferred.min((size.width - 32.).max(0.))
            };
            let mut style = style! { position: Position::Absolute, width: width, min_width: 0 };
            if size.height > 0. {
                style.max_height = Some((size.height - 32.).max(0.));
            }
            style.background = tokens.color("overlay/surface");
            style.radius = tokens.number("overlay/radius").map(|v| v.max(0.));
            style
        });
        if kind == Kind::Drawer {
            // Keep the panel geometry independent from the caller's content style.
            self.column(style! {grow: 1, shrink: 1, min_height: 0}, build);
            return;
        }
        let body = |ui: &mut Ui| {
            let tokens = ui.tokens();
            let inset = if kind == Kind::Toast { 12. } else { 18. };
            ui.style(move || {
                style! {
                    padding: tokens.number("overlay/inset").unwrap_or(inset).max(0.),
                    gap: tokens.number("overlay/gap").unwrap_or(12.).max(0.)
                }
            });
            build(ui);
        };
        if kind == Kind::Toast {
            self.column(Style::default(), body);
        } else {
            self.scroll(style! { shrink: 1, min_height: 0 }, body);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn scrim_retains_panel_and_skips_hidden_events() {
        let mut ui = app();
        let open = signal(true);
        let reads = open.clone();
        let hide_scrim = open.clone();
        let calls = signal(0);
        let write = calls.clone();
        let mut ids = (0, 0);
        ui.stack(style! {grow:1}, |ui| {
            ui.text(|| "Page".into());
            let shield = ui.scrim(move || {
                write.set(write.get() + 1);
                hide_scrim.set(false);
            });
            shield.visible(move || reads.get());
            shield.request_focus();
            let editor = ui.input("Query", signal(String::from("retained")));
            ids = (shield.id, editor.id);
        });
        let (shield, editor) = ids;
        assert!(!ui
            .inner
            .borrow()
            .pending
            .iter()
            .any(|c| c.id == shield && c.op == 13));
        let frames = layout(&mut ui, 400., 500.);
        assert_eq!(
            (frames[&shield].width, frames[&shield].height),
            (400., 500.)
        );
        event(&mut ui, shield, 0);
        event(&mut ui, shield, 0);
        assert_eq!(calls.get(), 1);
        open.set(true);
        let frames = layout(&mut ui, 300., 450.);
        assert_eq!(
            (frames[&shield].width, frames[&shield].height),
            (300., 450.)
        );
        assert_eq!(ui.inner.borrow().nodes[&editor].text, "retained");
        event(&mut ui, shield, 0);
        assert_eq!(calls.get(), 2);
    }

    fn app() -> Ui {
        Ui::new("Overlay", "dev.test.overlay", 400., 500.)
    }
    fn event(ui: &mut Ui, id: u32, kind: u32) {
        assert_eq!(
            unsafe { eidos_ui_event(ui, id, kind, Bytes::default(), 0) },
            1,
            "{}",
            ui.error.borrow()
        );
    }
    unsafe extern "C" fn measure(_: *mut c_void, _: u32, _: f32, _: f32) -> UiSize {
        UiSize {
            width: 100.,
            height: 32.,
        }
    }
    fn layout(ui: &mut Ui, width: f32, height: f32) -> BTreeMap<u32, Frame> {
        let mut frames = Frames::default();
        let mut commands = Commands::default();
        for _ in 0..6 {
            unsafe {
                assert_eq!(eidos_ui_updates(ui, &mut commands), 1);
                assert_eq!(
                    eidos_ui_layout(
                        ui,
                        width,
                        height,
                        Some(measure),
                        std::ptr::null_mut(),
                        &mut frames
                    ),
                    1,
                    "{}",
                    ui.error.borrow()
                );
            }
            if ui.inner.borrow().pending.is_empty() {
                return ui.inner.borrow().previous.clone();
            }
        }
        panic!("layout did not settle")
    }
    fn top(ui: &Ui) -> u32 {
        ui.inner.borrow().modal().unwrap()
    }

    #[test]
    fn drawer_fills_the_intrinsic_root_without_increasing_its_height() {
        let mut ui = app();
        ui.column(style! {height: 120}, |_| {});
        ui.drawer(Overlay::new("Options").width(220.), signal(true), |ui| {
            ui.column(style! {height: 400}, |_| {});
        });
        let panel = top(&ui);
        let mut preferred = UiSize {
            width: 0.,
            height: 0.,
        };
        unsafe {
            assert_eq!(eidos_ui_updates(&mut ui, &mut Commands::default()), 1);
            assert_eq!(
                eidos_ui_layout_intrinsic(
                    &mut ui,
                    400.,
                    Some(measure),
                    std::ptr::null_mut(),
                    &mut Frames::default(),
                    &mut preferred
                ),
                1
            );
        }
        assert_eq!(preferred.height, 120.);
        let frame = ui.inner.borrow().previous[&panel];
        assert_eq!((frame.x, frame.width, frame.height), (180., 220., 120.));
    }

    #[test]
    fn drawer_tracks_the_right_edge_and_blocks_input_until_dismissed() {
        let mut ui = app();
        let open = signal(true);
        let tapped = signal(false);
        let out = tapped.clone();
        let target = ui.button("Main", move || out.set(true));
        ui.drawer("Options", open.clone(), |ui| {
            ui.button("Header", || {}).style(|| style! {height: 40});
            ui.scroll(style! {grow: 1, min_height: 0}, |_| {});
        });
        let panel = top(&ui);
        assert!(ui
            .inner
            .borrow()
            .pending
            .iter()
            .any(|c| c.op == 38 && c.kind == 5 && c.id == panel && c.checked));
        for (width, height, left) in [(900., 500., 540.), (390., 650., 48.), (40., 100., 20.)] {
            let frame = layout(&mut ui, width, height)[&panel];
            assert_eq!(
                (frame.x, frame.y, frame.width, frame.height),
                (left, 0., width - left, height)
            );
        }
        event(&mut ui, target.id, 0);
        assert!(!tapped.get());
        event(&mut ui, panel, 5);
        assert!(!open.get());
        event(&mut ui, target.id, 0);
        assert!(tapped.get());
    }

    #[test]
    fn popover_escapes_scroll_clips_flips_and_retires_with_its_anchor() {
        let mut ui = app();
        let mounted = signal(true);
        let read = mounted.clone();
        let visible = signal(false);
        let open = visible.clone();
        ui.show_when(
            move || read.get(),
            move |ui| {
                ui.scroll(style! {height:96}, |ui| {
                    let target = ui.button("Anchor", || {});
                    target.style(
                        || style! {position:Position::Absolute,left:245,top:64,width:54,height:30},
                    );
                    ui.popover(
                        &target,
                        Overlay::new("Info").width(190.),
                        open.clone(),
                        |ui| {
                            ui.text(|| "Text".into());
                        },
                    );
                });
            },
        );
        visible.set(true);
        let panel = top(&ui);
        let frames = layout(&mut ui, 300., 128.);
        let rect = frames[&panel];
        assert_eq!(rect.width, 190.);
        assert!(rect.height >= 64. && rect.height <= 96., "{rect:?}");
        assert!(rect.x >= 0. && rect.x + rect.width <= 300. && rect.y < 64.);
        assert_eq!(ui.inner.borrow().nodes[&panel].parent, Some(0));
        mounted.set(false);
        assert!(ui.inner.borrow().overlays.is_empty());
        assert!(!ui.inner.borrow().nodes.contains_key(&panel));
        event(&mut ui, panel, 5);
    }

    #[test]
    fn only_the_top_modal_accepts_input_and_stale_dismissals_do_nothing() {
        let mut ui = app();
        let taps = signal(0);
        let out = taps.clone();
        let anchor = ui.button("Main", move || out.update(|v| *v += 1));
        let first = signal(false);
        let second = signal(false);
        let child = second.clone();
        ui.dialog(
            Overlay::new("Settings").opener(&anchor),
            first.clone(),
            move |ui| {
                ui.input("Draft", signal("ABC".into()));
                ui.sheet("Tools", child.clone(), |ui| {
                    ui.button("Done", || {});
                });
            },
        );
        first.set(true);
        let a = top(&ui);
        let frame = layout(&mut ui, 390., 600.)[&a];
        assert_eq!((frame.x, frame.width), (16., 358.));
        assert!(frame.height >= 64. && frame.height < 150., "{frame:?}");
        event(&mut ui, anchor.id, 0);
        assert_eq!(taps.get(), 0);
        second.set(true);
        let b = top(&ui);
        assert_ne!(a, b);
        let frame = layout(&mut ui, 390., 600.)[&b];
        assert_eq!(frame.y + frame.height, 600.);
        assert_eq!(frame.width, 390.);
        let wide = layout(&mut ui, 900., 700.)[&b];
        assert_eq!(wide.width, 520.);
        assert_eq!(wide.y * 2. + wide.height, 700.);
        event(&mut ui, a, 5);
        assert!(first.get());
        event(&mut ui, b, 5);
        assert!(!second.get());
        assert_eq!(top(&ui), a);
        first.set(false);
        first.set(true);
        event(&mut ui, a, 5);
        assert!(first.get());
        first.set(false);
        event(&mut ui, anchor.id, 0);
        assert_eq!(taps.get(), 1);
    }

    #[test]
    fn initially_open_nested_overlays_follow_the_owner_and_leave_with_its_page() {
        let mut ui = app();
        let open = signal(true);
        let first = open.clone();
        let path = NavigationStack::new(0);
        ui.navigation_stack(path.clone(), move |ui, page| {
            if *page == 0 {
                ui.dialog("Parent", first.clone(), |ui| {
                    ui.sheet("Child", signal(true), |ui| {
                        ui.text(|| "Nested".into());
                    });
                });
            }
        });
        let order: Vec<_> = ui
            .inner
            .borrow()
            .pending
            .iter()
            .filter(|c| c.op == 38)
            .map(|c| c.id)
            .collect();
        assert_eq!(order.len(), 2);
        assert_eq!(order[1], top(&ui));
        path.push(1);
        assert!(!open.get());
        assert!(ui.inner.borrow().overlays.is_empty());
        path.pop();
        assert!(ui.inner.borrow().overlays.is_empty());
    }

    #[test]
    fn toast_is_nonmodal_and_obsolete_timeout_does_not_dismiss_a_new_message() {
        let mut ui = app();
        let active = signal(true);
        let target = ui.button("Click", || {});
        ui.toast(
            Toast::new("Saved").duration(Duration::from_millis(950)),
            active.clone(),
        );
        let old = ui
            .inner
            .borrow()
            .pending
            .iter()
            .find(|c| c.op == 38 && c.kind == 4 && c.index == 950)
            .unwrap()
            .id;
        assert!(!ui.inner.borrow().blocked(target.id));
        active.set(false);
        active.set(true);
        event(&mut ui, old, 5);
        assert!(active.get());
        let new = *ui.inner.borrow().overlays.keys().next().unwrap();
        let frame = layout(&mut ui, 360., 480.)[&new];
        assert_eq!(frame.y + frame.height, 456.);
        event(&mut ui, new, 5);
        assert!(!active.get());
    }

    #[test]
    fn secondary_activation_uses_a_native_menu_without_invoking_the_primary_action() {
        let mut ui = app();
        let called = signal(false);
        let changed = called.clone();
        let target = ui.button("Entry", move || changed.set(true));
        let items = || {
            vec![MenuItem::Action {
                key: 42,
                label: "Archive".into(),
                checked: None,
                enabled: true,
            }]
        };
        ui.context_menu(&target, items, |_| {});
        let dropdown = ui.dropdown("Actions", items, |_| {});
        event(&mut ui, target.id, 6);
        event(&mut ui, dropdown.id, 0);
        assert!(!called.get());
        let anchors: Vec<_> = ui
            .inner
            .borrow()
            .pending
            .iter()
            .filter(|c| c.op == 18)
            .map(|c| c.parent)
            .collect();
        assert_eq!(anchors, [target.id as i32, dropdown.id as i32]);
        event(&mut ui, target.id, 0);
        assert!(called.get());
    }
}
