//! Scoped canvas gestures and native copy transfers.
use super::*;

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct GestureOptions {
    pub pan: bool,
    pub pinch: bool,
    pub rotation: bool,
    pub long_press: bool,
    pub consume_wheel: bool,
    pub exclusive: bool,
}
impl GestureOptions {
    fn mask(self) -> u32 {
        self.pan as u32
            | (self.pinch as u32) << 1
            | (self.rotation as u32) << 2
            | (self.long_press as u32) << 3
    }
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum GestureKind {
    Pan,
    Pinch,
    Rotation,
    LongPress,
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum GesturePhase {
    Began,
    Changed,
    Ended,
    Cancelled,
}
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum GestureEvent {
    Capabilities(GestureOptions),
    Gesture {
        kind: GestureKind,
        phase: GesturePhase,
        timestamp: f64,
        x: f32,
        y: f32,
        scale: f32,
        rotation: f32,
    },
}
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum DragData {
    Text(String),
    Files(Vec<SelectedFile>),
}
pub type DropData = DragData;
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum TransferError {
    Unsupported,
    Unavailable,
    InvalidInput,
    TooLarge,
    Cancelled,
    Failed,
    Closed,
    Busy,
}
impl std::fmt::Display for TransferError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        write!(f, "{self:?}")
    }
}
impl std::error::Error for TransferError {}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct DropOptions {
    pub text: bool,
    pub files: bool,
    pub max_files: u32,
    pub max_bytes: u64,
}
impl Default for DropOptions {
    fn default() -> Self {
        Self {
            text: true,
            files: true,
            max_files: 16,
            max_bytes: 16 * 1024 * 1024,
        }
    }
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum TransferState {
    Idle,
    Loading,
    Complete,
    Failed(TransferError),
}
#[derive(Clone)]
pub struct GestureRegistration {
    entry: Weak<Entry>,
}
#[derive(Clone)]
pub struct DragSource {
    entry: Weak<Entry>,
}
#[derive(Clone)]
pub struct DropTarget {
    inner: Weak<RefCell<Inner>>,
    id: u32,
    entry: Weak<Entry>,
}
type GestureHandler = RefCell<Box<dyn FnMut(GestureEvent)>>;
type DropHandler = RefCell<Box<dyn FnMut(Result<DropData, TransferError>)>>;
struct Entry {
    scope: Scope,
    active: Cell<bool>,
    revision: Cell<u64>,
    op: u32,
    payload: RefCell<Vec<u8>>,
    dispatched: Cell<bool>,
    session: Cell<u64>,
    terminal: Cell<bool>,
    availability: Signal<Option<Result<(), TransferError>>>,
    state: Signal<TransferState>,
    gestures: Option<GestureHandler>,
    drops: Option<DropHandler>,
    options: DropOptions,
    gesture_active: Cell<u32>,
}
#[derive(Default)]
pub(super) struct State {
    entries: BTreeMap<(u32, u32), Rc<Entry>>,
    retired: Vec<Rc<Entry>>,
    closed: bool,
    next_revision: u64,
}
impl State {
    pub(super) fn remove(&mut self, id: u32, pending: &mut Vec<OwnedCommand>) {
        for op in [24, 26, 27] {
            if let Some(entry) = self.entries.remove(&(id, op)) {
                entry.active.set(false);
                self.retired.push(entry);
            }
        }
        pending.retain(|c| c.id != id || !(24..=29).contains(&c.op));
    }
}
fn remove_op(op: u32) -> u32 {
    match op {
        24 => 25,
        26 => 28,
        _ => 29,
    }
}
fn queue(inner: &mut Inner, id: u32, entry: &Entry) {
    inner
        .pending
        .retain(|c| !(c.id == id && (c.op == entry.op || c.op == remove_op(entry.op))));
    inner.pending.push(OwnedCommand {
        op: entry.op,
        id,
        index: 1,
        text: entry.payload.borrow().clone(),
        ..Default::default()
    });
}
fn retire(inner: &Rc<RefCell<Inner>>, id: u32, op: u32, expected: &Weak<Entry>) {
    let entry = {
        let mut inner = inner.borrow_mut();
        if !inner
            .interactions
            .entries
            .get(&(id, op))
            .is_some_and(|e| Rc::downgrade(e).ptr_eq(expected))
        {
            return;
        }
        let entry = inner.interactions.entries.remove(&(id, op));
        if let Some(entry) = &entry {
            entry.active.set(false);
            inner.pending.retain(|c| c.id != id || c.op != op);
            if entry.dispatched.get() && !inner.interactions.closed {
                inner.pending.push(OwnedCommand {
                    op: remove_op(op),
                    id,
                    ..Default::default()
                });
            }
        }
        entry
    };
    if let Some(entry) = entry {
        entry.active.set(false);
    }
}
pub(super) fn retire_removed(inner: &Rc<RefCell<Inner>>) {
    let retired = std::mem::take(&mut inner.borrow_mut().interactions.retired);
    for entry in retired {
        entry.scope.dispose();
    }
}
pub(super) fn close(inner: &Rc<RefCell<Inner>>) {
    let entries = {
        let mut inner = inner.borrow_mut();
        inner.interactions.closed = true;
        inner.pending.retain(|c| !(24..=29).contains(&c.op));
        std::mem::take(&mut inner.interactions.entries)
    };
    for entry in entries.values() {
        entry.active.set(false);
    }
    for entry in entries.into_values() {
        entry.scope.dispose();
    }
    retire_removed(inner);
}
pub(super) fn dispatched(state: &State, commands: &[OwnedCommand]) {
    for c in commands {
        if let Some(entry) = state.entries.get(&(c.id, c.op)) {
            entry.dispatched.set(true);
        }
    }
}
fn availability(entry: &Weak<Entry>) -> Memo<Option<Result<(), TransferError>>> {
    let entry = entry.clone();
    memo(move || entry.upgrade().and_then(|e| e.availability.get()))
}
impl DragSource {
    pub fn availability(&self) -> Memo<Option<Result<(), TransferError>>> {
        availability(&self.entry)
    }
}
impl GestureRegistration {
    pub fn availability(&self) -> Memo<Option<Result<(), TransferError>>> {
        availability(&self.entry)
    }
}
impl DropTarget {
    pub fn availability(&self) -> Memo<Option<Result<(), TransferError>>> {
        availability(&self.entry)
    }
    pub fn state(&self) -> Memo<TransferState> {
        let entry = self.entry.clone();
        memo(move || {
            entry
                .upgrade()
                .map_or(TransferState::Idle, |e| e.state.get())
        })
    }
    pub fn cancel(&self) {
        if let (Some(inner), Some(entry)) = (self.inner.upgrade(), self.entry.upgrade()) {
            if !entry.active.get() {
                return;
            }
            {
                let mut inner = inner.borrow_mut();
                inner.interactions.next_revision = inner
                    .interactions
                    .next_revision
                    .checked_add(1)
                    .expect("interaction revision exhausted");
                entry.revision.set(inner.interactions.next_revision);
                entry.payload.borrow_mut()[..8]
                    .copy_from_slice(&entry.revision.get().to_le_bytes());
                entry.terminal.set(true);
                queue(&mut inner, self.id, &entry);
            }
            if untrack(|| entry.state.get()) != TransferState::Idle {
                entry.state.set(TransferState::Idle);
            }
            windows::fanout(None);
        }
    }
}
fn valid_name(name: &str) -> bool {
    !name.is_empty()
        && name.len() <= 255
        && name != "."
        && name != ".."
        && !name
            .chars()
            .any(|c| c.is_control() || matches!(c, '/' | '\\' | '\u{2028}' | '\u{2029}'))
}
fn encode_data(data: &DragData) -> Result<Vec<u8>, TransferError> {
    let mut bytes = Vec::new();
    match data {
        DragData::Text(text) => {
            if text.len() > 1024 * 1024 {
                return Err(TransferError::TooLarge);
            }
            if text.contains('\0') {
                return Err(TransferError::InvalidInput);
            }
            bytes.extend(1u32.to_le_bytes());
            bytes.extend(1u32.to_le_bytes());
            bytes.extend((text.len() as u32).to_le_bytes());
            bytes.extend(text.as_bytes());
        }
        DragData::Files(files) => {
            if files.is_empty() || files.len() > 16 {
                return Err(TransferError::InvalidInput);
            }
            let mut total = 0usize;
            for file in files {
                if !valid_name(&file.name) || system::validate_export_name(&file.name).is_err() {
                    return Err(TransferError::InvalidInput);
                }
                total = total
                    .checked_add(file.bytes.len())
                    .ok_or(TransferError::TooLarge)?;
            }
            if total > 16 * 1024 * 1024 {
                return Err(TransferError::TooLarge);
            }
            bytes.extend(2u32.to_le_bytes());
            bytes.extend((files.len() as u32).to_le_bytes());
            for file in files {
                bytes.extend((file.name.len() as u32).to_le_bytes());
                bytes.extend((file.bytes.len() as u64).to_le_bytes());
                bytes.extend(file.name.as_bytes());
                bytes.extend(&file.bytes);
            }
        }
    }
    Ok(bytes)
}
impl Element {
    fn interaction(
        &self,
        op: u32,
        body: Vec<u8>,
        options: DropOptions,
        gestures: Option<GestureHandler>,
        drops: Option<DropHandler>,
    ) -> Result<Rc<Entry>, TransferError> {
        let inner = self.inner.upgrade().ok_or(TransferError::Closed)?;
        let revision = {
            let mut state = inner.borrow_mut();
            let node = state.nodes.get(&self.id).ok_or(TransferError::Closed)?;
            if node.decorative
                || (op == 24 && node.kind != 8)
                || (op != 24
                    && matches!(
                        node.kind,
                        4 | SECURE_INPUT | OTP_INPUT | OTP_DISPLAY | SEARCH_FIELD | NUMBER_FIELD
                    ))
            {
                return Err(TransferError::Unsupported);
            }
            if state.interactions.closed || state.dispatcher.is_closing() {
                return Err(TransferError::Closed);
            }
            if state.interactions.entries.contains_key(&(self.id, op)) {
                return Err(TransferError::Busy);
            }
            if state.interactions.entries.len() >= 256 {
                return Err(TransferError::Busy);
            }
            let total: usize = state
                .interactions
                .entries
                .values()
                .map(|e| e.payload.borrow().len())
                .sum();
            if total + body.len() + 8 > 32 * 1024 * 1024 {
                return Err(TransferError::Busy);
            }
            state.interactions.next_revision = state
                .interactions
                .next_revision
                .checked_add(1)
                .ok_or(TransferError::Failed)?;
            state.interactions.next_revision
        };
        let mut payload = revision.to_le_bytes().to_vec();
        payload.extend(body);
        let entry = Rc::new(Entry {
            scope: Scope::new(),
            active: Cell::new(true),
            revision: Cell::new(revision),
            op,
            payload: RefCell::new(payload),
            dispatched: Cell::new(false),
            session: Cell::new(0),
            terminal: Cell::new(false),
            availability: signal(None),
            state: signal(TransferState::Idle),
            gestures,
            drops,
            options,
            gesture_active: Cell::new(0),
        });
        let weak = self.inner.clone();
        let id = self.id;
        let expected = Rc::downgrade(&entry);
        entry.scope.run(|| {
            on_cleanup(move || {
                if let Some(inner) = weak.upgrade() {
                    retire(&inner, id, op, &expected)
                }
            })
        });
        {
            let mut inner = inner.borrow_mut();
            queue(&mut inner, self.id, &entry);
            inner
                .interactions
                .entries
                .insert((self.id, op), entry.clone());
        }
        windows::fanout(None);
        Ok(entry)
    }
    pub fn gestures(
        &self,
        options: GestureOptions,
        handler: impl FnMut(GestureEvent) + 'static,
    ) -> Result<GestureRegistration, TransferError> {
        let mut body = options.mask().to_le_bytes().to_vec();
        body.extend((options.consume_wheel as u32 | (options.exclusive as u32) << 1).to_le_bytes());
        let entry = self.interaction(
            24,
            body,
            DropOptions::default(),
            Some(RefCell::new(Box::new(handler))),
            None,
        )?;
        Ok(GestureRegistration {
            entry: Rc::downgrade(&entry),
        })
    }
    pub fn drag_source(
        &self,
        read: impl Fn() -> DragData + 'static,
    ) -> Result<DragSource, TransferError> {
        let read = Rc::new(read);
        let initial = untrack(|| read());
        let body = encode_data(&initial)?;
        let entry = self.interaction(26, body, DropOptions::default(), None, None)?;
        let weak = self.inner.clone();
        let observed = Rc::downgrade(&entry);
        let id = self.id;
        let snapshot = RefCell::new(initial);
        entry.scope.run(|| {
            effect(move || {
                let value = read();
                let Some(entry) = observed.upgrade() else {
                    return;
                };
                if !entry.active.get() || value == *snapshot.borrow() {
                    return;
                }
                let mut encoded = encode_data(&value);
                if let Some(inner) = weak.upgrade() {
                    let mut inner = inner.borrow_mut();
                    if let Ok(body) = &encoded {
                        let total: usize = inner
                            .interactions
                            .entries
                            .values()
                            .filter(|e| !Rc::ptr_eq(e, &entry))
                            .map(|e| e.payload.borrow().len())
                            .sum();
                        if total + body.len() + 8 > 32 * 1024 * 1024 {
                            encoded = Err(TransferError::Busy);
                        }
                    }
                    inner.interactions.next_revision = inner
                        .interactions
                        .next_revision
                        .checked_add(1)
                        .expect("interaction revision exhausted");
                    entry.revision.set(inner.interactions.next_revision);
                    *snapshot.borrow_mut() = value;
                    match &encoded {
                        Ok(body) => {
                            let mut payload = entry.revision.get().to_le_bytes().to_vec();
                            payload.extend(body);
                            *entry.payload.borrow_mut() = payload;
                            queue(&mut inner, id, &entry);
                        }
                        Err(_) => {
                            entry.payload.borrow_mut().clear();
                            inner
                                .pending
                                .retain(|c| c.id != id || !(26 == c.op || 28 == c.op));
                            if entry.dispatched.get() {
                                inner.pending.push(OwnedCommand {
                                    op: 28,
                                    id,
                                    ..Default::default()
                                });
                            }
                        }
                    }
                }
                let next = encoded.err().map(Err);
                if untrack(|| entry.availability.get()) != next {
                    entry.availability.set(next);
                }
            });
        });
        Ok(DragSource {
            entry: Rc::downgrade(&entry),
        })
    }
    pub fn drop_target(
        &self,
        options: DropOptions,
        handler: impl FnMut(Result<DropData, TransferError>) + 'static,
    ) -> Result<DropTarget, TransferError> {
        if (!options.text && !options.files)
            || options.max_files == 0
            || options.max_files > 16
            || options.max_bytes == 0
            || options.max_bytes > 16 * 1024 * 1024
        {
            return Err(TransferError::InvalidInput);
        }
        let mut body = (options.text as u32 | (options.files as u32) << 1)
            .to_le_bytes()
            .to_vec();
        body.extend(options.max_files.to_le_bytes());
        body.extend(options.max_bytes.to_le_bytes());
        let entry = self.interaction(
            27,
            body,
            options,
            None,
            Some(RefCell::new(Box::new(handler))),
        )?;
        Ok(DropTarget {
            inner: self.inner.clone(),
            id: self.id,
            entry: Rc::downgrade(&entry),
        })
    }
}
struct Reader<'a> {
    bytes: &'a [u8],
    offset: usize,
}
impl<'a> Reader<'a> {
    fn take(&mut self, len: usize) -> Result<&'a [u8], String> {
        let end = self
            .offset
            .checked_add(len)
            .ok_or("interaction length overflow")?;
        let value = self
            .bytes
            .get(self.offset..end)
            .ok_or("truncated interaction")?;
        self.offset = end;
        Ok(value)
    }
    fn word(&mut self) -> Result<u32, String> {
        Ok(u32::from_le_bytes(self.take(4)?.try_into().unwrap()))
    }
    fn wide(&mut self) -> Result<u64, String> {
        Ok(u64::from_le_bytes(self.take(8)?.try_into().unwrap()))
    }
}
fn decode_data(bytes: &[u8], options: DropOptions) -> Result<DropData, String> {
    let mut r = Reader { bytes, offset: 0 };
    let kind = r.word()?;
    let count = r.word()?;
    let result = match kind {
        1 => {
            if !options.text || count != 1 {
                return Err("unexpected text drop".into());
            }
            let len = r.word()? as usize;
            if len > 1024 * 1024 || len as u64 > options.max_bytes {
                return Err("text drop exceeds limit".into());
            }
            let text = std::str::from_utf8(r.take(len)?).map_err(|_| "invalid drop UTF-8")?;
            if text.contains('\0') {
                return Err("NUL in text drop".into());
            }
            DragData::Text(text.to_owned())
        }
        2 => {
            if !options.files || count == 0 || count > options.max_files || count > 16 {
                return Err("invalid file count".into());
            }
            let mut files = Vec::new();
            let mut total = 0u64;
            for _ in 0..count {
                let name_len = r.word()? as usize;
                let len = r.wide()?;
                total = total.checked_add(len).ok_or("file size overflow")?;
                if name_len > 255 || total > options.max_bytes || total > 16 * 1024 * 1024 {
                    return Err("file drop exceeds limit".into());
                }
                let name = std::str::from_utf8(r.take(name_len)?)
                    .map_err(|_| "invalid file name UTF-8")?;
                if !valid_name(name) {
                    return Err("invalid file name".into());
                }
                files.push(SelectedFile {
                    name: name.to_owned(),
                    bytes: r.take(len as usize)?.to_vec(),
                });
            }
            DragData::Files(files)
        }
        _ => return Err("unknown drop kind".into()),
    };
    if r.offset != bytes.len() {
        return Err("trailing drop data".into());
    }
    Ok(result)
}
fn error_code(value: u32) -> Result<TransferError, String> {
    Ok(match value {
        1 => TransferError::Unsupported,
        2 => TransferError::Unavailable,
        3 => TransferError::InvalidInput,
        4 => TransferError::TooLarge,
        5 => TransferError::Cancelled,
        6 => TransferError::Failed,
        7 => TransferError::Busy,
        _ => return Err("invalid transfer error".into()),
    })
}
pub(super) fn enabled(inner: &Inner, id: u32) -> bool {
    if inner.covered(id) {
        return false;
    }
    let mut current = Some(id);
    while let Some(id) = current {
        let Some(node) = inner.nodes.get(&id) else {
            return false;
        };
        if node.hidden || (node.appearance.mask & 128 != 0 && node.appearance.enabled == 0) {
            return false;
        }
        current = node.parent;
    }
    true
}
/// # Safety
/// The host owns app and payload on its UI thread, outside borrowed batches.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_transfer(app: *mut Ui, payload: Bytes) -> i32 {
    boundary(app, |ui| {
        if payload.data.is_null()
            || payload.len < 32
            || payload.len > 16 * 1024 * 1024 + 16 * 267 + 40
        {
            return Err("invalid transfer event length".into());
        }
        let bytes = std::slice::from_raw_parts(payload.data, payload.len);
        let mut r = Reader { bytes, offset: 0 };
        if r.word()? != 1 {
            return Err("invalid transfer version".into());
        }
        let id = r.word()?;
        let revision = r.wide()?;
        let session = r.wide()?;
        let state = r.word()?;
        let error = r.word()?;
        if id == 0
            || revision == 0
            || state > 4
            || error > 7
            || ((state >= 3) != (session == 0))
            || ((state == 0 || state == 1) && error != 0)
            || (state == 2 && error == 0)
            || (state != 1 && payload.len != 32)
        {
            return Err("invalid transfer header".into());
        }
        let op = if state == 3 { 26 } else { 27 };
        let entry = {
            let inner = ui.inner.borrow();
            if inner.interactions.closed || inner.dispatcher.is_closing() {
                return Ok(());
            }
            inner.interactions.entries.get(&(id, op)).cloned()
        };
        let Some(entry) = entry else { return Ok(()) };
        if !entry.active.get() || entry.revision.get() != revision {
            return Ok(());
        }
        if state >= 3 {
            let next = Some(if error == 0 {
                Ok(())
            } else {
                Err(error_code(error)?)
            });
            if untrack(|| entry.availability.get()) != next {
                entry.availability.set(next);
            }
            return Ok(());
        }
        let result = if state == 1 {
            Some(Ok(decode_data(&bytes[32..], entry.options)?))
        } else if state == 2 {
            Some(Err(error_code(error)?))
        } else {
            None
        };
        if session < entry.session.get()
            || (session == entry.session.get() && entry.terminal.get())
            || !enabled(&ui.inner.borrow(), id)
        {
            return Ok(());
        }
        if session > entry.session.get() {
            entry.session.set(session);
            entry.terminal.set(false);
        }
        if let Some(result) = result {
            entry.terminal.set(true);
            let next = match &result {
                Ok(_) => TransferState::Complete,
                Err(e) => TransferState::Failed(*e),
            };
            if untrack(|| entry.state.get()) != next {
                entry.state.set(next);
            }
            if entry.active.get() && entry.revision.get() == revision {
                if let Some(handler) = &entry.drops {
                    if let Ok(mut handler) = handler.try_borrow_mut() {
                        entry.scope.run(|| handler(result));
                    }
                }
            }
        } else if untrack(|| entry.state.get()) != TransferState::Loading {
            entry.state.set(TransferState::Loading);
        }
        Ok(())
    })
}
/// # Safety
/// The host owns app and payload on its UI thread, outside borrowed batches.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_gesture(app: *mut Ui, payload: Bytes) -> i32 {
    boundary(app, |ui| {
        if payload.data.is_null() || payload.len != 56 {
            return Err("invalid gesture event length".into());
        }
        let bytes = std::slice::from_raw_parts(payload.data, payload.len);
        let mut r = Reader { bytes, offset: 0 };
        if r.word()? != 1 {
            return Err("invalid gesture version".into());
        }
        let id = r.word()?;
        let revision = r.wide()?;
        let kind = r.word()?;
        let phase = r.word()?;
        let timestamp = f64::from_bits(r.wide()?);
        let x = f32::from_bits(r.word()?);
        let y = f32::from_bits(r.word()?);
        let scale = f32::from_bits(r.word()?);
        let rotation = f32::from_bits(r.word()?);
        let supported = r.word()?;
        let reserved = r.word()?;
        if id == 0
            || revision == 0
            || kind > 4
            || phase > 3
            || reserved != 0
            || supported > 15
            || !timestamp.is_finite()
            || timestamp < 0.
            || ![x, y, scale, rotation].iter().all(|v| v.is_finite())
            || (kind != 0 && scale <= 0.)
            || ((kind == 1 || kind == 4) && (scale != 1. || rotation != 0.))
            || ((kind == 2 || kind == 3) && (x != 0. || y != 0.))
            || (kind == 3 && scale != 1.)
            || (kind == 2 && rotation != 0.)
            || (kind == 0
                && (phase != 0
                    || timestamp != 0.
                    || x != 0.
                    || y != 0.
                    || scale != 0.
                    || rotation != 0.))
        {
            return Err("invalid gesture event".into());
        }
        let entry = {
            let inner = ui.inner.borrow();
            if inner.interactions.closed || inner.dispatcher.is_closing() {
                return Ok(());
            }
            inner.interactions.entries.get(&(id, 24)).cloned()
        };
        let Some(entry) = entry else { return Ok(()) };
        if !entry.active.get() || entry.revision.get() != revision {
            return Ok(());
        }
        let event = if kind == 0 {
            let next = Some(Ok(()));
            if untrack(|| entry.availability.get()) != next {
                entry.availability.set(next);
            }
            if !entry.active.get() {
                return Ok(());
            }
            GestureEvent::Capabilities(GestureOptions {
                pan: supported & 1 != 0,
                pinch: supported & 2 != 0,
                rotation: supported & 4 != 0,
                long_press: supported & 8 != 0,
                ..Default::default()
            })
        } else {
            let bit = 1 << (kind - 1);
            let mask = u32::from_le_bytes(entry.payload.borrow()[8..12].try_into().unwrap());
            if mask & bit == 0 {
                return Ok(());
            }
            let active = entry.gesture_active.get();
            if phase == 0 {
                if active & bit != 0 || !enabled(&ui.inner.borrow(), id) {
                    return Ok(());
                }
                entry.gesture_active.set(active | bit);
            } else {
                if active & bit == 0 {
                    return Ok(());
                }
                if phase >= 2 {
                    entry.gesture_active.set(active & !bit);
                }
                if phase != 3 && !enabled(&ui.inner.borrow(), id) {
                    return Ok(());
                }
            }
            GestureEvent::Gesture {
                kind: match kind {
                    1 => GestureKind::Pan,
                    2 => GestureKind::Pinch,
                    3 => GestureKind::Rotation,
                    _ => GestureKind::LongPress,
                },
                phase: match phase {
                    0 => GesturePhase::Began,
                    1 => GesturePhase::Changed,
                    2 => GesturePhase::Ended,
                    _ => GesturePhase::Cancelled,
                },
                timestamp,
                x,
                y,
                scale,
                rotation,
            }
        };
        if let Some(handler) = &entry.gestures {
            if let Ok(mut handler) = handler.try_borrow_mut() {
                entry.scope.run(|| handler(event));
            }
        }
        Ok(())
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    fn transfer(
        ui: &mut Ui,
        id: u32,
        revision: u64,
        session: u64,
        state: u32,
        error: u32,
        body: &[u8],
    ) -> i32 {
        let mut bytes = 1u32.to_le_bytes().to_vec();
        bytes.extend(id.to_le_bytes());
        bytes.extend(revision.to_le_bytes());
        bytes.extend(session.to_le_bytes());
        bytes.extend(state.to_le_bytes());
        bytes.extend(error.to_le_bytes());
        bytes.extend(body);
        unsafe {
            eidos_ui_transfer(
                ui,
                Bytes {
                    data: bytes.as_ptr(),
                    len: bytes.len(),
                },
            )
        }
    }
    #[test]
    fn drop_cancel_scope_and_replay_are_exactly_once() {
        let mut ui = Ui::new("Transfer", "dev.eidos.test", 100., 100.);
        let element = ui.text(|| "target".into());
        let scope = Scope::new();
        let calls = Rc::new(Cell::new(0));
        let out = calls.clone();
        let target = scope.run(|| {
            element
                .drop_target(DropOptions::default(), move |_| out.set(out.get() + 1))
                .unwrap()
        });
        let first = target.entry.upgrade().unwrap().revision.get();
        let body = encode_data(&DragData::Text("hello".into())).unwrap();
        assert_eq!(transfer(&mut ui, element.id, first, 1, 0, 0, &[]), 1);
        target.cancel();
        assert_eq!(transfer(&mut ui, element.id, first, 1, 1, 0, &body), 1);
        assert_eq!(calls.get(), 0);
        let current = target.entry.upgrade().unwrap().revision.get();
        assert_eq!(transfer(&mut ui, element.id, current, 2, 1, 0, &body), 1);
        assert_eq!(calls.get(), 1);
        assert_eq!(transfer(&mut ui, element.id, current, 2, 1, 0, &body), 1);
        assert_eq!(calls.get(), 1);
        scope.dispose();
        assert_eq!(transfer(&mut ui, element.id, current, 3, 1, 0, &body), 1);
        assert_eq!(calls.get(), 1);
    }
    #[test]
    fn malformed_data_does_not_retire_valid_session() {
        let mut ui = Ui::new("Transfer", "dev.eidos.test", 100., 100.);
        let element = ui.text(|| "target".into());
        let calls = Rc::new(Cell::new(0));
        let out = calls.clone();
        let target = element
            .drop_target(DropOptions::default(), move |_| out.set(out.get() + 1))
            .unwrap();
        let revision = target.entry.upgrade().unwrap().revision.get();
        assert_ne!(
            transfer(&mut ui, element.id, revision, 1, 1, 0, &[1, 2, 3]),
            1
        );
        assert_eq!(calls.get(), 0);
        let body = encode_data(&DragData::Text("valid".into())).unwrap();
        assert_eq!(transfer(&mut ui, element.id, revision, 1, 1, 0, &body), 1);
        assert_eq!(calls.get(), 1);
        let invalid = DragData::Files(vec![SelectedFile {
            name: "../bad".into(),
            bytes: vec![],
        }]);
        assert_eq!(encode_data(&invalid), Err(TransferError::InvalidInput));
        assert_eq!(
            encode_data(&DragData::Text("bad\0text".into())),
            Err(TransferError::InvalidInput)
        );
        assert!(decode_data(&[2, 0, 0, 0, 255, 255, 255, 255], DropOptions::default()).is_err());
    }
    #[test]
    fn invalid_reactive_source_retires_snapshot_and_can_recover() {
        let mut ui = Ui::new("Transfer", "dev.eidos.test", 100., 100.);
        let element = ui.text(|| "source".into());
        let text = signal("valid".to_owned());
        let read = text.clone();
        let source = element
            .drag_source(move || DragData::Text(read.get()))
            .unwrap();
        let entry = source.entry.upgrade().unwrap();
        entry.dispatched.set(true);
        ui.inner.borrow_mut().pending.clear();
        text.set("bad\0text".into());
        assert_eq!(
            entry.availability.get(),
            Some(Err(TransferError::InvalidInput))
        );
        assert!(entry.payload.borrow().is_empty());
        assert!(ui.inner.borrow().pending.iter().any(|c| c.op == 28));
        text.set("valid".into());
        assert!(ui.inner.borrow().pending.iter().any(|c| c.op == 26));
        assert!(!ui.inner.borrow().pending.iter().any(|c| c.op == 28));
    }
    #[test]
    fn callback_can_close_its_owner_and_cross_host_ids_do_not_alias() {
        let mut first = Ui::new("One", "dev.eidos.one", 100., 100.);
        let a = first.text(|| "one".into());
        let second = Ui::new("Two", "dev.eidos.two", 100., 100.);
        let weak = first.inner.clone();
        let target = a
            .drop_target(DropOptions::default(), move |_| close(&weak))
            .unwrap();
        let revision = target.entry.upgrade().unwrap().revision.get();
        let bytes = encode_data(&DragData::Text("close".into())).unwrap();
        assert_eq!(transfer(&mut first, a.id, revision, 1, 1, 0, &bytes), 1);
        assert!(first.inner.borrow().interactions.closed);
        assert!(!second.inner.borrow().interactions.closed);
    }
}

#[cfg(test)]
mod gesture_tests {
    use super::*;
    fn event(ui: &mut Ui, id: u32, revision: u64, kind: u32, phase: u32) -> i32 {
        let mut b = 1u32.to_le_bytes().to_vec();
        b.extend(id.to_le_bytes());
        b.extend(revision.to_le_bytes());
        b.extend(kind.to_le_bytes());
        b.extend(phase.to_le_bytes());
        b.extend(1f64.to_le_bytes());
        for n in [0f32, 0., 1., 0.] {
            b.extend(n.to_le_bytes());
        }
        b.extend(15u32.to_le_bytes());
        b.extend(0u32.to_le_bytes());
        unsafe {
            eidos_ui_gesture(
                ui,
                Bytes {
                    data: b.as_ptr(),
                    len: b.len(),
                },
            )
        }
    }
    #[test]
    fn gesture_sequences_stale_revisions_and_scope_retirement() {
        let mut ui = Ui::new("Gesture", "dev.eidos.gesture", 100., 100.);
        let element = ui.canvas("Canvas", || Drawing::new(100., 100.), |_| {});
        let scope = Scope::new();
        let calls = Rc::new(Cell::new(0));
        let out = calls.clone();
        let handle = scope.run(|| {
            element
                .gestures(
                    GestureOptions {
                        pan: true,
                        ..Default::default()
                    },
                    move |_| out.set(out.get() + 1),
                )
                .unwrap()
        });
        let revision = handle.entry.upgrade().unwrap().revision.get();
        assert_eq!(event(&mut ui, element.id, revision, 1, 1), 1);
        assert_eq!(calls.get(), 0);
        assert_eq!(event(&mut ui, element.id, revision, 1, 0), 1);
        assert_eq!(calls.get(), 1);
        assert_eq!(event(&mut ui, element.id, revision, 1, 0), 1);
        assert_eq!(calls.get(), 1);
        assert_eq!(event(&mut ui, element.id, revision + 1, 1, 3), 1);
        assert_eq!(calls.get(), 1);
        assert_eq!(event(&mut ui, element.id, revision, 1, 3), 1);
        assert_eq!(calls.get(), 2);
        scope.dispose();
        assert_eq!(event(&mut ui, element.id, revision, 1, 0), 1);
        assert_eq!(calls.get(), 2);
        assert_eq!(unsafe { eidos_ui_gesture(&mut ui, Bytes::default()) }, 0);
    }
}
