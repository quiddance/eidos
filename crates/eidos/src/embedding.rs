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
    /// Copies a message for the owning host to deliver after the current batch.
    ///
    /// Returns `false` if the surface is closing, has gone away, or the message
    /// exceeds 1 MiB. A successful return means the message was queued. Closing
    /// the host can still cancel delivery.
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
    /// Returns a sender for this surface. Capture it in a button callback to
    /// request an action from the parent app.
    pub fn host_intents(&self) -> HostIntents {
        HostIntents(Rc::downgrade(&self.inner))
    }
    /// Receives snapshots of up to 1 MiB from the parent on the UI thread.
    /// Decode and validate the borrowed bytes before writing any signals.
    /// Returning an error reports failure to the host without undoing writes.
    ///
    /// ```
    /// use eidos::{signal, Ui};
    /// let mut ui = Ui::new("Details", "com.example.details", 360., 160.);
    /// let title = signal(String::new());
    /// let incoming = title.clone();
    /// ui.on_snapshot(move |bytes| {
    ///     let label = std::str::from_utf8(bytes).map_err(|e| e.to_string())?;
    ///     if label.contains('\0') {
    ///         return Err("Invalid title".into());
    ///     }
    ///     incoming.set(label.to_owned());
    ///     Ok(())
    /// });
    /// ui.text(move || title.get());
    /// let intents = ui.host_intents();
    /// ui.button("Reload", move || { intents.send(b"reload"); });
    /// ```
    ///
    /// # Panics
    ///
    /// Panics if the surface already has a receiver. Unmounting the owning
    /// scope removes that receiver.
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
