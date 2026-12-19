//! Versioned binary properties and events for host-registered native controls.
use super::*;

/// A native control's binary contract. Encoding is explicit: Rust memory layouts
/// and pointers must never be copied into the payload as a serialization shortcut.
pub trait NativeExtension: 'static {
    const NAME: &'static str;
    const VERSION: u32;
    type Properties;
    type Event;
    fn encode(properties: &Self::Properties) -> Vec<u8>;
    fn decode_event(bytes: &[u8]) -> Result<Self::Event, String>;
}
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct ExtensionView {
    pub name: Bytes,
    pub version: u32,
    pub properties: Bytes,
}
pub(super) struct Snapshot {
    pub(super) name: &'static str,
    pub(super) version: u32,
    pub(super) properties: Vec<u8>,
}
impl Snapshot {
    pub(super) fn view(&self) -> ExtensionView {
        ExtensionView {
            name: Bytes::of(self.name),
            version: self.version,
            properties: Bytes {
                data: self.properties.as_ptr(),
                len: self.properties.len(),
            },
        }
    }
}
type ExtensionHandler = Rc<RefCell<dyn FnMut(&[u8]) -> Result<(), String>>>;
pub(super) struct ExtensionState {
    snapshot: Rc<Snapshot>,
    handler: ExtensionHandler,
    observes_disabled: bool,
}
pub(super) fn set_properties(
    inner: &mut Inner,
    id: u32,
    name: &'static str,
    version: u32,
    properties: Vec<u8>,
) {
    let Some(node) = inner.nodes.get_mut(&id) else {
        return;
    };
    let extension = node.native_extension.as_mut().unwrap();
    if extension.snapshot.properties == properties {
        return;
    }
    let snapshot = Rc::new(Snapshot {
        name,
        version,
        properties,
    });
    extension.snapshot = snapshot.clone();
    let layout = node.layout;
    inner.tree.mark_dirty(layout).unwrap();
    inner.pending.push(OwnedCommand {
        op: 8,
        id,
        kind: 9,
        parent: -1,
        native_extension: Some(snapshot),
        ..OwnedCommand::default()
    });
}
impl Ui {
    #[track_caller]
    pub(super) fn mount_extension(
        &mut self,
        label: String,
        snapshot: Rc<Snapshot>,
        observes_disabled: bool,
        handler: impl FnMut(&[u8]) -> Result<(), String> + 'static,
    ) -> Element {
        if snapshot.name != "dev.eidos.image" {
            let inner = self.inner.borrow();
            let parent = &inner.nodes[&self.parent];
            assert!(
                !parent.decorative && parent.kind != CONTENT_BUTTON,
                "button content cannot contain native controls"
            );
        }
        let element = self.create(
            9,
            Some(self.parent),
            Style::default(),
            String::new(),
            label,
            false,
            None,
        );
        let mut inner = self.inner.borrow_mut();
        inner
            .pending
            .iter_mut()
            .find(|c| c.op == 0 && c.id == element.id)
            .unwrap()
            .native_extension = Some(snapshot.clone());
        inner.nodes.get_mut(&element.id).unwrap().native_extension = Some(ExtensionState {
            snapshot,
            handler: Rc::new(RefCell::new(handler)),
            observes_disabled,
        });
        element
    }
    /// Mounts a native factory registered by the host under E::NAME/E::VERSION.
    /// The host must reject an unsupported factory; the core has no placeholder.
    #[track_caller]
    pub fn native<E: NativeExtension>(
        &mut self,
        label: impl Into<String>,
        properties: impl Fn() -> E::Properties + 'static,
        mut on_event: impl FnMut(E::Event) + 'static,
    ) -> Element {
        assert!(
            !E::NAME.is_empty() && !E::NAME.contains('\0') && E::VERSION > 0,
            "invalid native extension identity"
        );
        let snapshot = Rc::new(Snapshot {
            name: E::NAME,
            version: E::VERSION,
            properties: untrack(|| E::encode(&properties())),
        });
        let element = self.mount_extension(label.into(), snapshot, false, move |bytes| {
            on_event(E::decode_event(bytes)?);
            Ok(())
        });
        let weak = element.inner.clone();
        let id = element.id;
        let subscription = effect(move || {
            let properties = E::encode(&properties());
            let Some(inner) = weak.upgrade() else { return };
            set_properties(&mut inner.borrow_mut(), id, E::NAME, E::VERSION, properties);
        });
        self.inner
            .borrow_mut()
            .nodes
            .get_mut(&id)
            .unwrap()
            .effects
            .push(subscription);
        element
    }
}
/// # Safety
/// app is a live owning-thread app; payload addresses len readable bytes during this call.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_extension_event(app: *mut Ui, id: u32, payload: Bytes) -> i32 {
    boundary(app, |ui| {
        if payload.len > 0 && payload.data.is_null() {
            return Err("null extension payload".into());
        }
        let handler = {
            let inner = ui.inner.borrow();
            let node = inner
                .nodes
                .get(&id)
                .ok_or("extension event for removed node")?;
            let extension = node
                .native_extension
                .as_ref()
                .ok_or("node is not an extension")?;
            if inner.blocked(id) {
                return Ok(());
            }
            let mut ancestor = if extension.observes_disabled {
                None
            } else {
                Some(id)
            };
            while let Some(id) = ancestor {
                let node = &inner.nodes[&id];
                if node.appearance.mask & (1 << 7) != 0 && node.appearance.enabled == 0 {
                    return Ok(());
                }
                ancestor = node.parent;
            }
            extension.handler.clone()
        };
        let bytes = if payload.len == 0 {
            &[]
        } else {
            std::slice::from_raw_parts(payload.data, payload.len)
        };
        batch(|| handler.borrow_mut()(bytes))
    })
}
/// # Safety
/// app is a live owning-thread app; do not call from its measurement callback.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_invalidate_node(app: *mut Ui, id: u32) -> i32 {
    boundary(app, |ui| {
        let mut inner = ui.inner.borrow_mut();
        let layout = inner
            .nodes
            .get(&id)
            .ok_or("invalidate for removed node")?
            .layout;
        inner.tree.mark_dirty(layout).map_err(|e| e.to_string())
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    struct Counter;
    impl NativeExtension for Counter {
        const NAME: &'static str = "dev.eidos.counter";
        const VERSION: u32 = 1;
        type Properties = u32;
        type Event = u32;
        fn encode(value: &u32) -> Vec<u8> {
            value.to_le_bytes().to_vec()
        }
        fn decode_event(bytes: &[u8]) -> Result<u32, String> {
            Ok(u32::from_le_bytes(
                bytes.try_into().map_err(|_| "expected four bytes")?,
            ))
        }
    }
    #[test]
    fn native_measure_cache_invalidation_and_disabled_event_race() {
        unsafe extern "C" fn measure(context: *mut c_void, _: u32, _: f32, _: f32) -> UiSize {
            let calls = &*(context as *const Cell<usize>);
            calls.set(calls.get() + 1);
            UiSize {
                width: 25.,
                height: 20.,
            }
        }
        let enabled = signal(true);
        let style_enabled = enabled.clone();
        let value = signal(1u32);
        let seen = value.clone();
        let app = create_app(move || {
            let mut ui = Ui::new("Native", "dev.eidos.native", 100., 100.);
            ui.column(Style::default(), |ui| {
                ui.native::<Counter>("Count", || 1, move |v| seen.set(v));
            })
            .style(move || Style {
                enabled: Some(style_enabled.get()),
                ..Style::default()
            });
            ui
        });
        let calls = Cell::new(0usize);
        unsafe {
            let id = (*app)
                .inner
                .borrow()
                .nodes
                .iter()
                .find(|(_, n)| n.kind == 9)
                .unwrap()
                .0
                .to_owned();
            let mut frames = Frames::default();
            let context = &calls as *const _ as *mut c_void;
            assert_eq!(
                eidos_ui_layout(app, 100., 100., Some(measure), context, &mut frames),
                1
            );
            let first = calls.get();
            assert!(first > 0);
            eidos_ui_layout(app, 100., 100., Some(measure), context, &mut frames);
            assert_eq!(calls.get(), first);
            eidos_ui_invalidate_node(app, id);
            eidos_ui_layout(app, 100., 100., Some(measure), context, &mut frames);
            assert!(calls.get() > first);
            enabled.set(false);
            let bytes = 7u32.to_le_bytes();
            assert_eq!(
                eidos_ui_extension_event(
                    app,
                    id,
                    Bytes {
                        data: bytes.as_ptr(),
                        len: 4
                    }
                ),
                1
            );
            assert_eq!(value.get(), 1);
            eidos_ui_destroy(app);
        }
    }
    #[test]
    fn binary_properties_events_invalidation_and_removal() {
        let value = signal(1u32);
        let input = value.clone();
        let seen = value.clone();
        let app = create_app(move || {
            let mut ui = Ui::new("Native", "dev.eidos.native", 100., 100.);
            ui.native::<Counter>("Count", move || input.get(), move |v| seen.set(v));
            ui
        });
        unsafe {
            let mut commands = Commands::default();
            assert_eq!(eidos_ui_updates(app, &mut commands), 1);
            let commands = std::slice::from_raw_parts(commands.data, commands.len);
            let create = commands.iter().find(|c| c.kind == 9).unwrap();
            let id = create.id;
            assert_eq!(create.native_extension.version, 1);
            assert_eq!(
                std::slice::from_raw_parts(create.native_extension.properties.data, 4),
                &[1, 0, 0, 0]
            );
            let bytes = 42u32.to_le_bytes();
            assert_eq!(
                eidos_ui_extension_event(
                    app,
                    id,
                    Bytes {
                        data: bytes.as_ptr(),
                        len: 3
                    }
                ),
                0
            );
            assert_eq!(value.get(), 1);
            assert_eq!(
                eidos_ui_extension_event(
                    app,
                    id,
                    Bytes {
                        data: bytes.as_ptr(),
                        len: 4
                    }
                ),
                1
            );
            assert_eq!(value.get(), 42);
            let mut commands = Commands::default();
            eidos_ui_updates(app, &mut commands);
            assert_eq!(commands.len, 1);
            assert_eq!((*commands.data).op, 8);
            assert_eq!(eidos_ui_invalidate_node(app, id), 1);
            remove_nodes(&(*app).inner, id);
            assert_eq!(eidos_ui_extension_event(app, id, Bytes::default()), 0);
            assert_eq!(eidos_ui_invalidate_node(app, id), 0);
            eidos_ui_destroy(app);
        }
    }
}
