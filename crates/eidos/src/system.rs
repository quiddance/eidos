//! Scoped, asynchronous operating-system services.
use super::*;

const TEXT_LIMIT: usize = 1024 * 1024;
const PREFERENCE_LIMIT: usize = 64 * 1024;
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(u32)]
pub enum SystemOperation {
    Capabilities = 0,
    ReadClipboardText = 1,
    WriteClipboardText = 2,
    OpenUrl = 3,
    ReadPreference = 4,
    WritePreference = 5,
    RemovePreference = 6,
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum SystemErrorKind {
    Unsupported,
    Denied,
    Cancelled,
    Unavailable,
    InvalidInput,
    Failed,
    Closed,
    Busy,
}
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct SystemError {
    pub kind: SystemErrorKind,
    pub message: String,
}
impl std::fmt::Display for SystemError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str(&self.message)
    }
}
impl std::error::Error for SystemError {}
fn error(kind: SystemErrorKind, message: &str) -> SystemError {
    SystemError {
        kind,
        message: message.into(),
    }
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct SystemCapabilities(u64);
impl SystemCapabilities {
    pub fn supports(self, operation: SystemOperation) -> bool {
        operation == SystemOperation::Capabilities || self.0 & (1 << operation as u32) != 0
    }
}
enum Response {
    Capabilities(SystemCapabilities),
    Text(Option<String>),
    Unit,
}
type Callback = Box<dyn FnOnce(Result<Response, SystemError>)>;
struct Owner {
    scope: Scope,
    alive: Rc<Cell<bool>>,
}
struct Pending {
    operation: SystemOperation,
    owner: Rc<Owner>,
    callback: Callback,
}
#[derive(Default)]
pub(super) struct Services {
    next: u32,
    closed: bool,
    pending: BTreeMap<u32, Pending>,
}
/// A UI-thread service handle owned by the scope in which it was created.
#[derive(Clone)]
pub struct System {
    inner: Weak<RefCell<Inner>>,
    owner: Rc<Owner>,
}
/// Dropping this handle leaves the request running. Cancellation suppresses its callback.
pub struct SystemRequest {
    inner: Weak<RefCell<Inner>>,
    id: u32,
}
impl SystemRequest {
    pub fn cancel(&self) {
        if let Some(inner) = self.inner.upgrade() {
            cancel(&inner, self.id);
        }
    }
}
fn cancel(inner: &Rc<RefCell<Inner>>, id: u32) {
    let removed = {
        let mut inner = inner.borrow_mut();
        let removed = inner.services.pending.remove(&id);
        if removed.is_some() {
            let before = inner.pending.len();
            inner.pending.retain(|c| !(c.op == 9 && c.id == id));
            if before == inner.pending.len() {
                inner.pending.push(OwnedCommand {
                    op: 10,
                    id,
                    ..OwnedCommand::default()
                });
            }
        }
        removed
    };
    drop(removed);
}
pub(super) fn close(ui: &Ui) {
    let ids = {
        let mut inner = ui.inner.borrow_mut();
        inner.services.closed = true;
        inner.services.pending.keys().copied().collect::<Vec<_>>()
    };
    for id in ids {
        cancel(&ui.inner, id);
    }
}
impl Ui {
    pub fn system(&self) -> System {
        let scope = Scope::new();
        let alive = Rc::new(Cell::new(true));
        let token = alive.clone();
        let weak = Rc::downgrade(&self.inner);
        scope.run(|| {
            on_cleanup(move || {
                token.set(false);
                if let Some(inner) = weak.upgrade() {
                    let ids = inner
                        .borrow()
                        .services
                        .pending
                        .iter()
                        .filter(|(_, p)| Rc::ptr_eq(&p.owner.alive, &token))
                        .map(|(id, _)| *id)
                        .collect::<Vec<_>>();
                    for id in ids {
                        cancel(&inner, id);
                    }
                }
            })
        });
        System {
            inner: Rc::downgrade(&self.inner),
            owner: Rc::new(Owner { scope, alive }),
        }
    }
}
impl System {
    fn request(
        &self,
        operation: SystemOperation,
        text: String,
        label: String,
        callback: Callback,
    ) -> Result<SystemRequest, SystemError> {
        let inner = self
            .inner
            .upgrade()
            .ok_or_else(|| error(SystemErrorKind::Closed, "application is closed"))?;
        if !self.owner.alive.get() {
            return Err(error(SystemErrorKind::Closed, "service scope is closed"));
        }
        let mut state = inner.borrow_mut();
        if state.services.closed {
            return Err(error(SystemErrorKind::Closed, "application is closing"));
        }
        if state.services.pending.len() >= 256 {
            return Err(error(
                SystemErrorKind::Busy,
                "too many pending service requests",
            ));
        }
        let id = state
            .services
            .next
            .checked_add(1)
            .ok_or_else(|| error(SystemErrorKind::Busy, "service identifiers exhausted"))?;
        state.services.next = id;
        state.services.pending.insert(
            id,
            Pending {
                operation,
                owner: self.owner.clone(),
                callback,
            },
        );
        state.pending.push(OwnedCommand {
            op: 9,
            id,
            kind: operation as u32,
            text,
            label,
            ..OwnedCommand::default()
        });
        Ok(SystemRequest {
            inner: self.inner.clone(),
            id,
        })
    }
    pub fn capabilities(
        &self,
        callback: impl FnOnce(Result<SystemCapabilities, SystemError>) + 'static,
    ) -> Result<SystemRequest, SystemError> {
        self.request(
            SystemOperation::Capabilities,
            String::new(),
            String::new(),
            Box::new(move |r| {
                callback(r.map(|r| match r {
                    Response::Capabilities(v) => v,
                    _ => unreachable!(),
                }))
            }),
        )
    }
    fn text_request(
        &self,
        operation: SystemOperation,
        text: String,
        callback: impl FnOnce(Result<Option<String>, SystemError>) + 'static,
    ) -> Result<SystemRequest, SystemError> {
        self.request(
            operation,
            text,
            String::new(),
            Box::new(move |r| {
                callback(r.map(|r| match r {
                    Response::Text(v) => v,
                    _ => unreachable!(),
                }))
            }),
        )
    }
    fn unit_request(
        &self,
        operation: SystemOperation,
        text: String,
        label: String,
        callback: impl FnOnce(Result<(), SystemError>) + 'static,
    ) -> Result<SystemRequest, SystemError> {
        self.request(
            operation,
            text,
            label,
            Box::new(move |r| {
                callback(r.map(|r| match r {
                    Response::Unit => (),
                    _ => unreachable!(),
                }))
            }),
        )
    }
    pub fn read_clipboard_text(
        &self,
        callback: impl FnOnce(Result<Option<String>, SystemError>) + 'static,
    ) -> Result<SystemRequest, SystemError> {
        self.text_request(SystemOperation::ReadClipboardText, String::new(), callback)
    }
    pub fn write_clipboard_text(
        &self,
        text: impl Into<String>,
        callback: impl FnOnce(Result<(), SystemError>) + 'static,
    ) -> Result<SystemRequest, SystemError> {
        let text = text.into();
        validate_text(&text, TEXT_LIMIT)?;
        self.unit_request(
            SystemOperation::WriteClipboardText,
            text,
            String::new(),
            callback,
        )
    }
    pub fn open_url(
        &self,
        url: impl Into<String>,
        callback: impl FnOnce(Result<(), SystemError>) + 'static,
    ) -> Result<SystemRequest, SystemError> {
        let url = url.into();
        validate_text(&url, 8192)?;
        let scheme = url.split_once(':').map(|(s, _)| s).unwrap_or("");
        if scheme.is_empty()
            || !scheme.as_bytes()[0].is_ascii_alphabetic()
            || !scheme
                .bytes()
                .all(|b| b.is_ascii_alphanumeric() || b"+.-".contains(&b))
            || url.chars().any(|c| c.is_control() || c.is_whitespace())
        {
            return Err(error(
                SystemErrorKind::InvalidInput,
                "URL requires an explicit valid scheme and no whitespace or controls",
            ));
        }
        self.unit_request(SystemOperation::OpenUrl, url, String::new(), callback)
    }
    pub fn read_preference(
        &self,
        key: impl Into<String>,
        callback: impl FnOnce(Result<Option<String>, SystemError>) + 'static,
    ) -> Result<SystemRequest, SystemError> {
        let key = key.into();
        validate_key(&key)?;
        self.text_request(SystemOperation::ReadPreference, key, callback)
    }
    pub fn write_preference(
        &self,
        key: impl Into<String>,
        value: impl Into<String>,
        callback: impl FnOnce(Result<(), SystemError>) + 'static,
    ) -> Result<SystemRequest, SystemError> {
        let key = key.into();
        let value = value.into();
        validate_key(&key)?;
        validate_text(&value, PREFERENCE_LIMIT)?;
        self.unit_request(SystemOperation::WritePreference, key, value, callback)
    }
    pub fn remove_preference(
        &self,
        key: impl Into<String>,
        callback: impl FnOnce(Result<(), SystemError>) + 'static,
    ) -> Result<SystemRequest, SystemError> {
        let key = key.into();
        validate_key(&key)?;
        self.unit_request(
            SystemOperation::RemovePreference,
            key,
            String::new(),
            callback,
        )
    }
}
fn validate_text(text: &str, limit: usize) -> Result<(), SystemError> {
    if text.len() > limit || text.contains('\0') {
        Err(error(
            SystemErrorKind::InvalidInput,
            "text exceeds its limit or contains NUL",
        ))
    } else {
        Ok(())
    }
}
fn validate_key(key: &str) -> Result<(), SystemError> {
    if key.is_empty()
        || key.len() > 128
        || !key
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || b"._-".contains(&b))
    {
        Err(error(
            SystemErrorKind::InvalidInput,
            "invalid preference key",
        ))
    } else {
        Ok(())
    }
}
fn decode(operation: SystemOperation, status: u32, bytes: &[u8]) -> Result<Response, SystemError> {
    let malformed = || error(SystemErrorKind::Failed, "malformed native service response");
    if bytes.len() > TEXT_LIMIT {
        return Err(malformed());
    }
    if status >= 2 {
        let kind = match status {
            2 => SystemErrorKind::Cancelled,
            3 => SystemErrorKind::Unsupported,
            4 => SystemErrorKind::Denied,
            5 => SystemErrorKind::Unavailable,
            6 => SystemErrorKind::InvalidInput,
            7 => SystemErrorKind::Failed,
            _ => return Err(malformed()),
        };
        let message = std::str::from_utf8(bytes).map_err(|_| malformed())?;
        if message.contains('\0') {
            return Err(malformed());
        }
        return Err(error(kind, message));
    }
    match operation {
        SystemOperation::ReadClipboardText | SystemOperation::ReadPreference => {
            if status == 1 {
                return if bytes.is_empty() {
                    Ok(Response::Text(None))
                } else {
                    Err(malformed())
                };
            }
            let text = std::str::from_utf8(bytes).map_err(|_| malformed())?;
            validate_text(
                text,
                if operation == SystemOperation::ReadPreference {
                    PREFERENCE_LIMIT
                } else {
                    TEXT_LIMIT
                },
            )
            .map_err(|_| malformed())?;
            Ok(Response::Text(Some(text.into())))
        }
        SystemOperation::Capabilities if status == 0 && bytes.len() == 8 => {
            let mask = u64::from_le_bytes(bytes.try_into().unwrap());
            if mask & !0x7e != 0 {
                return Err(malformed());
            }
            Ok(Response::Capabilities(SystemCapabilities(mask)))
        }
        SystemOperation::Capabilities => Err(malformed()),
        _ if status == 0 && bytes.is_empty() => Ok(Response::Unit),
        _ => Err(malformed()),
    }
}
/// # Safety
/// `app` is live on its owning thread. Nonempty payloads point to readable bytes.
/// Native code must defer delivery until the borrowed command batch has been released.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_service_result(
    app: *mut Ui,
    id: u32,
    status: u32,
    payload: Bytes,
) -> i32 {
    boundary(app, |ui| {
        let pending = ui.inner.borrow_mut().services.pending.remove(&id);
        let Some(pending) = pending else {
            return Ok(());
        };
        let result = if payload.len > TEXT_LIMIT || (payload.len != 0 && payload.data.is_null()) {
            Err(error(
                SystemErrorKind::Failed,
                "invalid native service payload",
            ))
        } else {
            let bytes = if payload.len == 0 {
                &[]
            } else {
                std::slice::from_raw_parts(payload.data, payload.len)
            };
            decode(pending.operation, status, bytes)
        };
        if pending.owner.alive.get() {
            pending.owner.scope.run(|| (pending.callback)(result));
        }
        Ok(())
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    fn app() -> *mut Ui {
        create_app(|| Ui::new("Services", "dev.eidos.services", 100., 100.))
    }
    unsafe fn reply(app: *mut Ui, id: u32, status: u32, bytes: &[u8]) -> i32 {
        eidos_ui_service_result(
            app,
            id,
            status,
            Bytes {
                data: bytes.as_ptr(),
                len: bytes.len(),
            },
        )
    }
    #[test]
    fn callbacks_are_once_and_can_enqueue_or_cancel_other_requests() {
        let app = app();
        let system = unsafe { (*app).system() };
        let count = Rc::new(Cell::new(0));
        let seen = count.clone();
        let follow = system.clone();
        let request = system
            .read_clipboard_text(move |result| {
                assert_eq!(result.unwrap(), Some("hello".into()));
                seen.set(seen.get() + 1);
                follow
                    .write_preference("theme", "dark", |_| {})
                    .unwrap()
                    .cancel();
            })
            .unwrap();
        let id = request.id;
        drop(request);
        unsafe {
            assert_eq!(reply(app, id, 0, b"hello"), 1);
            assert_eq!(reply(app, id, 0, b"again"), 1);
            assert_eq!(reply(app, 999, 0, b"ignored"), 1);
            assert_eq!(count.get(), 1);
            assert!((*app).inner.borrow().services.pending.is_empty());
            eidos_ui_destroy(app);
        }
    }
    #[test]
    fn owner_scope_cancels_requests_started_after_construction() {
        let app = app();
        let scope = Scope::new();
        let system = scope.run(|| unsafe { (*app).system() });
        let request = system
            .read_clipboard_text(|_| panic!("canceled callback"))
            .unwrap();
        scope.dispose();
        unsafe {
            assert!(!(*app).inner.borrow().pending.iter().any(|c| c.op == 9));
            assert_eq!(reply(app, request.id, 0, b"late"), 1);
            assert_eq!(
                system.capabilities(|_| {}).err().unwrap().kind,
                SystemErrorKind::Closed
            );
            eidos_ui_destroy(app);
        }
    }
    #[test]
    fn dispatched_cancel_and_closing_suppress_late_results() {
        let app = app();
        let system = unsafe { (*app).system() };
        let request = system
            .read_clipboard_text(|_| panic!("canceled callback"))
            .unwrap();
        unsafe {
            let mut commands = Commands::default();
            assert_eq!(eidos_ui_updates(app, &mut commands), 1);
            request.cancel();
            assert!((*app)
                .inner
                .borrow()
                .pending
                .iter()
                .any(|c| c.op == 10 && c.id == request.id));
            let other = system.capabilities(|_| panic!("closed callback")).unwrap();
            assert_eq!(eidos_ui_lifecycle(app, 5), 1);
            assert_eq!(reply(app, other.id, 0, &0x7eu64.to_le_bytes()), 1);
            assert_eq!(
                system.capabilities(|_| {}).err().unwrap().kind,
                SystemErrorKind::Closed
            );
            eidos_ui_destroy(app);
        }
    }
    #[test]
    fn malformed_results_fail_once_without_interpreting_invalid_memory() {
        let app = app();
        let system = unsafe { (*app).system() };
        for (status, bytes) in [(0, vec![0xff]), (1, vec![1]), (88, vec![]), (0, vec![0])] {
            let seen = Rc::new(Cell::new(false));
            let out = seen.clone();
            let request = system
                .read_preference("key", move |r| {
                    assert_eq!(r.unwrap_err().kind, SystemErrorKind::Failed);
                    out.set(true);
                })
                .unwrap();
            unsafe {
                assert_eq!(reply(app, request.id, status, &bytes), 1);
            }
            assert!(seen.get());
        }
        let request = system
            .capabilities(|r| assert_eq!(r.unwrap_err().kind, SystemErrorKind::Failed))
            .unwrap();
        unsafe {
            assert_eq!(
                eidos_ui_service_result(
                    app,
                    request.id,
                    0,
                    Bytes {
                        data: std::ptr::null(),
                        len: TEXT_LIMIT + 1
                    }
                ),
                1
            );
            eidos_ui_destroy(app);
        }
    }
    #[test]
    fn validates_inputs_and_bounds_pending_requests() {
        let app = app();
        let system = unsafe { (*app).system() };
        for key in ["", "a/b", "å", "has space"] {
            assert!(system.read_preference(key, |_| {}).is_err());
        }
        for url in [
            "example.com",
            "1http:foo",
            "https://host\n",
            "https://host\0",
        ] {
            assert!(system.open_url(url, |_| {}).is_err());
        }
        assert!(system
            .write_preference("key", "a".repeat(PREFERENCE_LIMIT + 1), |_| {})
            .is_err());
        assert!(system
            .write_clipboard_text("a".repeat(TEXT_LIMIT + 1), |_| {})
            .is_err());
        for _ in 0..256 {
            system.capabilities(|_| {}).unwrap();
        }
        assert_eq!(
            system.capabilities(|_| {}).err().unwrap().kind,
            SystemErrorKind::Busy
        );
        unsafe {
            eidos_ui_destroy(app);
        }
        assert_eq!(
            system.capabilities(|_| {}).err().unwrap().kind,
            SystemErrorKind::Closed
        );
    }
    #[test]
    fn response_contract_distinguishes_absence_empty_text_and_capabilities() {
        assert!(matches!(
            decode(SystemOperation::ReadClipboardText, 1, &[]),
            Ok(Response::Text(None))
        ));
        assert!(
            matches!(decode(SystemOperation::ReadPreference, 0, &[]), Ok(Response::Text(Some(s))) if s.is_empty())
        );
        assert!(decode(SystemOperation::WritePreference, 1, &[]).is_err());
        assert!(decode(SystemOperation::WritePreference, 0, b"unexpected").is_err());
        assert!(decode(SystemOperation::Capabilities, 0, &1u64.to_le_bytes()).is_err());
        let Ok(Response::Capabilities(caps)) =
            decode(SystemOperation::Capabilities, 0, &0x7eu64.to_le_bytes())
        else {
            panic!("capabilities");
        };
        assert!(caps.supports(SystemOperation::ReadPreference));
        assert_eq!(
            decode(SystemOperation::OpenUrl, 4, b"denied")
                .err()
                .unwrap()
                .kind,
            SystemErrorKind::Denied
        );
        assert!(decode(
            SystemOperation::ReadPreference,
            0,
            &vec![b'a'; PREFERENCE_LIMIT + 1]
        )
        .is_err());
    }
}
