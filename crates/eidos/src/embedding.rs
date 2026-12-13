use super::*;

const MAX_PAYLOAD: usize = 1024 * 1024;
type Receiver = dyn Fn(&[u8]) -> Result<(), String>;

pub(super) struct SnapshotHandler {
    scope: Scope,
    receive: Box<Receiver>,
}

/// An application-specific message sink tied to the originating surface.
#[derive(Clone)]
pub struct HostIntents(Weak<RefCell<Inner>>);
impl HostIntents {
    /// Queue a binary intent for delivery after the current native batch.
    pub fn send(&self, payload: impl AsRef<[u8]>) -> bool {
        let bytes = payload.as_ref();
        let Some(inner) = self.0.upgrade() else {
            return false;
        };
        let mut inner = inner.borrow_mut();
        if inner.dispatcher.is_closing() || bytes.len() > MAX_PAYLOAD {
            return false;
        }
        inner.pending.push(OwnedCommand {
            op: 30,
            text: bytes.to_vec(),
            ..Default::default()
        });
        true
    }
}

impl Ui {
    pub fn host_intents(&self) -> HostIntents {
        HostIntents(Rc::downgrade(&self.inner))
    }
    /// Register one receiver for this surface. Validate the full snapshot before
    /// updating signals. The receiver is removed when its scope unmounts.
    pub fn on_snapshot(&self, receive: impl Fn(&[u8]) -> Result<(), String> + 'static) {
        let mut inner = self.inner.borrow_mut();
        assert!(
            inner.snapshot.is_none(),
            "surface already has a snapshot receiver"
        );
        let scope = Scope::new();
        let weak = Rc::downgrade(&self.inner);
        scope.run(|| {
            on_cleanup(move || {
                if let Some(inner) = weak.upgrade() {
                    let handler = inner.borrow_mut().snapshot.take();
                    drop(handler);
                }
            })
        });
        inner.snapshot = Some(Rc::new(SnapshotHandler {
            scope,
            receive: Box::new(receive),
        }));
    }
}

/// # Safety
/// Use a live app on its UI thread. Nonempty input must remain readable for the call.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_snapshot(app: *mut Ui, payload: Bytes) -> i32 {
    boundary(app, |ui| {
        if payload.len > MAX_PAYLOAD || (payload.len != 0 && payload.data.is_null()) {
            return Err("invalid host snapshot".into());
        }
        let handler = {
            let inner = ui.inner.borrow();
            if inner.dispatcher.is_closing() {
                return Err("surface is closed".into());
            }
            inner
                .snapshot
                .clone()
                .ok_or("surface has no snapshot receiver")?
        };
        let bytes = if payload.len == 0 {
            &[]
        } else {
            std::slice::from_raw_parts(payload.data, payload.len)
        };
        handler.scope.run(|| batch(|| (handler.receive)(bytes)))
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    fn surface(title: &'static str) -> Ui {
        let mut ui = Ui::new(title, "dev.example.surfaces", 320., 100.);
        let value = signal(String::from(title));
        let output = value.clone();
        let intents = ui.host_intents();
        ui.on_snapshot(move |bytes| {
            let text = std::str::from_utf8(bytes).map_err(|e| e.to_string())?;
            value.set(text.to_owned());
            assert!(intents.send(bytes));
            Ok(())
        });
        ui.text(move || output.get());
        ui
    }
    extern "C" fn first() -> *mut Ui {
        create_app(|| surface("first"))
    }
    extern "C" fn second() -> *mut Ui {
        create_app(|| surface("second"))
    }
    #[test]
    fn two_factories_isolate_updates_and_teardown() {
        unsafe {
            let (a, b) = (first(), second());
            let mut batch = Commands::default();
            for app in [a, b] {
                assert_eq!(eidos_ui_updates(app, &mut batch), 1);
            }
            assert_eq!(eidos_ui_snapshot(a, Bytes::of("one")), 1);
            assert_eq!(eidos_ui_updates(b, &mut batch), 1);
            assert_eq!(batch.len, 0);
            assert_eq!(eidos_ui_updates(a, &mut batch), 1);
            let cmds = std::slice::from_raw_parts(batch.data, batch.len);
            assert!(cmds.iter().any(|cmd| cmd.op == 2));
            assert!(cmds.iter().any(|cmd| cmd.op == 30
                && std::slice::from_raw_parts(cmd.text.data, cmd.text.len) == b"one"));
            let sink = (*a).host_intents();
            assert_eq!(eidos_ui_lifecycle(a, 5), 1);
            assert_eq!(eidos_ui_snapshot(a, Bytes::of("late")), 0);
            assert!(!sink.send(b"late"));
            eidos_ui_destroy(a);
            assert!(!sink.send(b"late"));
            assert_eq!(
                eidos_ui_snapshot(
                    b,
                    Bytes {
                        data: std::ptr::null(),
                        len: 1
                    }
                ),
                0
            );
            assert_eq!(eidos_ui_snapshot(b, Bytes::of("two")), 1);
            eidos_ui_destroy(b);
        }
    }
}
