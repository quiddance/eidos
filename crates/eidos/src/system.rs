//! Scoped, asynchronous operating-system services.
use super::*;

const WINDOWS_SELECT_ALL_AND_COPY: u32 = 11;
const TEXT_LIMIT: usize = 1024 * 1024;
const PREFERENCE_LIMIT: usize = 64 * 1024;
const FILE_LIMIT: usize = 16 * 1024 * 1024;
const FILE_NAME_LIMIT: usize = 255;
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
    OpenFile = 7,
    ExportFile = 8,
    Alert = 9,
    Confirm = 10,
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
/// A selected file copied into memory; no persistent filesystem permission is retained.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct SelectedFile {
    pub name: String,
    pub bytes: Vec<u8>,
}
/// A native informational dialog owned by this host.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Alert {
    pub title: String,
    pub message: String,
    pub acknowledge: String,
}
impl Alert {
    pub fn new(title: impl Into<String>, message: impl Into<String>) -> Self {
        Self {
            title: title.into(),
            message: message.into(),
            acknowledge: "OK".into(),
        }
    }
}
/// A native confirmation with cancellation as the default action.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Confirmation {
    pub title: String,
    pub message: String,
    pub accept: String,
    pub cancel: String,
}
impl Confirmation {
    pub fn new(title: impl Into<String>, message: impl Into<String>) -> Self {
        Self {
            title: title.into(),
            message: message.into(),
            accept: "Continue".into(),
            cancel: "Cancel".into(),
        }
    }
}
fn dialog_payload(
    title: &str,
    message: &str,
    accept: &str,
    cancel: &str,
    confirmation: bool,
) -> Result<Vec<u8>, SystemError> {
    let single_line = |value: &str| {
        !value
            .chars()
            .any(|c| c.is_control() || matches!(c, '\u{2028}' | '\u{2029}'))
    };
    if title.len() > 256
        || !single_line(title)
        || message.len() > 16 * 1024
        || message
            .chars()
            .any(|c| c.is_control() && c != '\n' && c != '\t')
        || accept.is_empty()
        || accept.len() > 128
        || !single_line(accept)
        || (confirmation && cancel.is_empty())
        || cancel.len() > 128
        || !single_line(cancel)
    {
        return Err(error(
            SystemErrorKind::InvalidInput,
            "invalid dialog title, message, or button label",
        ));
    }
    let mut bytes = 1u32.to_le_bytes().to_vec();
    for value in [title, message, accept, cancel] {
        bytes.extend((value.len() as u32).to_le_bytes());
        bytes.extend(value.as_bytes());
    }
    Ok(bytes)
}
enum Response {
    Capabilities(SystemCapabilities),
    Text(Option<String>),
    File(SelectedFile),
    Unit,
    Confirmation(bool),
}
type Callback = Box<dyn FnOnce(Result<Response, SystemError>)>;
struct Owner {
    scope: Scope,
    alive: Rc<Cell<bool>>,
}
struct Pending {
    operation: SystemOperation,
    max_file_bytes: usize,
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
    pub fn alert(
        &self,
        dialog: Alert,
        callback: impl FnOnce(Result<(), SystemError>) + 'static,
    ) -> Result<SystemRequest, SystemError> {
        let payload = dialog_payload(
            &dialog.title,
            &dialog.message,
            &dialog.acknowledge,
            "",
            false,
        )?;
        self.request(
            SystemOperation::Alert,
            payload,
            String::new(),
            Box::new(move |result| {
                callback(result.map(|response| match response {
                    Response::Unit => (),
                    _ => unreachable!(),
                }))
            }),
        )
    }
    pub fn confirm(
        &self,
        dialog: Confirmation,
        callback: impl FnOnce(Result<bool, SystemError>) + 'static,
    ) -> Result<SystemRequest, SystemError> {
        let payload = dialog_payload(
            &dialog.title,
            &dialog.message,
            &dialog.accept,
            &dialog.cancel,
            true,
        )?;
        self.request(
            SystemOperation::Confirm,
            payload,
            String::new(),
            Box::new(move |result| {
                callback(result.map(|response| match response {
                    Response::Confirmation(value) => value,
                    _ => unreachable!(),
                }))
            }),
        )
    }
    fn request(
        &self,
        operation: SystemOperation,
        text: Vec<u8>,
        label: String,
        callback: Callback,
    ) -> Result<SystemRequest, SystemError> {
        self.request_wire(operation as u32, operation, text, label, callback)
    }

    /// Select the entire [label](Ui::selectable_text) in WinUI and copy the
    /// selection. The text stays selected. Other platforms return
    /// [Unsupported](SystemErrorKind::Unsupported) without queuing a request.
    pub fn windows_select_all_and_copy(
        &self,
        label: &Element,
        callback: impl FnOnce(Result<(), SystemError>) + 'static,
    ) -> Result<SystemRequest, SystemError> {
        if !cfg!(any(windows, test)) {
            return Err(error(SystemErrorKind::Unsupported, "requires WinUI"));
        }
        let inner = self
            .inner
            .upgrade()
            .ok_or_else(|| error(SystemErrorKind::Closed, "application is closed"))?;
        if !self.inner.ptr_eq(&label.inner)
            || !inner
                .borrow()
                .nodes
                .get(&label.id)
                .is_some_and(|node| node.kind == 2 && node.checked)
        {
            return Err(error(
                SystemErrorKind::InvalidInput,
                "expected a live selectable label in this host",
            ));
        }
        // The selection command shares the clipboard write response format.
        self.request_wire(
            WINDOWS_SELECT_ALL_AND_COPY,
            SystemOperation::WriteClipboardText,
            label.id.to_le_bytes().to_vec(),
            String::new(),
            Box::new(move |result| callback(result.map(|_| ()))),
        )
    }

    fn request_wire(
        &self,
        wire_kind: u32,
        operation: SystemOperation,
        text: Vec<u8>,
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
                max_file_bytes: if operation == SystemOperation::OpenFile {
                    u32::from_le_bytes(text[..4].try_into().unwrap()) as usize
                } else {
                    0
                },
                operation,
                owner: self.owner.clone(),
                callback,
            },
        );
        state.pending.push(OwnedCommand {
            op: 9,
            id,
            kind: wire_kind,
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
            Vec::new(),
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
            text.into_bytes(),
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
            text.into_bytes(),
            label,
            Box::new(move |r| {
                callback(r.map(|r| match r {
                    Response::Unit => (),
                    _ => unreachable!(),
                }))
            }),
        )
    }
    /// Read one user-selected file into memory, bounded by `max_bytes` (1..=16 MiB).
    pub fn open_file(
        &self,
        max_bytes: usize,
        callback: impl FnOnce(Result<SelectedFile, SystemError>) + 'static,
    ) -> Result<SystemRequest, SystemError> {
        if !(1..=FILE_LIMIT).contains(&max_bytes) {
            return Err(error(
                SystemErrorKind::InvalidInput,
                "file limit must be between 1 byte and 16 MiB",
            ));
        }
        self.request(
            SystemOperation::OpenFile,
            (max_bytes as u32).to_le_bytes().to_vec(),
            String::new(),
            Box::new(move |result| {
                callback(result.map(|response| match response {
                    Response::File(file) => file,
                    _ => unreachable!(),
                }))
            }),
        )
    }
    /// Export bytes through the platform file picker using a portable suggested basename.
    pub fn export_file(
        &self,
        name: impl Into<String>,
        bytes: Vec<u8>,
        callback: impl FnOnce(Result<(), SystemError>) + 'static,
    ) -> Result<SystemRequest, SystemError> {
        let name = name.into();
        validate_export_name(&name)?;
        if bytes.len() > FILE_LIMIT {
            return Err(error(SystemErrorKind::InvalidInput, "file exceeds 16 MiB"));
        }
        let mut payload = bytes;
        let length = payload.len();
        let header = 4 + name.len();
        payload.resize(length + header, 0);
        payload.copy_within(0..length, header);
        payload[..4].copy_from_slice(&(name.len() as u32).to_le_bytes());
        payload[4..header].copy_from_slice(name.as_bytes());
        self.request(
            SystemOperation::ExportFile,
            payload,
            String::new(),
            Box::new(move |result| {
                callback(result.map(|response| match response {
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
fn selected_name(name: &str) -> bool {
    !name.is_empty()
        && name != "."
        && name != ".."
        && name.len() <= FILE_NAME_LIMIT
        && !name.contains(['\0', '/', '\\'])
}
pub(super) fn validate_export_name(name: &str) -> Result<(), SystemError> {
    let base = name.split('.').next().unwrap_or("").to_uppercase();
    let device = matches!(
        base.as_str(),
        "CON" | "PRN" | "AUX" | "NUL" | "CONIN$" | "CONOUT$"
    ) || ["COM", "LPT"].iter().any(|prefix| {
        base.strip_prefix(*prefix).is_some_and(|suffix| {
            matches!(
                suffix,
                "1" | "2" | "3" | "4" | "5" | "6" | "7" | "8" | "9" | "¹" | "²" | "³"
            )
        })
    });
    if !selected_name(name)
        || name
            .chars()
            .any(|c| c.is_control() || ":*?\"<>|".contains(c))
        || name.ends_with(['.', ' '])
        || device
    {
        return Err(error(
            SystemErrorKind::InvalidInput,
            "export requires a portable file basename",
        ));
    }
    Ok(())
}
fn response_limit(operation: SystemOperation, status: u32) -> usize {
    if operation == SystemOperation::OpenFile && status == 0 {
        FILE_LIMIT + FILE_NAME_LIMIT + 4
    } else {
        TEXT_LIMIT
    }
}
fn decode_file(bytes: &[u8], maximum: usize) -> Result<Response, SystemError> {
    let malformed = || {
        error(
            SystemErrorKind::Failed,
            "malformed or oversized native file response",
        )
    };
    let header: [u8; 4] = bytes.get(..4).ok_or_else(malformed)?.try_into().unwrap();
    let end = 4usize
        .checked_add(u32::from_le_bytes(header) as usize)
        .ok_or_else(malformed)?;
    let name =
        std::str::from_utf8(bytes.get(4..end).ok_or_else(malformed)?).map_err(|_| malformed())?;
    let data = bytes.get(end..).ok_or_else(malformed)?;
    if !selected_name(name) || data.len() > maximum {
        return Err(malformed());
    }
    Ok(Response::File(SelectedFile {
        name: name.into(),
        bytes: data.to_vec(),
    }))
}
fn decode(operation: SystemOperation, status: u32, bytes: &[u8]) -> Result<Response, SystemError> {
    let malformed = || error(SystemErrorKind::Failed, "malformed native service response");
    if bytes.len() > response_limit(operation, status) {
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
            8 => SystemErrorKind::Busy,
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
        SystemOperation::Confirm if status == 0 && bytes.len() == 4 => {
            match u32::from_le_bytes(bytes.try_into().unwrap()) {
                0 => Ok(Response::Confirmation(false)),
                1 => Ok(Response::Confirmation(true)),
                _ => Err(malformed()),
            }
        }
        SystemOperation::Confirm => Err(malformed()),
        SystemOperation::OpenFile if status == 0 => decode_file(bytes, FILE_LIMIT),
        SystemOperation::OpenFile => Err(malformed()),
        SystemOperation::Capabilities if status == 0 && bytes.len() == 8 => {
            let mask = u64::from_le_bytes(bytes.try_into().unwrap());
            if mask & !0x7fe != 0 {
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
        let limit = if pending.operation == SystemOperation::OpenFile && status == 0 {
            pending.max_file_bytes + FILE_NAME_LIMIT + 4
        } else {
            TEXT_LIMIT
        };
        let result = if payload.len > limit || (payload.len != 0 && payload.data.is_null()) {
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
            if pending.operation == SystemOperation::OpenFile && status == 0 {
                decode_file(bytes, pending.max_file_bytes)
            } else {
                decode(pending.operation, status, bytes)
            }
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
    fn selection_copy_requires_a_live_local_selectable_label() {
        let mut ui = Ui::new("Test", "dev.eidos.test", 100., 100.);
        let mut peer = Ui::new("Peer", "dev.eidos.peer", 100., 100.);
        let system = ui.system();
        let ordinary = ui.text(|| "ordinary".into());
        let foreign = peer.selectable_text(|| "foreign".into());
        assert_eq!(ordinary.id, foreign.id);
        let mounted = signal(true);
        let show = mounted.clone();
        let handle = Rc::new(RefCell::new(None));
        let slot = handle.clone();
        ui.show_when(
            move || show.get(),
            move |ui| {
                slot.replace(Some(ui.selectable_text(|| "stale".into())));
            },
        );
        let stale = handle.take().unwrap();
        mounted.set(false);
        for target in [&ordinary, &foreign, &stale] {
            assert_eq!(
                system
                    .windows_select_all_and_copy(target, |_| panic!())
                    .err()
                    .unwrap()
                    .kind,
                SystemErrorKind::InvalidInput
            );
        }
        assert!(ui.inner.borrow().services.pending.is_empty());
    }

    #[test]
    fn selection_copy_sends_only_id_and_scopes_native_replies() {
        let app = app();
        let system = unsafe { (*app).system() };
        let label = unsafe { (*app).selectable_text(|| "line one\nline two".into()) };
        for (status, bytes, expected) in [
            (0, &[][..], Ok(())),
            (4, &[][..], Err(SystemErrorKind::Denied)),
            (6, &[][..], Err(SystemErrorKind::InvalidInput)),
            (0, &b"unexpected"[..], Err(SystemErrorKind::Failed)),
        ] {
            let seen = Rc::new(RefCell::new(None));
            let sink = seen.clone();
            let request = system
                .windows_select_all_and_copy(&label, move |result| {
                    assert!(sink.replace(Some(result.map_err(|e| e.kind))).is_none());
                })
                .unwrap();
            unsafe {
                {
                    let inner = (*app).inner.borrow();
                    let command = inner.pending.last().unwrap();
                    assert_eq!((command.op, command.kind, command.id), (9, 11, request.id));
                    assert_eq!(command.text, label.id.to_le_bytes());
                    assert!(command.label.is_empty());
                }
                assert_eq!(reply(app, request.id, status, bytes), 1);
                assert_eq!(reply(app, request.id, 0, &[]), 1);
            }
            assert_eq!(seen.take(), Some(expected));
        }
        let request = system
            .windows_select_all_and_copy(&label, |_| panic!("cancelled"))
            .unwrap();
        request.cancel();
        unsafe {
            assert_eq!(reply(app, request.id, 0, &[]), 1);
            eidos_ui_destroy(app);
        }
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
    #[test]
    fn file_wire_preserves_binary_bytes_and_requested_bounds() {
        let app = app();
        let system = unsafe { (*app).system() };
        let observed = Rc::new(RefCell::new(None));
        let result = observed.clone();
        let request = system
            .open_file(3, move |file| *result.borrow_mut() = Some(file))
            .unwrap();
        unsafe {
            let command = (*app)
                .inner
                .borrow()
                .pending
                .iter()
                .find(|c| c.op == 9)
                .unwrap()
                .text
                .clone();
            assert_eq!(command, 3u32.to_le_bytes());
            let mut file = 5u32.to_le_bytes().to_vec();
            file.extend_from_slice(b"a:b.x");
            file.extend_from_slice(&[0, 255, 1]);
            assert_eq!(reply(app, request.id, 0, &file), 1);
            assert_eq!(
                *observed.borrow(),
                Some(Ok(SelectedFile {
                    name: "a:b.x".into(),
                    bytes: vec![0, 255, 1]
                }))
            );
            let request = system
                .open_file(2, |result| {
                    assert_eq!(result.unwrap_err().kind, SystemErrorKind::Failed)
                })
                .unwrap();
            assert_eq!(reply(app, request.id, 0, &file), 1);
            let export = system
                .export_file(
                    "data.bin",
                    vec![0, 255, 1],
                    |result| assert!(result.is_ok()),
                )
                .unwrap();
            let command = (*app)
                .inner
                .borrow()
                .pending
                .iter()
                .find(|c| c.op == 9 && c.id == export.id)
                .unwrap()
                .text
                .clone();
            assert_eq!(&command[..4], &8u32.to_le_bytes());
            assert_eq!(&command[4..12], b"data.bin");
            assert_eq!(&command[12..], &[0, 255, 1]);
            assert_eq!(reply(app, export.id, 0, &[]), 1);
            eidos_ui_destroy(app);
        }
    }
    #[test]
    fn file_response_exceeds_text_limit_without_relaxing_other_operations() {
        let app = app();
        let system = unsafe { (*app).system() };
        let size = TEXT_LIMIT + 1;
        let request = system
            .open_file(size, move |result| {
                let file = result.unwrap();
                assert_eq!(file.name, "x");
                assert_eq!(file.bytes.len(), size);
                assert!(file.bytes.iter().all(|byte| *byte == 255));
            })
            .unwrap();
        let mut payload = vec![255; size + 5];
        payload[..4].copy_from_slice(&1u32.to_le_bytes());
        payload[4] = b'x';
        unsafe {
            assert_eq!(reply(app, request.id, 0, &payload), 1);
            let text = system
                .read_clipboard_text(|result| {
                    assert_eq!(result.unwrap_err().kind, SystemErrorKind::Failed);
                })
                .unwrap();
            assert_eq!(reply(app, text.id, 0, &payload), 1);
            eidos_ui_destroy(app);
        }
        let Response::Capabilities(caps) =
            decode(SystemOperation::Capabilities, 0, &0x1feu64.to_le_bytes()).unwrap()
        else {
            panic!("capabilities");
        };
        assert!(caps.supports(SystemOperation::OpenFile));
        assert!(caps.supports(SystemOperation::ExportFile));
        assert!(decode(SystemOperation::Capabilities, 0, &0x800u64.to_le_bytes()).is_err());
        for bit in [0x200u64, 0x400] {
            assert!(decode(SystemOperation::Capabilities, 0, &bit.to_le_bytes()).is_ok());
        }
    }
    #[test]
    fn file_inputs_and_replies_reject_invalid_names_limits_and_truncation() {
        let app = app();
        let system = unsafe { (*app).system() };
        for maximum in [0, FILE_LIMIT + 1, usize::MAX] {
            assert_eq!(
                system.open_file(maximum, |_| {}).err().unwrap().kind,
                SystemErrorKind::InvalidInput
            );
        }
        for name in [
            "", ".", "..", "../x", "a/b", "a\\b", "a:b", "name.", "name ", "CON", "nul.txt",
            "COM1.log", "LPT²", "a\0b",
        ] {
            assert_eq!(
                system.export_file(name, vec![], |_| {}).err().unwrap().kind,
                SystemErrorKind::InvalidInput,
                "{name:?}"
            );
        }
        assert!(system
            .export_file("data.bin", vec![0; FILE_LIMIT + 1], |_| {})
            .is_err());
        for malformed in [
            vec![],
            vec![1, 0, 0],
            vec![255, 255, 255, 255],
            vec![1, 0, 0, 0, 255],
            vec![1, 0, 0, 0, 0],
            vec![1, 0, 0, 0, b'/'],
        ] {
            let request = system
                .open_file(16, |result| {
                    assert_eq!(result.unwrap_err().kind, SystemErrorKind::Failed)
                })
                .unwrap();
            unsafe {
                assert_eq!(reply(app, request.id, 0, &malformed), 1);
            }
        }
        let busy = system
            .open_file(16, |result| {
                assert_eq!(result.unwrap_err().kind, SystemErrorKind::Busy)
            })
            .unwrap();
        unsafe {
            assert_eq!(reply(app, busy.id, 8, b"picker busy"), 1);
        }
        let cancelled = system
            .open_file(16, |result| {
                assert_eq!(result.unwrap_err().kind, SystemErrorKind::Cancelled)
            })
            .unwrap();
        unsafe {
            assert_eq!(reply(app, cancelled.id, 2, b"cancelled"), 1);
            let scoped = system
                .open_file(16, |_| panic!("cancelled callback"))
                .unwrap();
            scoped.cancel();
            assert_eq!(
                eidos_ui_service_result(
                    app,
                    scoped.id,
                    0,
                    Bytes {
                        data: std::ptr::null(),
                        len: usize::MAX
                    }
                ),
                1
            );
            eidos_ui_destroy(app);
        }
    }
}

#[cfg(test)]
mod dialog_tests {
    use super::*;
    #[test]
    fn dialogs_encode_interleaved_lengths_and_validate_text() {
        let bytes =
            dialog_payload("Title", "Message\nwith\ttabs\u{2028}", "OK", "", false).unwrap();
        assert_eq!(&bytes[..8], &[1, 0, 0, 0, 5, 0, 0, 0]);
        assert_eq!(&bytes[8..13], b"Title");
        for title in ["bad\n", "bad\u{2029}"] {
            assert!(dialog_payload(title, "", "OK", "", false).is_err());
        }
        for message in ["bad\0", "bad\r", "bad\u{7f}"] {
            assert!(dialog_payload("", message, "OK", "", false).is_err());
        }
        assert!(dialog_payload("", "", "", "Cancel", true).is_err());
        assert!(dialog_payload("", "", "Continue", "", true).is_err());
        assert!(dialog_payload("", &"x".repeat(16385), "OK", "", false).is_err());
    }
    #[test]
    fn confirmation_responses_distinguish_dismissal_and_malformed_data() {
        assert!(matches!(
            decode(SystemOperation::Confirm, 0, &0u32.to_le_bytes()),
            Ok(Response::Confirmation(false))
        ));
        assert!(matches!(
            decode(SystemOperation::Confirm, 0, &1u32.to_le_bytes()),
            Ok(Response::Confirmation(true))
        ));
        for bytes in [vec![], vec![1], 2u32.to_le_bytes().to_vec(), vec![0; 5]] {
            assert!(decode(SystemOperation::Confirm, 0, &bytes).is_err());
        }
        assert!(matches!(
            decode(SystemOperation::Alert, 0, &[]),
            Ok(Response::Unit)
        ));
        assert!(decode(SystemOperation::Alert, 1, &[]).is_err());
    }
}
