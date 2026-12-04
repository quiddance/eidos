//! Shared reactive state and native-measured flex layout, exposed through `eidos.h`.
pub mod reactive;
use reactive::{Id, Reactive};
use std::{
    cell::RefCell,
    collections::{BTreeMap, BTreeSet, VecDeque},
    ffi::{c_char, c_void, CStr, CString},
    panic::{catch_unwind, AssertUnwindSafe},
    rc::Rc,
    thread::{self, ThreadId},
};
use taffy::prelude::*;
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct EidosSize {
    pub width: f32,
    pub height: f32,
}
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct EidosRect {
    pub x: f32,
    pub y: f32,
    pub width: f32,
    pub height: f32,
}
#[repr(C)]
#[derive(Clone, Copy)]
pub struct EidosStyle {
    pub gap: f32,
    pub padding: f32,
    pub grow: f32,
    pub width: f32,
    pub height: f32,
}
pub type EidosMeasure = unsafe extern "C" fn(*mut c_void, u32, f32, f32) -> EidosSize;
struct UiNode {
    kind: u32,
    layout: NodeId,
    text: CString,
}
pub struct EidosApp {
    graph: Reactive,
    names: BTreeMap<String, (Id, bool)>,
    nodes: BTreeMap<u32, UiNode>,
    tree: TaffyTree<u32>,
    root: Option<NodeId>,
    updates: Rc<RefCell<Vec<(u32, String)>>>,
    dirty: VecDeque<u32>,
    queued: BTreeSet<u32>,
    error: CString,
    result: CString,
    owner: ThreadId,
    batch: usize,
}
impl Default for EidosApp {
    fn default() -> Self {
        Self {
            graph: Reactive::default(),
            names: BTreeMap::new(),
            nodes: BTreeMap::new(),
            tree: TaffyTree::new(),
            root: None,
            updates: Rc::new(RefCell::new(Vec::new())),
            dirty: VecDeque::new(),
            queued: BTreeSet::new(),
            error: CString::default(),
            result: CString::default(),
            owner: thread::current().id(),
            batch: 0,
        }
    }
}
#[derive(Clone)]
enum Part {
    Text(String),
    Value(Id),
}
impl EidosApp {
    fn template(&self, text: &str) -> Result<Vec<Part>, String> {
        let mut parts = Vec::new();
        let mut rest = text;
        while let Some(start) = rest.find('{') {
            if start > 0 {
                parts.push(Part::Text(rest[..start].into()));
            }
            rest = &rest[start + 1..];
            let end = rest.find('}').ok_or("unclosed interpolation")?;
            let name = &rest[..end];
            let id = self
                .names
                .get(name)
                .ok_or_else(|| format!("unknown value {name}"))?
                .0;
            parts.push(Part::Value(id));
            rest = &rest[end + 1..];
        }
        if !rest.is_empty() {
            parts.push(Part::Text(rest.into()));
        }
        Ok(parts)
    }
    fn sync(&mut self) -> Result<(), String> {
        for (id, value) in self.updates.borrow_mut().drain(..) {
            let node = self.nodes.get_mut(&id).ok_or("unknown node")?;
            let text = CString::new(value).map_err(|_| "embedded NUL")?;
            if node.text != text {
                node.text = text;
                self.tree
                    .mark_dirty(node.layout)
                    .map_err(|e| e.to_string())?;
                if self.queued.insert(id) {
                    self.dirty.push_back(id);
                }
            }
        }
        Ok(())
    }
}
fn render(parts: &[Part], g: &mut Reactive) -> String {
    let mut s = String::new();
    for p in parts {
        match p {
            Part::Text(t) => s.push_str(t),
            Part::Value(id) => s.push_str(&g.get(*id)),
        }
    }
    s
}
unsafe fn string<'a>(s: *const c_char) -> Result<&'a str, String> {
    if s.is_null() {
        return Err("null string".into());
    }
    CStr::from_ptr(s)
        .to_str()
        .map_err(|_| "invalid UTF-8".into())
}
fn boundary<T: Default>(
    app: *mut EidosApp,
    f: impl FnOnce(&mut EidosApp) -> Result<T, String>,
) -> T {
    if app.is_null() {
        return T::default();
    }
    let app = unsafe { &mut *app };
    if app.owner != thread::current().id() {
        return T::default();
    }
    match catch_unwind(AssertUnwindSafe(|| f(app))) {
        Ok(Ok(v)) => v,
        Ok(Err(e)) => {
            app.error = CString::new(e).unwrap_or_default();
            T::default()
        }
        Err(_) => {
            app.error = CString::new("runtime panic").unwrap();
            T::default()
        }
    }
}
#[no_mangle]
pub extern "C" fn eidos_create() -> *mut EidosApp {
    catch_unwind(|| Box::into_raw(Box::new(EidosApp::default()))).unwrap_or(std::ptr::null_mut())
}
/// # Safety
/// Non-null pointers must be valid; app must be live, exclusively accessed on its creating
/// thread. Strings must be NUL-terminated, outputs writable, and callbacks must not reenter.
#[no_mangle]
pub unsafe extern "C" fn eidos_destroy(app: *mut EidosApp) {
    if !app.is_null() && (*app).owner == thread::current().id() {
        let _ = catch_unwind(AssertUnwindSafe(|| drop(Box::from_raw(app))));
    }
}
/// # Safety
/// Non-null pointers must be valid; app must be live, exclusively accessed on its creating
/// thread. Strings must be NUL-terminated, outputs writable, and callbacks must not reenter.
#[no_mangle]
pub unsafe extern "C" fn eidos_last_error(app: *mut EidosApp) -> *const c_char {
    boundary(app, |a| Ok(a.error.as_ptr()))
}
/// # Safety
/// Non-null pointers must be valid; app must be live, exclusively accessed on its creating
/// thread. Strings must be NUL-terminated, outputs writable, and callbacks must not reenter.
#[no_mangle]
pub unsafe extern "C" fn eidos_signal(
    app: *mut EidosApp,
    name: *const c_char,
    value: *const c_char,
) -> i32 {
    boundary(app, |a| {
        let name = string(name)?;
        if name.is_empty() || a.names.contains_key(name) {
            return Err("duplicate or empty value name".into());
        }
        let id = a.graph.signal(string(value)?);
        a.names.insert(name.into(), (id, true));
        Ok(1)
    })
}
/// # Safety
/// Non-null pointers must be valid; app must be live, exclusively accessed on its creating
/// thread. Strings must be NUL-terminated, outputs writable, and callbacks must not reenter.
#[no_mangle]
pub unsafe extern "C" fn eidos_computed(
    app: *mut EidosApp,
    name: *const c_char,
    text: *const c_char,
) -> i32 {
    boundary(app, |a| {
        let name = string(name)?;
        if name.is_empty() || a.names.contains_key(name) {
            return Err("duplicate or empty value name".into());
        }
        let parts = a.template(string(text)?)?;
        let id = a.graph.computed(move |g| render(&parts, g));
        a.names.insert(name.into(), (id, false));
        Ok(1)
    })
}
/// # Safety
/// Non-null pointers must be valid; app must be live, exclusively accessed on its creating
/// thread. Strings must be NUL-terminated, outputs writable, and callbacks must not reenter.
#[no_mangle]
pub unsafe extern "C" fn eidos_set(
    app: *mut EidosApp,
    name: *const c_char,
    value: *const c_char,
) -> i32 {
    boundary(app, |a| {
        let &(id, writable) = a.names.get(string(name)?).ok_or("unknown signal")?;
        if !writable {
            return Err("computed value is read-only".into());
        }
        a.graph.set(id, string(value)?);
        a.sync()?;
        Ok(1)
    })
}
/// # Safety
/// Non-null pointers must be valid; app must be live, exclusively accessed on its creating
/// thread. Strings must be NUL-terminated, outputs writable, and callbacks must not reenter.
#[no_mangle]
pub unsafe extern "C" fn eidos_get(app: *mut EidosApp, name: *const c_char) -> *const c_char {
    boundary(app, |a| {
        let id = a.names.get(string(name)?).ok_or("unknown value")?.0;
        a.result = CString::new(a.graph.get(id)).map_err(|_| "embedded NUL")?;
        Ok(a.result.as_ptr())
    })
}
/// # Safety
/// Non-null pointers must be valid; app must be live, exclusively accessed on its creating
/// thread. Strings must be NUL-terminated, outputs writable, and callbacks must not reenter.
#[no_mangle]
pub unsafe extern "C" fn eidos_action(
    app: *mut EidosApp,
    action: u32,
    name: *const c_char,
    arg: *const c_char,
) -> i32 {
    boundary(app, |a| {
        let &(id, writable) = a.names.get(string(name)?).ok_or("unknown signal")?;
        if !writable {
            return Err("computed value is read-only".into());
        }
        let old = a.graph.get(id);
        let value = match action {
            0 => string(arg)?.to_owned(),
            1 => {
                let old: f64 = old.parse().map_err(|_| "signal is not numeric")?;
                let step: f64 = string(arg)?
                    .parse()
                    .map_err(|_| "increment is not numeric")?;
                let next = old + step;
                if !next.is_finite() {
                    return Err("non-finite increment".into());
                }
                next.to_string()
            }
            2 => match old.as_str() {
                "true" => "false".into(),
                "false" => "true".into(),
                _ => return Err("signal is not boolean".into()),
            },
            _ => return Err("unknown action".into()),
        };
        a.graph.set(id, value);
        a.sync()?;
        Ok(1)
    })
}
/// # Safety
/// Non-null pointers must be valid; app must be live, exclusively accessed on its creating
/// thread. Strings must be NUL-terminated, outputs writable, and callbacks must not reenter.
#[no_mangle]
pub unsafe extern "C" fn eidos_begin_batch(app: *mut EidosApp) -> i32 {
    boundary(app, |a| {
        a.graph.begin_batch();
        a.batch += 1;
        Ok(1)
    })
}
/// # Safety
/// Non-null pointers must be valid; app must be live, exclusively accessed on its creating
/// thread. Strings must be NUL-terminated, outputs writable, and callbacks must not reenter.
#[no_mangle]
pub unsafe extern "C" fn eidos_end_batch(app: *mut EidosApp) -> i32 {
    boundary(app, |a| {
        if a.batch == 0 {
            return Err("unbalanced batch".into());
        }
        a.batch -= 1;
        a.graph.end_batch();
        a.sync()?;
        Ok(1)
    })
}
/// # Safety
/// Non-null pointers must be valid; app must be live, exclusively accessed on its creating
/// thread. Strings must be NUL-terminated, outputs writable, and callbacks must not reenter.
#[no_mangle]
pub unsafe extern "C" fn eidos_node(
    app: *mut EidosApp,
    id: u32,
    parent: i32,
    kind: u32,
    text: *const c_char,
    s: EidosStyle,
) -> i32 {
    boundary(app, |a| {
        if a.nodes.contains_key(&id) || kind > 5 || parent < -1 {
            return Err("invalid node".into());
        }
        for v in [s.gap, s.padding, s.grow, s.width, s.height] {
            if !v.is_finite() {
                return Err("non-finite style".into());
            }
        }
        if s.gap < 0. || s.padding < 0. || s.grow < 0. {
            return Err("negative spacing or grow".into());
        }
        let parent = if parent >= 0 {
            if a.nodes.get(&(parent as u32)).ok_or("unknown parent")?.kind >= 2 {
                return Err("leaf cannot have children".into());
            }
            Some(
                a.nodes
                    .get(&(parent as u32))
                    .ok_or("unknown parent")?
                    .layout,
            )
        } else {
            if a.root.is_some() {
                return Err("multiple roots".into());
            }
            None
        };
        let parts = a.template(string(text)?)?;
        let dimension = |x: f32| {
            if x < 0. {
                Dimension::auto()
            } else {
                Dimension::length(x)
            }
        };
        let style = Style {
            display: Display::Flex,
            flex_direction: if kind == 1 {
                FlexDirection::Row
            } else {
                FlexDirection::Column
            },
            gap: Size {
                width: LengthPercentage::length(s.gap),
                height: LengthPercentage::length(s.gap),
            },
            padding: Rect {
                left: LengthPercentage::length(s.padding),
                right: LengthPercentage::length(s.padding),
                top: LengthPercentage::length(s.padding),
                bottom: LengthPercentage::length(s.padding),
            },
            flex_grow: s.grow,
            flex_shrink: 0.,
            size: Size {
                width: dimension(s.width),
                height: dimension(s.height),
            },
            ..Default::default()
        };
        let node = if kind >= 2 {
            a.tree.new_leaf_with_context(style, id)
        } else {
            a.tree.new_leaf(style)
        }
        .map_err(|e| e.to_string())?;
        if let Some(p) = parent {
            a.tree.add_child(p, node).map_err(|e| e.to_string())?;
        } else {
            a.root = Some(node);
        }
        a.nodes.insert(
            id,
            UiNode {
                kind,
                layout: node,
                text: CString::default(),
            },
        );
        let updates = a.updates.clone();
        a.graph
            .effect(move |g| updates.borrow_mut().push((id, render(&parts, g))));
        a.sync()?;
        if a.queued.insert(id) {
            a.dirty.push_back(id);
        }
        Ok(1)
    })
}
/// # Safety
/// Non-null pointers must be valid; app must be live, exclusively accessed on its creating
/// thread. Strings must be NUL-terminated, outputs writable, and callbacks must not reenter.
#[no_mangle]
pub unsafe extern "C" fn eidos_text(app: *mut EidosApp, id: u32) -> *const c_char {
    boundary(app, |a| {
        Ok(a.nodes.get(&id).ok_or("unknown node")?.text.as_ptr())
    })
}
/// # Safety
/// Non-null pointers must be valid; app must be live, exclusively accessed on its creating
/// thread. Strings must be NUL-terminated, outputs writable, and callbacks must not reenter.
#[no_mangle]
pub unsafe extern "C" fn eidos_poll_dirty(app: *mut EidosApp, id: *mut u32) -> i32 {
    boundary(app, |a| {
        if id.is_null() {
            return Err("null output".into());
        }
        if let Some(value) = a.dirty.pop_front() {
            a.queued.remove(&value);
            *id = value;
            Ok(1)
        } else {
            Ok(0)
        }
    })
}
/// # Safety
/// App must be null or live and exclusively accessed on its creating thread.
#[no_mangle]
pub unsafe extern "C" fn eidos_invalidate_measurements(app: *mut EidosApp) -> i32 {
    boundary(app, |a| {
        for node in a.nodes.values().filter(|node| node.kind >= 2) {
            a.tree.mark_dirty(node.layout).map_err(|e| e.to_string())?;
        }
        Ok(1)
    })
}

/// # Safety
/// Non-null pointers must be valid; app must be live, exclusively accessed on its creating
/// thread. Strings must be NUL-terminated, outputs writable, and callbacks must not reenter.
#[no_mangle]
pub unsafe extern "C" fn eidos_layout(
    app: *mut EidosApp,
    width: f32,
    height: f32,
    measure: Option<EidosMeasure>,
    context: *mut c_void,
) -> i32 {
    boundary(app, |a| {
        if !width.is_finite() || !height.is_finite() || width < 0. || height < 0. {
            return Err("invalid viewport".into());
        }
        let root = a.root.ok_or("missing root")?;
        a.tree
            .compute_layout_with_measure(
                root,
                Size {
                    width: AvailableSpace::Definite(width),
                    height: AvailableSpace::Definite(height),
                },
                |known, available, _, ctx, _| {
                    let constraint = |known: Option<f32>, available: AvailableSpace| {
                        known.unwrap_or(match available {
                            AvailableSpace::Definite(v) => v,
                            AvailableSpace::MinContent => 0.,
                            _ => -1.,
                        })
                    };
                    let size = match (measure, ctx) {
                        (Some(f), Some(id)) => f(
                            context,
                            *id,
                            constraint(known.width, available.width),
                            constraint(known.height, available.height),
                        ),
                        _ => EidosSize::default(),
                    };
                    Size {
                        width: known.width.unwrap_or(if size.width.is_finite() {
                            size.width.max(0.)
                        } else {
                            0.
                        }),
                        height: known.height.unwrap_or(if size.height.is_finite() {
                            size.height.max(0.)
                        } else {
                            0.
                        }),
                    }
                },
            )
            .map_err(|e| e.to_string())?;
        Ok(1)
    })
}
/// # Safety
/// Non-null pointers must be valid; app must be live, exclusively accessed on its creating
/// thread. Strings must be NUL-terminated, outputs writable, and callbacks must not reenter.
#[no_mangle]
pub unsafe extern "C" fn eidos_rect(app: *mut EidosApp, id: u32, rect: *mut EidosRect) -> i32 {
    boundary(app, |a| {
        if rect.is_null() {
            return Err("null rectangle".into());
        }
        let node = a.nodes.get(&id).ok_or("unknown node")?;
        let l = a.tree.layout(node.layout).map_err(|e| e.to_string())?;
        *rect = EidosRect {
            x: l.location.x,
            y: l.location.y,
            width: l.size.width,
            height: l.size.height,
        };
        Ok(1)
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    fn c(s: &str) -> CString {
        CString::new(s).unwrap()
    }
    fn style() -> EidosStyle {
        EidosStyle {
            gap: 5.,
            padding: 10.,
            grow: 0.,
            width: -1.,
            height: -1.,
        }
    }
    unsafe extern "C" fn measure(ctx: *mut c_void, _: u32, _: f32, _: f32) -> EidosSize {
        *(ctx as *mut usize) += 1;
        EidosSize {
            width: 80.,
            height: 20.,
        }
    }
    #[test]
    fn abi_updates_layout_and_errors() {
        unsafe {
            let a = eidos_create();
            assert_eq!(
                eidos_set(std::ptr::null_mut(), c("x").as_ptr(), c("1").as_ptr()),
                0
            );
            assert_eq!(eidos_signal(a, c("count").as_ptr(), c("1").as_ptr()), 1);
            assert_eq!(eidos_signal(a, c("other").as_ptr(), c("z").as_ptr()), 1);
            assert_eq!(
                eidos_computed(a, c("label").as_ptr(), c("Count {count}").as_ptr()),
                1
            );
            assert_eq!(eidos_node(a, 0, -1, 0, c("").as_ptr(), style()), 1);
            let mut leaf = style();
            leaf.padding = 0.;
            assert_eq!(eidos_node(a, 1, 0, 2, c("{label}").as_ptr(), leaf), 1);
            assert_eq!(eidos_node(a, 2, 0, 2, c("{other}").as_ptr(), leaf), 1);
            assert_eq!(eidos_node(a, 3, 1, 2, c("").as_ptr(), leaf), 0);
            let mut id = 0;
            while eidos_poll_dirty(a, &mut id) != 0 {}
            assert_eq!(eidos_action(a, 1, c("count").as_ptr(), c("1").as_ptr()), 1);
            assert_eq!(eidos_poll_dirty(a, &mut id), 1);
            assert_eq!(id, 1);
            assert_eq!(eidos_poll_dirty(a, &mut id), 0);
            assert_eq!(
                CStr::from_ptr(eidos_text(a, 1)).to_str().unwrap(),
                "Count 2"
            );
            let mut calls = 0usize;
            assert_eq!(
                eidos_layout(
                    a,
                    300.,
                    200.,
                    Some(measure),
                    (&mut calls as *mut usize).cast()
                ),
                1
            );
            assert!(calls > 0);
            let mut rect = EidosRect::default();
            assert_eq!(eidos_rect(a, 1, &mut rect), 1);
            assert_eq!((rect.x, rect.y, rect.height), (10., 10., 20.));
            let before = calls;
            eidos_layout(
                a,
                300.,
                200.,
                Some(measure),
                (&mut calls as *mut usize).cast(),
            );
            assert_eq!(calls, before);
            eidos_set(a, c("count").as_ptr(), c("3").as_ptr());
            eidos_layout(
                a,
                300.,
                200.,
                Some(measure),
                (&mut calls as *mut usize).cast(),
            );
            assert!(calls > before);
            assert_eq!(eidos_end_batch(a), 0);
            assert_eq!(
                eidos_action(a, 1, c("count").as_ptr(), c("NaN").as_ptr()),
                0
            );
            assert_eq!(eidos_set(a, c("label").as_ptr(), c("x").as_ptr()), 0);
            eidos_destroy(a);
        }
    }
}

#[cfg(test)]
mod measurement_tests {
    use super::*;
    struct Measurement {
        calls: usize,
        height: f32,
    }
    unsafe extern "C" fn measure(ctx: *mut c_void, _: u32, _: f32, _: f32) -> EidosSize {
        let m = &mut *ctx.cast::<Measurement>();
        m.calls += 1;
        EidosSize {
            width: 50.,
            height: m.height,
        }
    }
    #[test]
    fn equal_state_keeps_cache_and_native_font_change_invalidates_it() {
        unsafe {
            let app = eidos_create();
            let name = CString::new("value").unwrap();
            let value = CString::new("hello").unwrap();
            let template = CString::new("{value}").unwrap();
            let empty = CString::default();
            assert_eq!(eidos_signal(app, name.as_ptr(), value.as_ptr()), 1);
            let style = EidosStyle {
                gap: 0.,
                padding: 0.,
                grow: 0.,
                width: -1.,
                height: -1.,
            };
            assert_eq!(eidos_node(app, 0, -1, 0, empty.as_ptr(), style), 1);
            assert_eq!(eidos_node(app, 1, 0, 2, template.as_ptr(), style), 1);
            let mut m = Measurement {
                calls: 0,
                height: 20.,
            };
            let ctx = (&mut m as *mut Measurement).cast();
            assert_eq!(eidos_layout(app, 200., 200., Some(measure), ctx), 1);
            let before = m.calls;
            assert_eq!(eidos_set(app, name.as_ptr(), value.as_ptr()), 1);
            assert_eq!(eidos_layout(app, 200., 200., Some(measure), ctx), 1);
            assert_eq!(m.calls, before);
            m.height = 40.;
            assert_eq!(eidos_invalidate_measurements(app), 1);
            assert_eq!(eidos_layout(app, 200., 200., Some(measure), ctx), 1);
            assert!(m.calls > before);
            let mut rect = EidosRect::default();
            assert_eq!(eidos_rect(app, 1, &mut rect), 1);
            assert_eq!(rect.height, 40.);
            eidos_destroy(app);
        }
    }
}
