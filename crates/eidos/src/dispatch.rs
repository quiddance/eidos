//! Bounded typed handoff to the owning UI thread; this is not an executor.
use super::*;
use std::{
    any::Any,
    collections::VecDeque,
    marker::PhantomData,
    sync::{Arc, Condvar, Mutex, MutexGuard},
};

type Message = Box<dyn Any + Send>;
pub type Wake = unsafe extern "C" fn(*mut c_void);
#[derive(Default)]
struct Queue {
    messages: VecDeque<(u64, Message)>,
    channels: BTreeMap<u64, (usize, usize)>, // queued, capacity
    notified: bool,
    closed: bool,
}
#[derive(Default)]
struct Waker {
    callback: Option<(Wake, usize)>,
    active: usize,
}
#[derive(Default)]
struct Shared {
    queue: Mutex<Queue>,
    waker: Mutex<Waker>,
    idle: Condvar,
}
fn lock<T>(mutex: &Mutex<T>) -> MutexGuard<'_, T> {
    mutex.lock().unwrap_or_else(|error| error.into_inner())
}
impl Shared {
    fn notify(&self) {
        let callback = {
            let mut waker = lock(&self.waker);
            let Some(callback) = waker.callback else {
                return;
            };
            waker.active += 1;
            callback
        };
        // Native callbacks only enqueue a UI delivery. No locks cross the callback.
        unsafe { (callback.0)(callback.1 as *mut c_void) };
        let mut waker = lock(&self.waker);
        waker.active -= 1;
        self.idle.notify_all();
    }
    fn clear(&self) {
        let mut waker = lock(&self.waker);
        waker.callback = None;
        while waker.active != 0 {
            waker = self.idle.wait(waker).unwrap_or_else(|e| e.into_inner());
        }
    }
    fn cancel(&self, id: u64) {
        let discarded = {
            let mut queue = lock(&self.queue);
            queue.channels.remove(&id);
            let (discarded, retained) = queue
                .messages
                .drain(..)
                .partition::<VecDeque<_>, _>(|(channel, _)| *channel == id);
            queue.messages = retained;
            if queue.messages.is_empty() {
                queue.notified = false;
            }
            discarded
        };
        drop(discarded); // User data destructors never run under our mutex.
    }
}
/// Nonblocking backpressure preserves the unsent value for retry or replacement.
#[derive(Debug, PartialEq, Eq)]
pub enum SendError<T> {
    Full(T),
    Closed(T),
}
/// A cloneable producer handle. Dropping its UI scope cancels pending deliveries.
/// Only messages cross threads; the handler and reactive state stay on the UI thread.
pub struct Sender<T: Send + 'static> {
    shared: Arc<Shared>,
    id: u64,
    marker: PhantomData<fn(T)>,
}
impl<T: Send + 'static> Clone for Sender<T> {
    fn clone(&self) -> Self {
        Self {
            shared: self.shared.clone(),
            id: self.id,
            marker: PhantomData,
        }
    }
}
impl<T: Send + 'static> Sender<T> {
    pub fn try_send(&self, value: T) -> Result<(), SendError<T>> {
        let notify = {
            let mut queue = lock(&self.shared.queue);
            if queue.closed {
                return Err(SendError::Closed(value));
            }
            let Some((count, capacity)) = queue.channels.get_mut(&self.id) else {
                return Err(SendError::Closed(value));
            };
            if *count == *capacity {
                return Err(SendError::Full(value));
            }
            *count += 1;
            queue.messages.push_back((self.id, Box::new(value)));
            let notify = !queue.notified;
            queue.notified = true;
            notify
        };
        if notify {
            self.shared.notify();
        }
        Ok(())
    }
    pub fn is_closed(&self) -> bool {
        let queue = lock(&self.shared.queue);
        queue.closed || !queue.channels.contains_key(&self.id)
    }
}
struct Delivery {
    scope: Scope,
    handler: RefCell<Box<dyn FnMut(Message)>>,
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(u32)]
pub enum Lifecycle {
    Launch = 0,
    Foreground = 1,
    Background = 2,
    Activate = 3,
    Deactivate = 4,
    Closing = 5,
}
struct LifecycleHandler {
    scope: Scope,
    handler: RefCell<Box<dyn FnMut(Lifecycle)>>,
}
#[derive(Default)]
pub(super) struct Dispatcher {
    shared: Arc<Shared>,
    next: Cell<u64>,
    handlers: RefCell<BTreeMap<u64, Rc<Delivery>>>,
    lifecycle: RefCell<BTreeMap<u64, Rc<LifecycleHandler>>>,
    closing: Cell<bool>,
}
impl Dispatcher {
    pub(super) fn notify_native(&self) {
        self.shared.notify();
    }
    pub(super) fn is_closing(&self) -> bool {
        self.closing.get()
    }
    fn id(&self) -> u64 {
        let id = self.next.get();
        self.next
            .set(id.checked_add(1).expect("dispatcher IDs exhausted"));
        id
    }
    fn drain(&self) {
        let (messages, rearm) = {
            let mut queue = lock(&self.shared.queue);
            let count = queue.messages.len().min(256);
            let messages: Vec<_> = queue.messages.drain(..count).collect();
            for (id, _) in &messages {
                if let Some((count, _)) = queue.channels.get_mut(id) {
                    *count -= 1;
                }
            }
            queue.notified = !queue.messages.is_empty();
            (messages, queue.notified)
        };
        if rearm {
            self.shared.notify();
        }
        batch(|| {
            for (id, message) in messages {
                let delivery = self.handlers.borrow().get(&id).cloned();
                if let Some(delivery) = delivery {
                    delivery
                        .scope
                        .run(|| (delivery.handler.borrow_mut())(message));
                }
            }
        });
    }
    fn close(&self) {
        let discarded = {
            let mut queue = lock(&self.shared.queue);
            queue.closed = true;
            queue.channels.clear();
            std::mem::take(&mut queue.messages)
        };
        drop(discarded);
    }
}
impl Drop for Dispatcher {
    fn drop(&mut self) {
        self.shared.clear();
        self.close();
    }
}
impl Ui {
    /// Creates a bounded channel owned by the current UI scope. A handler can
    /// capture signals and other !Send state. Work created by it belongs to the
    /// channel scope and is disposed when that scope unmounts.
    pub fn channel<T: Send + 'static>(
        &self,
        capacity: usize,
        mut handler: impl FnMut(T) + 'static,
    ) -> Sender<T> {
        assert!(capacity > 0, "channel capacity must be positive");
        let dispatcher = self.inner.borrow().dispatcher.clone();
        assert!(!dispatcher.closing.get(), "app is closing");
        let id = dispatcher.id();
        let scope = Scope::new();
        let weak = Rc::downgrade(&dispatcher);
        scope.run(|| {
            on_cleanup(move || {
                if let Some(dispatcher) = weak.upgrade() {
                    dispatcher.shared.cancel(id);
                    let removed = dispatcher.handlers.borrow_mut().remove(&id);
                    drop(removed);
                }
            })
        });
        lock(&dispatcher.shared.queue)
            .channels
            .insert(id, (0, capacity));
        dispatcher.handlers.borrow_mut().insert(
            id,
            Rc::new(Delivery {
                scope,
                handler: RefCell::new(Box::new(move |value| {
                    handler(*value.downcast::<T>().expect("typed channel"))
                })),
            }),
        );
        Sender {
            shared: dispatcher.shared.clone(),
            id,
            marker: PhantomData,
        }
    }
    /// Lifecycle notifications belong to the current UI scope. Closing is final
    /// and delivered once; hosts remain responsible for their platform lifecycle.
    pub fn on_lifecycle(&self, handler: impl FnMut(Lifecycle) + 'static) {
        let dispatcher = self.inner.borrow().dispatcher.clone();
        let id = dispatcher.id();
        let scope = Scope::new();
        let weak = Rc::downgrade(&dispatcher);
        scope.run(|| {
            on_cleanup(move || {
                if let Some(dispatcher) = weak.upgrade() {
                    let removed = dispatcher.lifecycle.borrow_mut().remove(&id);
                    drop(removed);
                }
            })
        });
        dispatcher.lifecycle.borrow_mut().insert(
            id,
            Rc::new(LifecycleHandler {
                scope,
                handler: RefCell::new(Box::new(handler)),
            }),
        );
    }
}
/// # Safety
/// app is live and on its owning thread. Callback/context stay valid until clear
/// returns; callback only posts asynchronous UI work, without bridge reentry.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_set_waker(
    app: *mut Ui,
    callback: Option<Wake>,
    context: *mut c_void,
) -> i32 {
    boundary(app, |ui| {
        let dispatcher = ui.inner.borrow().dispatcher.clone();
        dispatcher.shared.clear();
        lock(&dispatcher.shared.waker).callback =
            callback.map(|callback| (callback, context as usize));
        if !lock(&dispatcher.shared.queue).messages.is_empty() {
            dispatcher.shared.notify();
        }
        Ok(())
    })
}
/// # Safety
/// app is live and on its owning thread. Never invoke this from the wake callback.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_clear_waker(app: *mut Ui) -> i32 {
    eidos_ui_set_waker(app, None, std::ptr::null_mut())
}
/// # Safety
/// app is live and on its owning thread; call after native wake, before normal flush.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_dispatch(app: *mut Ui) -> i32 {
    boundary(app, |ui| {
        let dispatcher = ui.inner.borrow().dispatcher.clone();
        dispatcher.drain();
        Ok(())
    })
}
/// # Safety
/// app is live and on its owning thread. Host emits Closing before teardown.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_lifecycle(app: *mut Ui, event: u32) -> i32 {
    boundary(app, |ui| {
        let event = match event {
            0 => Lifecycle::Launch,
            1 => Lifecycle::Foreground,
            2 => Lifecycle::Background,
            3 => Lifecycle::Activate,
            4 => Lifecycle::Deactivate,
            5 => Lifecycle::Closing,
            _ => return Err("invalid lifecycle event".into()),
        };
        let dispatcher = ui.inner.borrow().dispatcher.clone();
        if dispatcher.closing.get() {
            return Ok(());
        }
        if event == Lifecycle::Closing {
            system::close(ui);
            ui.inner.borrow_mut().images.closed = true;
            dispatcher.closing.set(true);
            dispatcher.close();
            shortcuts::close(&ui.inner);
            menus::close(&ui.inner);
            interactions::close(&ui.inner);
            windows::opener_closed(&ui.inner);
            focus::close(&ui.inner);
        }
        let ids: Vec<_> = dispatcher.lifecycle.borrow().keys().copied().collect();
        batch(|| {
            for id in ids {
                let handler = dispatcher.lifecycle.borrow().get(&id).cloned();
                if let Some(handler) = handler {
                    handler.scope.run(|| (handler.handler.borrow_mut())(event));
                }
            }
        });
        Ok(())
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::{AtomicUsize, Ordering};
    fn app() -> *mut Ui {
        create_app(|| Ui::new("Dispatch", "dev.eidos.dispatch", 100., 100.))
    }
    unsafe extern "C" fn wake(context: *mut c_void) {
        (*(context as *const AtomicUsize)).fetch_add(1, Ordering::SeqCst);
    }
    #[test]
    fn bounded_typed_delivery_batches_non_send_state_and_coalesces_wakes() {
        let app = app();
        let value = signal(0);
        let seen = value.clone();
        let sender = unsafe { (*app).channel(2, move |v: i32| seen.set(v)) };
        let wakes = AtomicUsize::new(0);
        unsafe {
            assert_eq!(
                eidos_ui_set_waker(app, Some(wake), &wakes as *const _ as *mut _),
                1
            );
        }
        let worker = sender.clone();
        std::thread::spawn(move || {
            assert_eq!(worker.try_send(1), Ok(()));
            assert_eq!(worker.try_send(2), Ok(()));
            assert_eq!(worker.try_send(3), Err(SendError::Full(3)));
        })
        .join()
        .unwrap();
        assert_eq!(wakes.load(Ordering::SeqCst), 1);
        assert_eq!(value.get(), 0);
        unsafe {
            assert_eq!(eidos_ui_dispatch(app), 1);
        }
        assert_eq!(value.get(), 2);
        sender.try_send(3).unwrap();
        assert_eq!(wakes.load(Ordering::SeqCst), 2);
        unsafe {
            eidos_ui_destroy(app);
        }
        assert_eq!(sender.try_send(4), Err(SendError::Closed(4)));
    }
    #[test]
    fn drain_is_bounded_and_rearms_remaining_work() {
        let app = app();
        let count = Rc::new(Cell::new(0));
        let seen = count.clone();
        let sender = unsafe { (*app).channel(300, move |_: ()| seen.set(seen.get() + 1)) };
        let wakes = AtomicUsize::new(0);
        for _ in 0..300 {
            sender.try_send(()).unwrap();
        }
        unsafe {
            eidos_ui_set_waker(app, Some(wake), &wakes as *const _ as *mut _);
            eidos_ui_dispatch(app);
        }
        assert_eq!(count.get(), 256);
        assert_eq!(wakes.load(Ordering::SeqCst), 2);
        unsafe {
            eidos_ui_dispatch(app);
            eidos_ui_destroy(app);
        }
        assert_eq!(count.get(), 300);
    }
    #[test]
    fn scope_cancellation_drops_stale_results_and_callback_children() {
        let app = app();
        let calls = Rc::new(Cell::new(0));
        let scope = Scope::detached();
        let cleaned = calls.clone();
        let sender = scope.run(|| unsafe {
            (*app).channel(2, move |_: ()| {
                let cleaned = cleaned.clone();
                on_cleanup(move || cleaned.set(cleaned.get() + 1));
            })
        });
        sender.try_send(()).unwrap();
        unsafe {
            eidos_ui_dispatch(app);
        }
        sender.try_send(()).unwrap();
        scope.dispose();
        assert!(sender.is_closed());
        unsafe {
            eidos_ui_dispatch(app);
            eidos_ui_destroy(app);
        }
        assert_eq!(calls.get(), 1);
    }
    #[test]
    fn cancellation_before_waker_registration_does_not_strand_new_channel() {
        let app = app();
        let scope = Scope::detached();
        let sender = scope.run(|| unsafe { (*app).channel(1, |_: ()| {}) });
        sender.try_send(()).unwrap();
        scope.dispose();
        let wakes = AtomicUsize::new(0);
        unsafe {
            eidos_ui_set_waker(app, Some(wake), &wakes as *const _ as *mut _);
        }
        let sender = unsafe { (*app).channel(1, |_: ()| {}) };
        sender.try_send(()).unwrap();
        assert_eq!(wakes.load(Ordering::SeqCst), 1);
        unsafe {
            eidos_ui_destroy(app);
        }
    }
    #[test]
    fn panic_cancels_channel_and_restores_bridge() {
        let app = app();
        let sender = unsafe { (*app).channel(1, |_: ()| panic!("handler panic")) };
        sender.try_send(()).unwrap();
        unsafe {
            assert_eq!(eidos_ui_dispatch(app), 0);
            assert_eq!(eidos_ui_dispatch(app), 1);
        }
        assert!(sender.is_closed());
        unsafe {
            eidos_ui_destroy(app);
        }
    }
    #[test]
    fn close_is_once_and_closes_producers() {
        let app = app();
        let events = Rc::new(RefCell::new(Vec::new()));
        let seen = events.clone();
        unsafe {
            (*app).on_lifecycle(move |e| seen.borrow_mut().push(e));
        }
        let sender = unsafe { (*app).channel(1, |_: ()| {}) };
        unsafe {
            assert_eq!(eidos_ui_lifecycle(app, 0), 1);
            assert_eq!(eidos_ui_lifecycle(app, 5), 1);
            assert_eq!(eidos_ui_lifecycle(app, 5), 1);
            assert_eq!(eidos_ui_lifecycle(app, 3), 1);
            eidos_ui_destroy(app);
        }
        assert_eq!(&*events.borrow(), &[Lifecycle::Launch, Lifecycle::Closing]);
        assert!(sender.is_closed());
    }
    #[test]
    fn repeated_mount_unmount_reclaims_handlers_and_queued_messages() {
        let app = app();
        for _ in 0..1000 {
            let scope = Scope::detached();
            let sender = scope.run(|| unsafe { (*app).channel(1, |_: String| {}) });
            sender.try_send("pending".into()).unwrap();
            scope.dispose();
            let dispatcher = unsafe { (*app).inner.borrow().dispatcher.clone() };
            assert!(dispatcher.handlers.borrow().is_empty());
            let queue = lock(&dispatcher.shared.queue);
            assert!(queue.channels.is_empty() && queue.messages.is_empty());
        }
        unsafe {
            eidos_ui_destroy(app);
        }
    }
    #[test]
    fn failing_closing_handler_still_allows_waker_clear_and_destruction() {
        let app = app();
        unsafe {
            (*app).on_lifecycle(|event| {
                if event == Lifecycle::Closing {
                    panic!("closing failed");
                }
            });
        }
        let sender = unsafe { (*app).channel(1, |_: ()| {}) };
        let wakes = AtomicUsize::new(0);
        unsafe {
            eidos_ui_set_waker(app, Some(wake), &wakes as *const _ as *mut _);
            assert_eq!(eidos_ui_lifecycle(app, 5), 0);
            assert_eq!(eidos_ui_clear_waker(app), 1);
            eidos_ui_destroy(app);
        }
        assert!(sender.is_closed());
        assert_eq!(wakes.load(Ordering::SeqCst), 0);
    }
    #[test]
    fn lifecycle_can_dispose_a_later_subscriber() {
        let app = app();
        let later = Rc::new(Scope::detached());
        let dispose = later.clone();
        unsafe {
            (*app).on_lifecycle(move |_| dispose.dispose());
        }
        later.run(|| unsafe {
            (*app).on_lifecycle(|_| panic!("disposed handler ran"));
        });
        unsafe {
            assert_eq!(eidos_ui_lifecycle(app, 0), 1);
            eidos_ui_destroy(app);
        }
    }
    #[test]
    fn send_during_dispatch_schedules_next_turn_not_recursive_delivery() {
        let app = app();
        let slot = Rc::new(RefCell::new(None::<Sender<u32>>));
        let producer = slot.clone();
        let count = Rc::new(Cell::new(0));
        let seen = count.clone();
        let sender = unsafe {
            (*app).channel(1, move |value: u32| {
                seen.set(seen.get() + 1);
                if value == 1 {
                    producer.borrow().as_ref().unwrap().try_send(2).unwrap();
                }
            })
        };
        *slot.borrow_mut() = Some(sender.clone());
        let wakes = AtomicUsize::new(0);
        unsafe {
            eidos_ui_set_waker(app, Some(wake), &wakes as *const _ as *mut _);
        }
        sender.try_send(1).unwrap();
        unsafe {
            eidos_ui_dispatch(app);
        }
        assert_eq!(count.get(), 1);
        assert_eq!(wakes.load(Ordering::SeqCst), 2);
        unsafe {
            eidos_ui_dispatch(app);
            eidos_ui_destroy(app);
        }
        assert_eq!(count.get(), 2);
    }
    #[test]
    fn clear_waits_for_in_flight_callback_and_prevents_future_calls() {
        struct Context {
            started: std::sync::mpsc::Sender<()>,
            release: Mutex<std::sync::mpsc::Receiver<()>>,
        }
        unsafe extern "C" fn blocking(context: *mut c_void) {
            let context = &*(context as *const Context);
            context.started.send(()).unwrap();
            lock(&context.release).recv().unwrap();
        }
        let (started_tx, started_rx) = std::sync::mpsc::channel();
        let (release_tx, release_rx) = std::sync::mpsc::channel();
        let context = Box::new(Context {
            started: started_tx,
            release: Mutex::new(release_rx),
        });
        let shared = Arc::new(Shared::default());
        lock(&shared.waker).callback = Some((blocking, &*context as *const _ as usize));
        let worker = shared.clone();
        let notify = std::thread::spawn(move || worker.notify());
        started_rx.recv().unwrap();
        let (done_tx, done_rx) = std::sync::mpsc::channel();
        let clearer = shared.clone();
        let clear = std::thread::spawn(move || {
            clearer.clear();
            done_tx.send(()).unwrap();
        });
        assert!(done_rx.try_recv().is_err());
        release_tx.send(()).unwrap();
        clear.join().unwrap();
        notify.join().unwrap();
        done_rx.recv().unwrap();
        shared.notify(); // Does not call freed native context after the clear barrier.
        drop(context);
    }
}
