//! Mobile ABI for the development-only Gallery viewer. The native host owns
//! each pointer on its UI thread. Returned arrays live until its next call.
use crate::transport::Link;
use crate::wire::{self, Event, Input, Op, Update};
use eidos::{Bytes, Command, Commands, DrawCommand, Frame, Frames, Measure, UiSize};
use std::collections::BTreeMap;
use std::ffi::c_void;
use std::ptr;

type Wake = unsafe extern "C" fn(*mut c_void);

#[derive(Default)]
struct Surface {
    generation: Option<u64>,
    nodes: BTreeMap<u32, u32>,
    images: BTreeMap<u32, u32>,
    menus: std::collections::BTreeSet<u32>,
    shortcuts: std::collections::BTreeSet<u32>,
    pending: BTreeMap<u32, Frame>,
    measures: Vec<(u32, f32, f32)>,
    viewport: Option<(f32, f32)>,
    environment: Option<Vec<u8>>,
    foreground: bool,
    active: bool,
    scheme: u32,
}

impl Surface {
    fn initial_events(&self) -> Vec<Event> {
        let mut events = vec![Event::Lifecycle(0)];
        if let Some(env) = &self.environment {
            events.push(Event::Environment(env.clone()));
        }
        if let Some((w, h)) = self.viewport {
            events.push(Event::Viewport(w, h));
        }
        if self.foreground {
            events.push(Event::Lifecycle(1));
        }
        if self.active {
            events.push(Event::Lifecycle(3));
        }
        events
    }

    fn reset(&mut self, generation: u64, ops: &mut Vec<Op>) {
        if std::mem::take(&mut self.scheme) != 0 {
            ops.push(Op {
                op: 44,
                ..Op::default()
            });
        }
        for id in std::mem::take(&mut self.shortcuts) {
            ops.push(Op {
                op: 16,
                id,
                ..Op::default()
            });
        }
        for id in std::mem::take(&mut self.menus) {
            ops.push(Op {
                op: 20,
                id,
                ..Op::default()
            });
        }
        // IDs are monotonically allocated parent-first by Eidos. Release all
        // dependents before their parents and finally release image resources.
        for (id, kind) in std::mem::take(&mut self.nodes).into_iter().rev() {
            ops.push(Op {
                op: 1,
                id,
                kind,
                parent: -1,
                ..Op::default()
            });
        }
        for (id, kind) in std::mem::take(&mut self.images) {
            ops.push(Op {
                op: 12,
                id,
                kind,
                ..Op::default()
            });
        }
        self.pending.clear();
        self.measures.clear();
        self.generation = Some(generation);
    }

    fn apply(&mut self, updates: Vec<Update>, ops: &mut Vec<Op>) {
        for update in updates {
            if self.generation.is_some_and(|g| update.generation < g) {
                continue;
            }
            if self.generation != Some(update.generation) {
                self.reset(update.generation, ops);
            }
            for op in update.ops {
                match op.op {
                    44 => self.scheme = op.kind,
                    0 => {
                        self.nodes.insert(op.id, op.kind);
                    }
                    1 => {
                        self.nodes.remove(&op.id);
                        self.pending.remove(&op.id);
                    }
                    15 => {
                        self.shortcuts.insert(op.id);
                    }
                    16 => {
                        self.shortcuts.remove(&op.id);
                    }
                    17 => {
                        self.menus.insert(op.id);
                    }
                    20 => {
                        self.menus.remove(&op.id);
                    }
                    11 => {
                        self.images.insert(op.id, op.kind);
                    }
                    12 => {
                        self.images.remove(&op.id);
                    }
                    _ => {}
                }
                ops.push(op);
            }
            for (id, x, y, width, height) in update.frames {
                if self.nodes.contains_key(&id) {
                    self.pending.insert(
                        id,
                        Frame {
                            id,
                            x,
                            y,
                            width,
                            height,
                        },
                    );
                }
            }
            self.measures.extend(update.measures);
        }
    }

    fn measure(
        &mut self,
        mut native: impl FnMut(u32, f32, f32) -> UiSize,
    ) -> Vec<(u32, f32, f32, f32, f32)> {
        let mut sizes = Vec::new();
        for (id, w, h) in self.measures.drain(..) {
            // A queued remove can overtake a measurement request.
            if self.nodes.contains_key(&id) {
                let size = native(id, w, h);
                sizes.push((id, w, h, size.width, size.height));
            }
        }
        sizes
    }
}

struct Device {
    link: Link,
    surface: Surface,
    closed: bool,
    // Own the byte and drawing buffers referenced by the command views.
    ops: Vec<Op>,
    draws: Vec<Vec<DrawCommand>>,
    commands: Vec<Command>,
    frames: Vec<Frame>,
}

impl Device {
    fn send(&mut self, events: Vec<Event>) {
        if !self.closed && self.surface.generation.is_some() && !events.is_empty() {
            self.link.send(Input {
                generation: self.surface.generation.unwrap_or(0),
                events,
            });
        }
    }
}

fn bytes(value: &'static str) -> Bytes {
    Bytes {
        data: value.as_ptr(),
        len: value.len(),
    }
}

unsafe fn copy(value: Bytes) -> Vec<u8> {
    if value.len == 0 || value.data.is_null() {
        Vec::new()
    } else {
        unsafe { std::slice::from_raw_parts(value.data, value.len) }.to_vec()
    }
}

#[no_mangle]
extern "C" fn gallery_app_create() -> *mut Device {
    Box::into_raw(Box::new(Device {
        link: Link::start(),
        surface: Surface::default(),
        closed: false,
        ops: vec![],
        draws: vec![],
        commands: vec![],
        frames: vec![],
    }))
}

#[no_mangle]
unsafe extern "C" fn gallery_ui_destroy(app: *mut Device) {
    if !app.is_null() {
        let app = unsafe { Box::from_raw(app) };
        app.link.set_waker(None);
    }
}

#[no_mangle]
extern "C" fn gallery_ui_title(_: *mut Device) -> Bytes {
    bytes("Eidos Gallery")
}

#[no_mangle]
extern "C" fn gallery_ui_identifier(_: *mut Device) -> Bytes {
    bytes(option_env!("EIDOS_GALLERY_IDENTIFIER").unwrap_or("dev.eidos.gallery"))
}

#[no_mangle]
extern "C" fn gallery_ui_initial_size(_: *mut Device) -> UiSize {
    UiSize {
        width: 390.,
        height: 844.,
    }
}

#[no_mangle]
extern "C" fn gallery_ui_last_error(_: *mut Device) -> Bytes {
    bytes("Gallery viewer error")
}

#[no_mangle]
unsafe extern "C" fn gallery_ui_set_waker(
    app: &mut Device,
    callback: Option<Wake>,
    context: *mut c_void,
) -> i32 {
    app.closed = callback.is_none();
    app.link.set_waker(callback.map(|wake| (wake, context)));
    1
}

#[no_mangle]
extern "C" fn gallery_ui_clear_waker(app: &mut Device) -> i32 {
    app.closed = true;
    app.link.set_waker(None);
    1
}

#[no_mangle]
extern "C" fn gallery_ui_updates(app: &mut Device, out: &mut Commands) -> i32 {
    let before = app.surface.generation;
    app.commands.clear();
    app.draws.clear();
    app.ops.clear();
    let mut updates = app.link.take();
    let disconnected = updates.iter().rposition(Option::is_none);
    if let Some(index) = disconnected {
        updates.drain(..=index);
        app.surface.reset(0, &mut app.ops);
        app.surface.generation = None;
    }
    app.surface
        .apply(updates.into_iter().flatten().collect(), &mut app.ops);
    if app.surface.generation.is_none() && app.surface.nodes.is_empty() {
        // Use a local text root until a complete catalog arrives.
        let message = if disconnected.is_some() {
            "Disconnected. Run Gallery with --watch to reconnect."
        } else {
            "Connecting to Gallery…"
        };
        let label = Op {
            parent: -1,
            kind: 2,
            text: message.as_bytes().to_vec(),
            ..Op::default()
        };
        app.surface.nodes.insert(label.id, label.kind);
        app.ops.push(label);
    }
    if before != app.surface.generation {
        app.send(app.surface.initial_events());
    }
    if !app.ops.is_empty() {
        app.commands = wire::views(&app.ops, &mut app.draws);
    }
    *out = Commands {
        data: app.commands.as_ptr(),
        len: app.commands.len(),
    };
    1
}

#[no_mangle]
unsafe extern "C" fn gallery_ui_layout(
    app: &mut Device,
    width: f32,
    height: f32,
    measure: Option<Measure>,
    context: *mut c_void,
    out: &mut Frames,
) -> i32 {
    let mut events = Vec::new();
    if app.surface.viewport != Some((width, height)) {
        app.surface.viewport = Some((width, height));
        events.push(Event::Viewport(width, height));
    }
    if let Some(native) = measure {
        let sizes = app
            .surface
            .measure(|id, w, h| unsafe { native(context, id, w, h) });
        if !sizes.is_empty() {
            events.push(Event::Measured(sizes));
        }
    }
    app.send(events);
    app.frames.clear();
    if app.surface.generation.is_none() {
        if let Some(&id) = app.surface.nodes.keys().next() {
            app.frames.push(Frame {
                id,
                x: 20.,
                y: (height / 2. - 22.).max(0.),
                width: (width - 40.).max(0.),
                height: 44.,
            });
        }
    }
    app.frames
        .extend(std::mem::take(&mut app.surface.pending).into_values());
    *out = Frames {
        data: app.frames.as_ptr(),
        len: app.frames.len(),
    };
    1
}

// Gallery runs in a standalone window, never an intrinsic embedded surface.
#[no_mangle]
extern "C" fn gallery_ui_layout_intrinsic(
    _: *mut Device,
    _: f32,
    _: Option<Measure>,
    _: *mut c_void,
    _: *mut Frames,
    _: *mut UiSize,
) -> i32 {
    0
}

#[no_mangle]
extern "C" fn gallery_ui_lifecycle(app: &mut Device, event: u32) -> i32 {
    match event {
        1 | 2 => app.surface.foreground = event == 1,
        3 | 4 => app.surface.active = event == 3,
        _ => {}
    }
    app.send(vec![Event::Lifecycle(event)]);
    1
}

#[no_mangle]
unsafe extern "C" fn gallery_ui_environment(app: &mut Device, payload: Bytes) -> i32 {
    let environment = unsafe { copy(payload) };
    app.surface.environment = Some(environment.clone());
    app.send(vec![Event::Environment(environment)]);
    1
}

#[no_mangle]
unsafe extern "C" fn gallery_ui_event(
    app: &mut Device,
    id: u32,
    kind: u32,
    text: Bytes,
    checked: u8,
) -> i32 {
    app.send(vec![Event::Action(
        id,
        kind,
        unsafe { copy(text) },
        checked,
    )]);
    1
}

#[no_mangle]
unsafe extern "C" fn gallery_ui_extension_event(app: &mut Device, id: u32, payload: Bytes) -> i32 {
    app.send(vec![Event::Extension(id, unsafe { copy(payload) })]);
    1
}

#[no_mangle]
extern "C" fn gallery_ui_scroll(
    app: &mut Device,
    id: u32,
    offset: f64,
    width: f32,
    height: f32,
) -> i32 {
    app.send(vec![Event::Scroll(id, offset, width, height)]);
    1
}

#[no_mangle]
extern "C" fn gallery_ui_invalidate_node(app: &mut Device, id: u32) -> i32 {
    app.send(vec![Event::InvalidateNode(id)]);
    1
}

#[no_mangle]
extern "C" fn gallery_ui_invalidate_measurements(app: &mut Device) -> i32 {
    app.send(vec![Event::Invalidate]);
    1
}

#[no_mangle]
extern "C" fn gallery_ui_pointer(
    app: &mut Device,
    id: u32,
    phase: u32,
    pointer: u64,
    x: f32,
    y: f32,
    buttons: u32,
    modifiers: u32,
) -> i32 {
    let mut data = vec![0; 72];
    for (offset, n) in [
        (0, 1),
        (4, id),
        (8, phase),
        (32, x.to_bits()),
        (36, y.to_bits()),
        (40, buttons),
        (44, modifiers),
    ] {
        data[offset..offset + 4].copy_from_slice(&n.to_le_bytes());
    }
    data[16..24].copy_from_slice(&pointer.to_le_bytes());
    app.send(vec![Event::Pointer(data)]);
    1
}

macro_rules! forward {
    ($name:ident, $event:ident) => {
        #[no_mangle]
        unsafe extern "C" fn $name(app: &mut Device, payload: Bytes) -> i32 {
            app.send(vec![Event::$event(unsafe { copy(payload) })]);
            1
        }
    };
}
forward!(gallery_ui_pointer_v2, Pointer);
forward!(gallery_ui_gesture, Gesture);
forward!(gallery_ui_focus, Focus);
forward!(gallery_ui_menu, Menu);
forward!(gallery_ui_shortcut, Shortcut);

// The viewer advertises no platform services, additional windows or menu bars.
// Dispatch only needs to schedule the normal native update drain.
macro_rules! ignore {
    ($name:ident $(, $arg:ty)*) => {
        #[no_mangle]
        extern "C" fn $name(_: *mut Device, $(_: $arg,)*) -> i32 { 1 }
    };
}
ignore!(gallery_ui_dispatch);
ignore!(gallery_ui_snapshot, Bytes);
ignore!(gallery_ui_transfer, Bytes);

ignore!(gallery_ui_host_capabilities, Bytes);
ignore!(gallery_ui_service_result, u32, u32, Bytes);

#[no_mangle]
extern "C" fn gallery_ui_window_token(_: *mut Device) -> u64 {
    0
}
#[no_mangle]
extern "C" fn gallery_window_claim(_: u64) -> *mut Device {
    ptr::null_mut()
}
#[no_mangle]
extern "C" fn gallery_window_event(_: u64, _: u32) -> i32 {
    1
}
#[no_mangle]
extern "C" fn gallery_windows_shutdown() {}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn reload_removes_children_first_and_drops_old_layout() {
        let mut surface = Surface::default();
        let mut ops = vec![];
        let create = |id| Op {
            id,
            parent: id as i32 - 1,
            ..Default::default()
        };
        surface.apply(
            vec![Update {
                generation: 1,
                ops: vec![
                    create(0),
                    create(1),
                    create(2),
                    Op {
                        op: 15,
                        id: 1,
                        ..Op::default()
                    },
                    Op {
                        op: 17,
                        id: 1,
                        ..Op::default()
                    },
                ],
                frames: vec![(0, 0., 0., 300., 400.)],
                measures: vec![(1, 1., 1.)],
            }],
            &mut ops,
        );
        ops.clear();
        surface.apply(
            vec![Update {
                generation: 2,
                ops: vec![create(0)],
                ..Update::default()
            }],
            &mut ops,
        );
        assert_eq!(
            ops.iter().map(|o| (o.op, o.id)).collect::<Vec<_>>(),
            [(16, 1), (20, 1), (1, 2), (1, 1), (1, 0), (0, 0)]
        );
        assert!(surface.pending.is_empty());
        assert!(surface.measures.is_empty());
    }

    #[test]
    fn unloading_a_themed_preview_restores_the_host_scheme() {
        let mut surface = Surface::default();
        let mut ops = Vec::new();
        surface.apply(
            vec![Update {
                generation: 1,
                ops: vec![Op {
                    op: 44,
                    kind: 2,
                    ..Op::default()
                }],
                ..Update::default()
            }],
            &mut ops,
        );
        surface.reset(2, &mut ops);
        assert_eq!(
            ops.iter().map(|c| (c.op, c.kind)).collect::<Vec<_>>(),
            [(44, 2), (44, 0)]
        );
    }

    #[test]
    fn removed_nodes_are_not_measured() {
        let mut surface = Surface::default();
        surface.apply(
            vec![Update {
                generation: 1,
                ops: vec![
                    Op {
                        id: 3,
                        ..Op::default()
                    },
                    Op {
                        op: 1,
                        id: 3,
                        ..Op::default()
                    },
                ],
                measures: vec![(3, -1., 20.)],
                ..Update::default()
            }],
            &mut Vec::new(),
        );
        assert!(surface
            .measure(|_, _, _| panic!("stale measure"))
            .is_empty());
    }
}
