//! Independent native windows with UI-thread ownership.
use super::*;
use std::sync::atomic::{AtomicU64, Ordering};
static NEXT_TOKEN: AtomicU64 = AtomicU64::new(1);

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct UiCapabilities {
    pub anchored_menus: bool,
    pub menu_bar: bool,
    pub multiple_windows: bool,
}
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum WindowError {
    Closed,
    Unsupported,
    Unavailable,
    Failed,
    InvalidInput,
    Busy,
}
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum WindowState {
    Opening,
    Open,
    Closed,
    Failed(WindowError),
}
#[derive(Clone, Debug)]
pub struct WindowOptions {
    pub title: String,
    pub width: f32,
    pub height: f32,
}
impl WindowOptions {
    pub fn new(title: impl Into<String>, width: f32, height: f32) -> Self {
        Self {
            title: title.into(),
            width,
            height,
        }
    }
}
#[derive(Clone)]
pub struct Windows {
    opener: Weak<RefCell<Inner>>,
    identifier: String,
}
#[derive(Clone)]
pub struct Window {
    token: u64,
    state: Signal<WindowState>,
}
impl PartialEq for Window {
    fn eq(&self, other: &Self) -> bool {
        self.token == other.token
    }
}
impl Eq for Window {}
struct Entry {
    opener: Weak<RefCell<Inner>>,
    dispatched: bool,
    ui: Option<Box<Ui>>,
    inner: Weak<RefCell<Inner>>,
    state: Signal<WindowState>,
}
#[derive(Default)]
struct Registry {
    entries: BTreeMap<u64, Entry>,
    reserved: BTreeSet<u64>,
    roots: Vec<Weak<RefCell<Inner>>>,
}
thread_local! { static REGISTRY: RefCell<Registry> = RefCell::new(Registry::default()); }

pub(super) fn register(inner: &Rc<RefCell<Inner>>) {
    REGISTRY.with(|registry| {
        let mut registry = registry.borrow_mut();
        registry.roots.retain(|root| root.strong_count() > 0);
        registry.roots.push(Rc::downgrade(inner));
    });
}
pub(super) fn fanout(origin: Option<&Rc<RefCell<Inner>>>) {
    let roots = REGISTRY.with(|registry| {
        let registry = registry.borrow();
        if registry.roots.len() <= 1 && origin.is_some() {
            return Vec::new();
        }
        registry
            .roots
            .iter()
            .filter_map(Weak::upgrade)
            .collect::<Vec<_>>()
    });
    for root in roots {
        if origin.is_some_and(|origin| Rc::ptr_eq(origin, &root)) {
            continue;
        }
        let dispatcher = {
            let Ok(mut inner) = root.try_borrow_mut() else {
                continue;
            };
            if (inner.pending.is_empty()
                && inner.focus.selection.is_none()
                && inner.scroll_targets.is_empty())
                || inner.native_notified
                || inner.dispatcher.is_closing()
            {
                continue;
            }
            inner.native_notified = true;
            inner.dispatcher.clone()
        };
        dispatcher.notify_native();
    }
}
impl Ui {
    pub fn capabilities(&self) -> Memo<Option<UiCapabilities>> {
        let state = self.inner.borrow().capabilities.clone();
        memo(move || state.get())
    }
    pub fn windows(&self) -> Windows {
        Windows {
            opener: Rc::downgrade(&self.inner),
            identifier: self.inner.borrow().application_identifier.clone(),
        }
    }
}
struct Reservation(u64);
impl Drop for Reservation {
    fn drop(&mut self) {
        REGISTRY.with(|registry| {
            let mut registry = registry.borrow_mut();
            registry.reserved.remove(&self.0);
            registry.roots.retain(|root| root.strong_count() > 0);
        });
    }
}
impl std::fmt::Display for WindowError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        write!(f, "{self:?}")
    }
}
impl std::error::Error for WindowError {}
fn registered(inner: &Rc<RefCell<Inner>>) -> bool {
    REGISTRY
        .try_with(|registry| {
            registry
                .borrow()
                .roots
                .iter()
                .any(|root| root.ptr_eq(&Rc::downgrade(inner)))
        })
        .unwrap_or(false)
}
impl Windows {
    pub fn close_current(&self) -> Result<(), WindowError> {
        self.current_command(23)
    }
    pub fn activate_current(&self) -> Result<(), WindowError> {
        self.current_command(22)
    }
    fn current_command(&self, op: u32) -> Result<(), WindowError> {
        let inner = self.opener.upgrade().ok_or(WindowError::Closed)?;
        if !registered(&inner) {
            return Err(WindowError::Closed);
        }
        let mut state = inner.borrow_mut();
        if state.dispatcher.is_closing() {
            return Err(WindowError::Closed);
        }
        match untrack(|| state.capabilities.get()) {
            None => return Err(WindowError::Unavailable),
            Some(capabilities) if !capabilities.multiple_windows => {
                return Err(WindowError::Unsupported)
            }
            Some(_) => {}
        }
        if state.pending.iter().any(|command| command.op == 23) {
            return if op == 23 {
                Ok(())
            } else {
                Err(WindowError::Closed)
            };
        }
        let token = state.window_token;
        enqueue_control(&mut state, op, token);
        drop(state);
        fanout(None);
        Ok(())
    }
    pub fn open(
        &self,
        options: WindowOptions,
        build: impl FnOnce(&mut Ui) + 'static,
    ) -> Result<Window, WindowError> {
        let opener = self.opener.upgrade().ok_or(WindowError::Closed)?;
        if !registered(&opener) {
            return Err(WindowError::Closed);
        }
        {
            let inner = opener.borrow();
            if inner.dispatcher.is_closing() || inner.pending.iter().any(|command| command.op == 23)
            {
                return Err(WindowError::Closed);
            }
            if untrack(|| inner.capabilities.get()).is_some_and(|value| !value.multiple_windows) {
                return Err(WindowError::Unsupported);
            }
        }
        if options.title.len() > 256
            || options
                .title
                .chars()
                .any(|c| c.is_control() || matches!(c, '\u{2028}' | '\u{2029}'))
            || !options.width.is_finite()
            || !options.height.is_finite()
            || options.width <= 0.
            || options.height <= 0.
            || options.width > 32768.
            || options.height > 32768.
        {
            return Err(WindowError::InvalidInput);
        }
        let token = REGISTRY.with(|registry| {
            let mut registry = registry.borrow_mut();
            if registry.entries.len() + registry.reserved.len() >= 32 {
                return Err(WindowError::Busy);
            }
            // Keep compatibility with Rust 1.96, which predates the try_update spelling.
            #[allow(deprecated)]
            let token = NEXT_TOKEN
                .fetch_update(Ordering::Relaxed, Ordering::Relaxed, |value| {
                    value.checked_add(1)
                })
                .map_err(|_| WindowError::Busy)?;
            registry.reserved.insert(token);
            Ok(token)
        })?;
        let reservation = Reservation(token);
        let scope = Scope::detached();
        let mut ui = scope.run(|| {
            Ui::new(
                options.title,
                self.identifier.clone(),
                options.width,
                options.height,
            )
        });
        let built = catch_unwind(AssertUnwindSafe(|| scope.run(|| build(&mut ui))));
        ui.scope = Some(scope);
        if let Err(panic) = built {
            std::panic::resume_unwind(panic);
        }
        ui.inner.borrow_mut().window_token = token;
        let state = signal(WindowState::Opening);
        REGISTRY.with(|registry| {
            registry.borrow_mut().entries.insert(
                token,
                Entry {
                    opener: Rc::downgrade(&opener),
                    dispatched: false,
                    inner: Rc::downgrade(&ui.inner),
                    ui: Some(Box::new(ui)),
                    state: state.clone(),
                },
            )
        });
        drop(reservation);
        opener.borrow_mut().pending.push(window_command(21, token));
        fanout(None);
        Ok(Window { token, state })
    }
}
fn window_command(op: u32, token: u64) -> OwnedCommand {
    OwnedCommand {
        op,
        index: 1,
        text: token.to_le_bytes().to_vec(),
        ..Default::default()
    }
}
fn enqueue_control(inner: &mut Inner, op: u32, token: u64) {
    if inner.pending.iter().any(|command| command.op == 23) {
        return;
    }
    inner
        .pending
        .retain(|command| !matches!(command.op, 22 | 23));
    inner.pending.push(window_command(op, token));
}
impl Window {
    pub fn state(&self) -> Memo<WindowState> {
        let state = self.state.clone();
        memo(move || state.get())
    }
    pub fn request_activate(&self) {
        self.command(22);
    }
    pub fn close(&self) {
        let unclaimed = REGISTRY.with(|registry| {
            registry
                .borrow()
                .entries
                .get(&self.token)
                .is_some_and(|entry| entry.ui.is_some())
        });
        if unclaimed {
            retire(self.token, WindowState::Closed);
        } else {
            self.command(23);
        }
    }
    fn command(&self, op: u32) {
        let inner = REGISTRY.with(|registry| {
            registry
                .borrow()
                .entries
                .get(&self.token)
                .filter(|entry| entry.ui.is_none())
                .and_then(|entry| entry.inner.upgrade())
        });
        if let Some(inner) = inner {
            if !inner.borrow().dispatcher.is_closing() {
                enqueue_control(&mut inner.borrow_mut(), op, self.token);
            }
            fanout(None);
        }
    }
}
fn retire(token: u64, state: WindowState) {
    let removed = REGISTRY
        .try_with(|registry| registry.borrow_mut().entries.remove(&token))
        .ok()
        .flatten();
    if let Some(entry) = removed {
        if entry.ui.is_some() && !entry.dispatched {
            if let Some(opener) = entry.opener.upgrade() {
                opener.borrow_mut().pending.retain(|command| {
                    command.op != 21 || command.text.as_slice() != token.to_le_bytes()
                });
            }
        }
        entry.state.set(state);
        drop(entry);
    }
}
pub(super) fn dispatched(commands: &[OwnedCommand]) {
    REGISTRY.with(|registry| {
        let mut registry = registry.borrow_mut();
        for command in commands.iter().filter(|command| command.op == 21) {
            let token = u64::from_le_bytes(command.text[..8].try_into().unwrap());
            if let Some(entry) = registry.entries.get_mut(&token) {
                entry.dispatched = true;
            }
        }
    });
}
pub(super) fn opener_closed(opener: &Rc<RefCell<Inner>>) {
    let _ = REGISTRY.try_with(|registry| {
        registry
            .borrow_mut()
            .roots
            .retain(|root| root.strong_count() > 0 && !root.ptr_eq(&Rc::downgrade(opener)))
    });
    let tokens = REGISTRY
        .try_with(|registry| {
            registry
                .borrow()
                .entries
                .iter()
                .filter_map(|(&token, entry)| {
                    (!entry.dispatched
                        && entry.ui.is_some()
                        && entry.opener.ptr_eq(&Rc::downgrade(opener)))
                    .then_some(token)
                })
                .collect::<Vec<_>>()
        })
        .unwrap_or_default();
    for token in tokens {
        retire(token, WindowState::Failed(WindowError::Unavailable));
    }
}
pub(super) fn retire_orphans() {
    let tokens = REGISTRY.with(|registry| {
        registry
            .borrow()
            .entries
            .iter()
            .filter_map(|(&token, entry)| {
                (entry.ui.is_some() && !entry.dispatched && entry.opener.strong_count() == 0)
                    .then_some(token)
            })
            .collect::<Vec<_>>()
    });
    for token in tokens {
        retire(token, WindowState::Failed(WindowError::Unavailable));
    }
    REGISTRY.with(|registry| {
        registry
            .borrow_mut()
            .roots
            .retain(|root| root.strong_count() > 0)
    });
}
pub(super) fn destroyed(token: u64) {
    if token != 0 {
        retire(token, WindowState::Closed);
    }
}
/// # Safety
/// Called on the UI thread that created the token, after releasing borrowed batches.
/// The returned Ui is transferred exactly once and must be destroyed by its native host.
#[no_mangle]
pub unsafe extern "C" fn eidos_window_claim(token: u64) -> *mut Ui {
    catch_unwind(AssertUnwindSafe(|| {
        REGISTRY.with(|registry| {
            registry
                .borrow_mut()
                .entries
                .get_mut(&token)
                .and_then(|entry| entry.ui.take())
                .map_or(std::ptr::null_mut(), Box::into_raw)
        })
    }))
    .unwrap_or(std::ptr::null_mut())
}
/// # Safety
/// `app` is a live Ui on its owning thread.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_window_token(app: *mut Ui) -> u64 {
    if app.is_null() || (*app).owner != thread::current().id() {
        return 0;
    }
    (*app).inner.borrow().window_token
}
/// # Safety
/// Call on the token's owning UI thread outside borrowed batches.
#[no_mangle]
pub unsafe extern "C" fn eidos_window_event(token: u64, event: u32) -> i32 {
    if token == 0 || !(1..=5).contains(&event) {
        return 0;
    }
    let result = catch_unwind(AssertUnwindSafe(|| {
        if event == 1 {
            let state = REGISTRY.with(|registry| {
                registry
                    .borrow()
                    .entries
                    .get(&token)
                    .filter(|entry| entry.ui.is_none())
                    .map(|entry| entry.state.clone())
            });
            if let Some(state) = state {
                if state.get() != WindowState::Open {
                    state.set(WindowState::Open);
                }
            }
        } else {
            let state = match event {
                2 => WindowState::Closed,
                3 => WindowState::Failed(WindowError::Unsupported),
                4 => WindowState::Failed(WindowError::Unavailable),
                _ => WindowState::Failed(WindowError::Failed),
            };
            retire(token, state);
        }
        fanout(None);
    }));
    i32::from(result.is_ok())
}
/// Called at native application termination; claimed hosts retain their normal close path.
#[no_mangle]
pub extern "C" fn eidos_windows_shutdown() {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let tokens = REGISTRY.with(|registry| {
            registry
                .borrow()
                .entries
                .iter()
                .filter_map(|(&token, entry)| entry.ui.is_some().then_some(token))
                .collect::<Vec<_>>()
        });
        for token in tokens {
            retire(token, WindowState::Closed);
        }
    }));
}
/// # Safety
/// app and bytes are valid on the owning UI thread. The payload is exactly 8 bytes.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_host_capabilities(app: *mut Ui, bytes: Bytes) -> i32 {
    boundary(app, |ui| {
        if bytes.len != 8 || bytes.data.is_null() {
            return Err("invalid host capabilities".into());
        }
        let data = std::slice::from_raw_parts(bytes.data, bytes.len);
        let version = u32::from_le_bytes(data[..4].try_into().unwrap());
        let flags = u32::from_le_bytes(data[4..].try_into().unwrap());
        if version != 1 || flags & !7 != 0 {
            return Err("invalid host capability flags".into());
        }
        let state = {
            let inner = ui.inner.borrow();
            if inner.dispatcher.is_closing() {
                return Ok(());
            }
            inner.capabilities.clone()
        };
        let next = Some(UiCapabilities {
            anchored_menus: flags & 1 != 0,
            menu_bar: flags & 2 != 0,
            multiple_windows: flags & 4 != 0,
        });
        if state.get() != next {
            state.set(next);
        }
        Ok(())
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::AtomicUsize;
    fn app() -> *mut Ui {
        create_app(|| Ui::new("Windows", "dev.eidos.windows", 320., 240.))
    }
    unsafe fn drain(app: *mut Ui) {
        let mut commands = Commands::default();
        assert_eq!(eidos_ui_updates(app, &mut commands), 1);
    }
    unsafe extern "C" fn wake(context: *mut c_void) {
        (*(context as *const AtomicUsize)).fetch_add(1, Ordering::SeqCst);
    }
    #[test]
    fn one_time_claim_survives_opener_close_and_shared_signals_wake_other_host() {
        unsafe {
            let main = app();
            let shared = signal(0);
            let child_read = shared.clone();
            let child = (*main)
                .windows()
                .open(WindowOptions::new("Child", 200., 160.), move |ui| {
                    ui.text(move || child_read.get().to_string());
                })
                .unwrap();
            drain(main);
            let claimed = eidos_window_claim(child.token);
            assert!(!claimed.is_null());
            assert!(eidos_window_claim(child.token).is_null());
            let wakes = AtomicUsize::new(0);
            eidos_ui_set_waker(claimed, Some(wake), &wakes as *const _ as *mut c_void);
            drain(claimed);
            assert_eq!(eidos_window_event(child.token, 1), 1);
            let writer = shared.clone();
            let button = (*main).button("Update", move || writer.set(1));
            drain(main);
            assert_eq!(eidos_ui_event(main, button.id, 0, Bytes::default(), 0), 1);
            assert_eq!(wakes.load(Ordering::SeqCst), 1);
            shared.set(2);
            fanout(Some(&(*main).inner));
            assert_eq!(wakes.load(Ordering::SeqCst), 1);
            drain(claimed);
            eidos_ui_destroy(main);
            assert_eq!(child.state.get(), WindowState::Open);
            child.request_activate();
            assert!((*claimed)
                .inner
                .borrow()
                .pending
                .iter()
                .any(|command| command.op == 22));
            child.close();
            assert!((*claimed)
                .inner
                .borrow()
                .pending
                .iter()
                .any(|command| command.op == 23));
            eidos_ui_lifecycle(claimed, 5);
            eidos_window_event(child.token, 2);
            eidos_ui_destroy(claimed);
            assert_eq!(child.state.get(), WindowState::Closed);
        }
    }
    #[test]
    fn undispatched_open_cancellation_and_claimed_destroy_are_terminal() {
        unsafe {
            let main = app();
            let windows = (*main).windows();
            let cancelled = windows
                .open(WindowOptions::new("Cancel", 100., 100.), |_| {})
                .unwrap();
            cancelled.close();
            assert!(eidos_window_claim(cancelled.token).is_null());
            let abandoned = windows
                .open(WindowOptions::new("Abandon", 100., 100.), |_| {})
                .unwrap();
            eidos_ui_lifecycle(main, 5);
            assert_eq!(
                abandoned.state.get(),
                WindowState::Failed(WindowError::Unavailable)
            );
            assert!(eidos_window_claim(abandoned.token).is_null());
            eidos_ui_destroy(main);
            assert!(matches!(
                windows.open(WindowOptions::new("Late", 100., 100.), |_| {}),
                Err(WindowError::Closed)
            ));
        }
    }
    #[test]
    fn nested_builders_reserve_capacity_and_panics_release_it() {
        unsafe {
            let main = app();
            let windows = (*main).windows();
            assert!(catch_unwind(AssertUnwindSafe(|| windows
                .open(WindowOptions::new("Panic", 100., 100.), |_| panic!(
                    "builder"
                ))))
            .is_err());
            assert!(REGISTRY.with(|registry| registry.borrow().reserved.is_empty()));
            assert!(catch_unwind(AssertUnwindSafe(|| windows.open(
                WindowOptions::new("Outer panic", 100., 100.),
                |ui| {
                    ui.windows()
                        .open(WindowOptions::new("Nested", 100., 100.), |_| {})
                        .unwrap();
                    panic!("outer builder");
                }
            )))
            .is_err());
            assert!(REGISTRY.with(|registry| registry.borrow().entries.is_empty()));

            let mut handles = Vec::new();
            for _ in 0..31 {
                handles.push(
                    windows
                        .open(WindowOptions::new("Child", 100., 100.), |_| {})
                        .unwrap(),
                );
            }
            let nested = windows.clone();
            let last = windows
                .open(WindowOptions::new("Last", 100., 100.), move |_| {
                    assert!(matches!(
                        nested.open(WindowOptions::new("Too many", 100., 100.), |_| {}),
                        Err(WindowError::Busy)
                    ));
                })
                .unwrap();
            handles.push(last);
            assert_eq!(
                REGISTRY.with(|registry| registry.borrow().entries.len()),
                32
            );
            eidos_windows_shutdown();
            assert!(handles
                .iter()
                .all(|handle| handle.state.get() == WindowState::Closed));
            eidos_ui_destroy(main);
        }
    }
    #[test]
    fn current_window_commands_and_capabilities_validate_without_native_ids() {
        unsafe {
            let main = app();
            let windows = (*main).windows();
            assert_eq!(windows.close_current(), Err(WindowError::Unavailable));
            (*main)
                .inner
                .borrow()
                .capabilities
                .set(Some(UiCapabilities {
                    multiple_windows: true,
                    ..Default::default()
                }));
            windows.activate_current().unwrap();
            windows.close_current().unwrap();
            let inner = (*main).inner.borrow();
            for command in inner
                .pending
                .iter()
                .filter(|command| matches!(command.op, 22 | 23))
            {
                assert_eq!(command.text, 0u64.to_le_bytes());
            }
            drop(inner);
            for flags in [0u32, 7, 8] {
                let bytes = [1u32.to_le_bytes(), flags.to_le_bytes()].concat();
                assert_eq!(
                    eidos_ui_host_capabilities(
                        main,
                        Bytes {
                            data: bytes.as_ptr(),
                            len: bytes.len()
                        }
                    ),
                    i32::from(flags != 8)
                );
            }
            assert_eq!(eidos_ui_host_capabilities(main, Bytes::default()), 0);
            eidos_ui_destroy(main);
        }
    }
}

#[cfg(test)]
mod ownership_tests {
    use super::*;
    #[test]
    fn failed_factory_retires_only_children_with_dead_undispatched_openers() {
        unsafe {
            let live = create_app(|| Ui::new("Live", "dev.eidos.live", 100., 100.));
            let preserved = (*live)
                .windows()
                .open(WindowOptions::new("Preserved", 100., 100.), |_| {})
                .unwrap();
            let failed = create_app(|| {
                let ui = Ui::new("Failing", "dev.eidos.failing", 100., 100.);
                ui.windows()
                    .open(WindowOptions::new("Orphan", 100., 100.), |_| {})
                    .unwrap();
                panic!("factory failed after opening child");
            });
            assert!(failed.is_null());
            REGISTRY.with(|registry| {
                let registry = registry.borrow();
                assert_eq!(registry.entries.len(), 1);
                assert!(registry.entries.contains_key(&preserved.token));
            });
            let child = eidos_window_claim(preserved.token);
            assert!(!child.is_null());
            eidos_ui_destroy(child);
            eidos_ui_destroy(live);
            assert!(REGISTRY.with(|registry| registry.borrow().entries.is_empty()));
        }
    }
    #[test]
    fn window_options_reject_dimensions_unsafe_for_native_conversion() {
        unsafe {
            let app = create_app(|| Ui::new("Main", "dev.eidos.bounds", 100., 100.));
            let manager = (*app).windows();
            for size in [0., -1., f32::NAN, f32::INFINITY, f32::MAX, 32769.] {
                assert!(matches!(
                    manager.open(WindowOptions::new("Child", size, 100.), |_| {}),
                    Err(WindowError::InvalidInput)
                ));
                assert!(matches!(
                    manager.open(WindowOptions::new("Child", 100., size), |_| {}),
                    Err(WindowError::InvalidInput)
                ));
            }
            assert!(matches!(
                manager.open(WindowOptions::new("Bad\u{2028}title", 100., 100.), |_| {}),
                Err(WindowError::InvalidInput)
            ));
            eidos_ui_destroy(app);
        }
    }
    #[test]
    fn nested_ui_context_keeps_application_identity() {
        unsafe {
            let manager = Rc::new(RefCell::new(None));
            let output = manager.clone();
            let app = create_app(move || {
                let mut ui = Ui::new("Main", "dev.eidos.nested", 200., 200.);
                ui.column(Style::default(), |ui| {
                    *output.borrow_mut() = Some(ui.windows())
                });
                ui
            });
            let window = manager
                .borrow()
                .as_ref()
                .unwrap()
                .open(WindowOptions::new("Child", 100., 100.), |_| {})
                .unwrap();
            let child = eidos_window_claim(window.token);
            assert!(!child.is_null());
            assert_eq!((*child).identifier, "dev.eidos.nested");
            eidos_ui_destroy(child);
            eidos_ui_destroy(app);
        }
    }
    #[test]
    fn independent_ui_threads_cannot_claim_each_others_tokens() {
        unsafe {
            let app = create_app(|| Ui::new("Main", "dev.eidos.thread", 100., 100.));
            let window = (*app)
                .windows()
                .open(WindowOptions::new("Child", 100., 100.), |_| {})
                .unwrap();
            let main_token = window.token;
            let (send, receive) = std::sync::mpsc::channel();
            let (release, wait) = std::sync::mpsc::channel();
            let worker = std::thread::spawn(move || {
                let app = create_app(|| Ui::new("Other", "dev.eidos.other", 100., 100.));
                let window = (*app)
                    .windows()
                    .open(WindowOptions::new("Other child", 100., 100.), |_| {})
                    .unwrap();
                assert!(eidos_window_claim(main_token).is_null());
                send.send(window.token).unwrap();
                wait.recv().unwrap();
                eidos_windows_shutdown();
                eidos_ui_destroy(app);
            });
            let other_token = receive.recv().unwrap();
            assert_ne!(main_token, other_token);
            assert!(eidos_window_claim(other_token).is_null());
            release.send(()).unwrap();
            worker.join().unwrap();
            eidos_windows_shutdown();
            eidos_ui_destroy(app);
        }
    }
}

#[cfg(test)]
#[path = "windows_lifetime_tests.rs"]
mod lifetime_tests;
