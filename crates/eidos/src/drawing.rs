//! Retained drawing commands, copied by native hosts before painting.
use super::*;

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct DrawCommand {
    pub op: u32,
    pub color: u32,
    pub args: [f32; 8],
    pub text: Bytes,
}
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct DrawingView {
    pub width: f32,
    pub height: f32,
    pub commands: *const DrawCommand,
    pub len: usize,
}
/// A retained display list in logical coordinates. Native views fit it with centered Contain.
#[derive(Clone)]
pub struct Drawing {
    width: f32,
    height: f32,
    commands: Vec<DrawCommand>,
    strings: Vec<Rc<str>>,
    depth: usize,
    path: bool,
    path_point: bool,
}
impl Drawing {
    pub fn new(width: f32, height: f32) -> Self {
        assert!(
            width.is_finite() && height.is_finite() && width > 0. && height > 0.,
            "drawing viewBox must be finite and positive"
        );
        Self {
            width,
            height,
            commands: Vec::new(),
            strings: Vec::new(),
            depth: 0,
            path: false,
            path_point: false,
        }
    }
    fn push(&mut self, op: u32, color: Color, args: &[f32]) -> &mut Self {
        assert!(
            !self.path || (10..=15).contains(&op),
            "consume the path before other drawing operations"
        );
        assert!(
            args.iter().all(|v| v.is_finite()),
            "drawing coordinates must be finite"
        );
        let mut values = [0.; 8];
        values[..args.len()].copy_from_slice(args);
        self.commands.push(DrawCommand {
            op,
            color: color.0,
            args: values,
            text: Bytes::default(),
        });
        self
    }
    fn rect(&mut self, op: u32, color: Color, rect: [f32; 4], extra: &[f32]) -> &mut Self {
        assert!(
            rect[2] >= 0. && rect[3] >= 0. && extra.iter().all(|v| *v >= 0.),
            "drawing sizes must be nonnegative"
        );
        let mut args = rect.to_vec();
        args.extend_from_slice(extra);
        self.push(op, color, &args)
    }
    pub fn save(&mut self) -> &mut Self {
        self.depth += 1;
        self.push(0, Color(0), &[])
    }
    pub fn restore(&mut self) -> &mut Self {
        assert!(self.depth > 0, "unbalanced drawing restore");
        self.depth -= 1;
        self.push(1, Color(0), &[])
    }
    pub fn transform(&mut self, affine: [f32; 6]) -> &mut Self {
        self.push(2, Color(0), &affine)
    }
    pub fn clip_rect(&mut self, rect: [f32; 4]) -> &mut Self {
        self.rect(3, Color(0), rect, &[])
    }
    pub fn fill_rect(&mut self, rect: [f32; 4], color: Color) -> &mut Self {
        self.rect(4, color, rect, &[])
    }
    pub fn stroke_rect(&mut self, rect: [f32; 4], color: Color, width: f32) -> &mut Self {
        assert!(width > 0., "stroke width must be positive");
        self.rect(5, color, rect, &[width])
    }
    pub fn fill_round_rect(&mut self, rect: [f32; 4], radius: f32, color: Color) -> &mut Self {
        self.rect(6, color, rect, &[radius])
    }
    pub fn stroke_round_rect(
        &mut self,
        rect: [f32; 4],
        radius: f32,
        color: Color,
        width: f32,
    ) -> &mut Self {
        assert!(width > 0., "stroke width must be positive");
        self.rect(7, color, rect, &[radius, width])
    }
    pub fn fill_ellipse(&mut self, rect: [f32; 4], color: Color) -> &mut Self {
        self.rect(8, color, rect, &[])
    }
    pub fn stroke_ellipse(&mut self, rect: [f32; 4], color: Color, width: f32) -> &mut Self {
        assert!(width > 0., "stroke width must be positive");
        self.rect(9, color, rect, &[width])
    }
    pub fn begin_path(&mut self) -> &mut Self {
        assert!(!self.path, "consume the previous path first");
        self.path = true;
        self.path_point = false;
        self.push(10, Color(0), &[])
    }
    fn path_op(&mut self, op: u32, args: &[f32]) -> &mut Self {
        assert!(self.path, "begin a path first");
        assert!(op == 11 || self.path_point, "move_to must start the path");
        self.path_point = true;
        self.push(op, Color(0), args)
    }
    pub fn move_to(&mut self, x: f32, y: f32) -> &mut Self {
        self.path_op(11, &[x, y])
    }
    pub fn line_to(&mut self, x: f32, y: f32) -> &mut Self {
        self.path_op(12, &[x, y])
    }
    pub fn quad_to(&mut self, cx: f32, cy: f32, x: f32, y: f32) -> &mut Self {
        self.path_op(13, &[cx, cy, x, y])
    }
    pub fn cubic_to(&mut self, points: [f32; 6]) -> &mut Self {
        self.path_op(14, &points)
    }
    pub fn close_path(&mut self) -> &mut Self {
        self.path_op(15, &[])
    }
    fn consume(&mut self, op: u32, color: Color, args: &[f32]) -> &mut Self {
        assert!(self.path, "begin a path first");
        assert!(self.path_point, "path needs a move_to");
        self.path = false;
        self.push(op, color, args)
    }
    pub fn fill_path(&mut self, color: Color) -> &mut Self {
        self.consume(16, color, &[])
    }
    pub fn stroke_path(&mut self, color: Color, width: f32) -> &mut Self {
        assert!(width > 0., "stroke width must be positive");
        self.consume(17, color, &[width])
    }
    pub fn clip_path(&mut self) -> &mut Self {
        self.consume(20, Color(0), &[])
    }
    pub fn line(&mut self, from: [f32; 2], to: [f32; 2], color: Color, width: f32) -> &mut Self {
        assert!(width > 0., "stroke width must be positive");
        self.push(18, color, &[from[0], from[1], to[0], to[1], width])
    }
    /// Single-line text uses the native system font. Position is the top-left of the text box.
    pub fn text(
        &mut self,
        position: [f32; 2],
        size: f32,
        color: Color,
        text: impl Into<String>,
    ) -> &mut Self {
        assert!(size > 0.);
        let text = text.into();
        assert!(
            !text.contains(['\0', '\r', '\n']),
            "drawing text must be a single line without NUL"
        );
        let text: Rc<str> = Rc::from(text);
        self.push(19, color, &[position[0], position[1], size]);
        self.commands.last_mut().unwrap().text = Bytes::of(&text);
        self.strings.push(text);
        self
    }
    fn validate(&self) {
        assert_eq!(self.depth, 0, "unbalanced drawing save");
        assert!(!self.path, "unconsumed drawing path");
    }
    pub(crate) fn view(&self) -> DrawingView {
        DrawingView {
            width: self.width,
            height: self.height,
            commands: self.commands.as_ptr(),
            len: self.commands.len(),
        }
    }
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum PointerPhase {
    Down,
    Move,
    Up,
    Cancel,
    Hover,
    Leave,
    Wheel,
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum PointerKind {
    Unknown,
    Mouse,
    Touch,
    Pen,
}
#[derive(Clone, Copy, Debug)]
pub struct PointerEvent {
    pub phase: PointerPhase,
    pub pointer_id: u64,
    pub x: f32,
    pub y: f32,
    pub buttons: u32,
    pub modifiers: u32,
    pub kind: PointerKind,
    pub timestamp: f64,
    pub pressure: Option<f32>,
    pub scroll_x: f32,
    pub scroll_y: f32,
}
pub(crate) struct CanvasState {
    pub drawing: Rc<Drawing>,
    handler: Rc<RefCell<dyn FnMut(PointerEvent)>>,
    active: BTreeSet<u64>,
}
impl Ui {
    /// A native retained canvas. Supply native controls for equivalent accessible interaction.
    #[track_caller]
    pub fn canvas(
        &mut self,
        label: impl Into<String>,
        read: impl Fn() -> Drawing + 'static,
        handler: impl FnMut(PointerEvent) + 'static,
    ) -> Element {
        let label = label.into();
        assert!(!label.trim().is_empty(), "canvas needs an accessible label");
        let element = self.create(
            8,
            Some(self.parent),
            Style::default(),
            String::new(),
            label,
            false,
            None,
        );
        let id = element.id;
        let weak = element.inner.clone();
        let handler: Rc<RefCell<dyn FnMut(PointerEvent)>> = Rc::new(RefCell::new(handler));
        let observer = effect(move || {
            let drawing = Rc::new(read());
            drawing.validate();
            if let Some(inner) = weak.upgrade() {
                let mut inner = inner.borrow_mut();
                let Some(node) = inner.nodes.get_mut(&id) else {
                    return;
                };
                let dimensions_changed = node.canvas.as_ref().is_none_or(|old| {
                    old.drawing.width != drawing.width || old.drawing.height != drawing.height
                });
                let active = node.canvas.take().map(|c| c.active).unwrap_or_default();
                let layout = node.layout;
                node.canvas = Some(CanvasState {
                    drawing: drawing.clone(),
                    handler: handler.clone(),
                    active,
                });
                if dimensions_changed {
                    inner.tree.mark_dirty(layout).unwrap();
                }
                inner.pending.push(OwnedCommand {
                    op: 7,
                    id,
                    drawing: Some(drawing),
                    ..Default::default()
                });
            }
        });
        element.retain(observer);
        element
    }
}
/// # Safety
/// App must be live on its owning thread; this function cannot be called during a callback.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_pointer(
    app: *mut Ui,
    id: u32,
    phase: u32,
    pointer_id: u64,
    x: f32,
    y: f32,
    buttons: u32,
    modifiers: u32,
) -> i32 {
    pointer(
        app,
        id,
        phase,
        pointer_id,
        x,
        y,
        buttons,
        modifiers,
        PointerKind::Unknown,
        0.,
        None,
        0.,
        0.,
    )
}
#[allow(clippy::too_many_arguments)]
unsafe fn pointer(
    app: *mut Ui,
    id: u32,
    phase: u32,
    pointer_id: u64,
    x: f32,
    y: f32,
    buttons: u32,
    modifiers: u32,
    kind: PointerKind,
    timestamp: f64,
    pressure: Option<f32>,
    scroll_x: f32,
    scroll_y: f32,
) -> i32 {
    boundary(app, |ui| {
        if !x.is_finite() || !y.is_finite() || buttons > 7 || modifiers > 15 {
            return Err("invalid pointer event".into());
        }
        let phase = match phase {
            0 => PointerPhase::Down,
            1 => PointerPhase::Move,
            2 => PointerPhase::Up,
            3 => PointerPhase::Cancel,
            4 => PointerPhase::Hover,
            5 => PointerPhase::Leave,
            6 => PointerPhase::Wheel,
            _ => return Err("invalid pointer phase".into()),
        };
        let (handler, event) = {
            let mut inner = ui.inner.borrow_mut();
            if inner.dispatcher.is_closing() {
                return Ok(());
            }
            if inner.covered(id) && phase != PointerPhase::Cancel {
                return Ok(());
            }
            let Some(frame) = inner.previous.get(&id).copied() else {
                return Ok(());
            };
            let mut ancestor = Some(id);
            while let Some(i) = ancestor {
                let Some(n) = inner.nodes.get(&i) else {
                    return Ok(());
                };
                if (n.hidden || (n.appearance.mask & 128 != 0 && n.appearance.enabled == 0))
                    && phase != PointerPhase::Cancel
                {
                    return Ok(());
                }
                ancestor = n.parent;
            }
            let canvas = inner
                .nodes
                .get_mut(&id)
                .and_then(|n| n.canvas.as_mut())
                .ok_or("not a canvas")?;
            let scale =
                (frame.width / canvas.drawing.width).min(frame.height / canvas.drawing.height);
            let terminal = matches!(phase, PointerPhase::Up | PointerPhase::Cancel);
            if terminal && !canvas.active.remove(&pointer_id) {
                return Ok(());
            }
            if scale <= 0. && !terminal {
                return Ok(());
            }
            let scale = if scale > 0. { scale } else { 1. };
            let x = (x - (frame.width - canvas.drawing.width * scale) / 2.) / scale;
            let y = (y - (frame.height - canvas.drawing.height * scale) / 2.) / scale;
            if phase == PointerPhase::Down {
                if x < 0. || y < 0. || x > canvas.drawing.width || y > canvas.drawing.height {
                    return Ok(());
                }
                if canvas.active.len() >= 32 || !canvas.active.insert(pointer_id) {
                    return Ok(());
                }
            }
            if matches!(
                phase,
                PointerPhase::Move | PointerPhase::Up | PointerPhase::Cancel
            ) && !terminal
                && !canvas.active.contains(&pointer_id)
            {
                return Ok(());
            }
            if matches!(phase, PointerPhase::Up | PointerPhase::Cancel) {
                canvas.active.remove(&pointer_id);
            }
            (
                canvas.handler.clone(),
                PointerEvent {
                    phase,
                    pointer_id,
                    x,
                    y,
                    buttons,
                    modifiers,
                    kind,
                    timestamp,
                    pressure,
                    scroll_x: scroll_x / scale,
                    scroll_y: scroll_y / scale,
                },
            )
        };
        if let Ok(mut handler) = handler.try_borrow_mut() {
            handler(event);
        }
        Ok(())
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn drawing_rejects_invalid_geometry_and_ambiguous_paths() {
        for invalid in [0, 1, 2, 3, 4] {
            assert!(catch_unwind(|| {
                let mut d = Drawing::new(100., 100.);
                match invalid {
                    0 => {
                        d.fill_rect([0., 0., f32::NAN, 4.], Color(0));
                    }
                    1 => {
                        d.restore();
                    }
                    2 => {
                        d.begin_path().line_to(2., 3.);
                    }
                    3 => {
                        d.begin_path()
                            .move_to(0., 0.)
                            .fill_rect([0., 0., 2., 2.], Color(0));
                    }
                    _ => {
                        d.save();
                        d.validate();
                    }
                }
            })
            .is_err());
        }
    }
    #[test]
    fn retained_strings_survive_cloning_and_pointer_coordinates_use_contain() {
        let events = Rc::new(RefCell::new(Vec::new()));
        let received = events.clone();
        let mut ui = Ui::new("canvas", "dev.eidos.canvas", 200., 200.);
        let element = ui.canvas(
            "Accessible chart",
            || {
                let mut d = Drawing::new(100., 50.);
                d.text([1., 2.], 14., Color(0xffffffff), "Hello 🌍");
                d
            },
            move |event| received.borrow_mut().push(event),
        );
        element.style(|| Style {
            width: Some(200.),
            height: Some(200.),
            ..Default::default()
        });
        let mut commands = Commands::default();
        assert_eq!(unsafe { eidos_ui_updates(&mut ui, &mut commands) }, 1);
        let command = unsafe { std::slice::from_raw_parts(commands.data, commands.len) }
            .iter()
            .find(|c| c.op == 7)
            .unwrap();
        let text = unsafe { (*command.drawing.commands).text };
        assert_eq!(
            unsafe {
                std::str::from_utf8(std::slice::from_raw_parts(text.data, text.len)).unwrap()
            },
            "Hello 🌍"
        );
        let mut frames = Frames::default();
        assert_eq!(
            unsafe {
                eidos_ui_layout(&mut ui, 200., 200., None, std::ptr::null_mut(), &mut frames)
            },
            1
        );
        assert_eq!(
            unsafe { eidos_ui_pointer(&mut ui, element.id, 0, 1, 100., 10., 1, 0) },
            1
        );
        assert!(events.borrow().is_empty());
        assert_eq!(
            unsafe { eidos_ui_pointer(&mut ui, element.id, 0, 1, 100., 100., 1, 0) },
            1
        );
        assert_eq!((events.borrow()[0].x, events.borrow()[0].y), (50., 25.));
        assert_eq!(
            unsafe { eidos_ui_pointer(&mut ui, element.id, 2, 1, 220., 200., 0, 0) },
            1
        );
        assert_eq!(events.borrow().len(), 2);
        remove_nodes(&ui.inner, element.id);
        assert_eq!(
            unsafe { eidos_ui_pointer(&mut ui, element.id, 0, 1, 100., 100., 1, 0) },
            1
        );
    }
    #[test]
    fn text_is_single_line_and_strokes_require_positive_width() {
        for text in ["one\ntwo", "one\rtwo", "nul\0"] {
            assert!(catch_unwind(|| {
                Drawing::new(100., 100.).text([0., 0.], 14., Color(0), text);
            })
            .is_err());
        }
        assert!(catch_unwind(|| {
            Drawing::new(100., 100.).stroke_rect([0., 0., 2., 2.], Color(0), 0.);
        })
        .is_err());
        assert!(catch_unwind(|| {
            Drawing::new(100., 100.).line([0., 0.], [1., 1.], Color(0), 0.);
        })
        .is_err());
    }
    #[test]
    fn canvas_shrinks_to_leave_phone_controls_inside_viewport() {
        unsafe extern "C" fn measure(_: *mut c_void, _: u32, width: f32, _: f32) -> UiSize {
            UiSize {
                width: width.max(0.),
                height: 44.,
            }
        }
        let mut ui = Ui::new("Canvas", "dev.eidos.canvas", 320., 480.);
        ui.column(
            Style {
                grow: 1.,
                shrink: 1.,
                gap: 8.,
                padding: 12.,
                ..Default::default()
            },
            |ui| {
                ui.text(|| "Drawing controls".into());
                ui.canvas("Chart", || Drawing::new(800., 600.), |_| {})
                    .style(|| Style {
                        grow: 1.,
                        shrink: 1.,
                        ..Default::default()
                    });
                ui.button("Previous", || {});
                ui.button("Next", || {});
            },
        );
        let mut frames = Frames::default();
        assert_eq!(
            unsafe {
                eidos_ui_layout(
                    &mut ui,
                    320.,
                    480.,
                    Some(measure),
                    std::ptr::null_mut(),
                    &mut frames,
                )
            },
            1
        );
        let inner = ui.inner.borrow();
        let canvas = inner
            .nodes
            .iter()
            .find(|(_, node)| node.kind == 8)
            .unwrap()
            .0;
        assert!(
            inner.previous[canvas].height > 0. && inner.previous[canvas].height < 600.,
            "{:?}",
            inner.previous
        );
        for frame in inner.previous.values() {
            assert!(frame.x >= 0. && frame.x + frame.width <= 320.01);
            assert!(frame.y >= 0. && frame.y + frame.height <= 480.01);
        }
    }
}

/// # Safety
/// App and bytes are valid on the owning UI thread, outside borrowed batches.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_pointer_v2(app: *mut Ui, bytes: Bytes) -> i32 {
    if bytes.data.is_null() || bytes.len != 72 {
        return boundary(app, |_| Err("invalid pointer payload length".into()));
    }
    let b = std::slice::from_raw_parts(bytes.data, bytes.len);
    let word = |n| u32::from_le_bytes(b[n..n + 4].try_into().unwrap());
    let wide = |n| u64::from_le_bytes(b[n..n + 8].try_into().unwrap());
    let number = |n| f32::from_bits(word(n));
    let time = f64::from_bits(wide(24));
    let pressure = number(52);
    let sx = number(56);
    let sy = number(60);
    if word(0) != 1
        || word(12) > 3
        || word(48) > 1
        || word(64) != 0
        || word(68) != 0
        || !time.is_finite()
        || time < 0.
        || !pressure.is_finite()
        || !(0. ..=1.).contains(&pressure)
        || (word(48) == 0 && pressure != 0.)
        || !sx.is_finite()
        || !sy.is_finite()
        || (word(8) != 6 && (sx != 0. || sy != 0.))
    {
        return boundary(app, |_| Err("invalid pointer payload".into()));
    }
    pointer(
        app,
        word(4),
        word(8),
        wide(16),
        number(32),
        number(36),
        word(40),
        word(44),
        match word(12) {
            1 => PointerKind::Mouse,
            2 => PointerKind::Touch,
            3 => PointerKind::Pen,
            _ => PointerKind::Unknown,
        },
        time,
        if word(48) == 1 { Some(pressure) } else { None },
        sx,
        sy,
    )
}

#[cfg(test)]
mod interaction_tests {
    use super::*;
    #[test]
    fn cancel_retires_disabled_collapsed_contact_and_duplicate_down_is_ignored() {
        let mut ui = Ui::new("Pointer", "dev.eidos.pointer", 100., 100.);
        let phases = Rc::new(RefCell::new(Vec::new()));
        let out = phases.clone();
        let element = ui.canvas(
            "Canvas",
            || Drawing::new(100., 100.),
            move |event| out.borrow_mut().push(event.phase),
        );
        ui.inner.borrow_mut().previous.insert(
            element.id,
            Frame {
                id: element.id,
                x: 0.,
                y: 0.,
                width: 100.,
                height: 100.,
            },
        );
        unsafe {
            assert_eq!(
                eidos_ui_pointer(&mut ui, element.id, 0, 3, 20., 20., 1, 0),
                1
            );
            assert_eq!(
                eidos_ui_pointer(&mut ui, element.id, 0, 3, 20., 20., 1, 0),
                1
            );
        }
        {
            let mut inner = ui.inner.borrow_mut();
            inner.previous.get_mut(&element.id).unwrap().width = 0.;
            let node = inner.nodes.get_mut(&element.id).unwrap();
            node.appearance.mask |= 128;
            node.appearance.enabled = 0;
        }
        assert_eq!(
            unsafe { eidos_ui_pointer(&mut ui, element.id, 3, 3, 0., 0., 0, 0) },
            1
        );
        assert_eq!(
            *phases.borrow(),
            vec![PointerPhase::Down, PointerPhase::Cancel]
        );
        assert!(ui.inner.borrow().nodes[&element.id]
            .canvas
            .as_ref()
            .unwrap()
            .active
            .is_empty());
        assert_eq!(unsafe { eidos_ui_pointer_v2(&mut ui, Bytes::default()) }, 0);
    }
}
