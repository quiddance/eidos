#![doc = include_str!("../README.md")]
use std::{
    cell::{Cell, RefCell},
    collections::VecDeque,
    panic::{catch_unwind, resume_unwind, AssertUnwindSafe},
    rc::{Rc, Weak},
};

type Callback = Box<dyn FnMut()>;
type Cleanup = Box<dyn FnOnce()>;

#[derive(Default)]
struct Context {
    observer: Option<Weak<Computation>>,
    owner: Option<Weak<ScopeInner>>,
    batch_depth: usize,
    flushing: bool,
    execution_depth: usize,
    pending: VecDeque<Weak<Computation>>,
}
thread_local! { static CONTEXT: RefCell<Context> = RefCell::new(Context::default()); }

fn context<R>(f: impl FnOnce(&mut Context) -> R) -> R {
    CONTEXT.with(|c| f(&mut c.borrow_mut()))
}

#[derive(Default)]
struct Source {
    version: Cell<u64>,
    subscribers: RefCell<Vec<Weak<Computation>>>,
    producer: RefCell<Option<Weak<Computation>>>,
}
impl Source {
    fn track(self: &Rc<Self>) {
        let observer = context(|c| c.observer.clone()).and_then(|x| x.upgrade());
        if let Some(observer) = observer {
            if observer.disposed.get() {
                return;
            }
            let mut deps = observer.dependencies.borrow_mut();
            if !deps.iter().any(|(s, _)| s.ptr_eq(&Rc::downgrade(self))) {
                deps.push((Rc::downgrade(self), self.version.get()));
                self.subscribers.borrow_mut().push(Rc::downgrade(&observer));
            }
        }
    }
    fn users(&self) -> Vec<Rc<Computation>> {
        let mut subscribers = self.subscribers.borrow_mut();
        subscribers.retain(|s| s.upgrade().is_some_and(|s| !s.disposed.get()));
        subscribers.iter().filter_map(Weak::upgrade).collect()
    }
    fn assert_writable(&self) {
        for user in self.users() {
            assert!(
                !user.running.get(),
                "reactive cycle: a callback cannot write a value it reads"
            );
            if let Some(output) = user.output.as_ref().and_then(Weak::upgrade) {
                output.assert_writable();
            }
        }
    }
    fn changed(&self) {
        self.version.set(self.version.get().wrapping_add(1));
        for user in self.users() {
            user.invalidate();
        }
    }
    fn refresh(&self) {
        let producer = self.producer.borrow().as_ref().and_then(Weak::upgrade);
        if let Some(producer) = producer {
            producer.run();
        }
    }
}

struct Computation {
    callback: RefCell<Option<Callback>>,
    dependencies: RefCell<Vec<(Weak<Source>, u64)>>,
    output: Option<Weak<Source>>,
    dirty: Cell<bool>,
    queued: Cell<bool>,
    running: Cell<bool>,
    disposed: Cell<bool>,
    owner: RefCell<Option<Weak<ScopeInner>>>,
    run_scope: RefCell<Option<Rc<ScopeInner>>>,
}
impl Computation {
    fn new(callback: Callback, output: Option<Weak<Source>>) -> Rc<Self> {
        Rc::new(Self {
            callback: RefCell::new(Some(callback)),
            dependencies: RefCell::default(),
            output,
            dirty: Cell::new(true),
            queued: Cell::new(false),
            running: Cell::new(false),
            disposed: Cell::new(false),
            owner: RefCell::default(),
            run_scope: RefCell::default(),
        })
    }
    fn invalidate(self: &Rc<Self>) {
        if self.disposed.get() || self.dirty.replace(true) {
            return;
        }
        if let Some(output) = self.output.as_ref().and_then(Weak::upgrade) {
            for user in output.users() {
                user.invalidate();
            }
        } else if !self.queued.replace(true) {
            context(|c| c.pending.push_back(Rc::downgrade(self)));
        }
    }
    fn detach(&self) {
        for (source, _) in self.dependencies.take() {
            if let Some(source) = source.upgrade() {
                source
                    .subscribers
                    .borrow_mut()
                    .retain(|s| !std::ptr::eq(s.as_ptr(), self));
            }
        }
    }
    fn dispose(&self) {
        if self.disposed.replace(true) {
            return;
        }
        self.detach();
        self.queued.set(false);
        context(|c| {
            c.pending
                .retain(|queued| !std::ptr::eq(queued.as_ptr(), self))
        });
        if let Some(owner) = self.owner.take().and_then(|o| o.upgrade()) {
            owner
                .computations
                .borrow_mut()
                .retain(|c| !std::ptr::eq(&**c, self));
        }
        let callback = self.callback.borrow_mut().take();
        drop(callback);
        if let Some(scope) = self.run_scope.take() {
            scope.dispose();
        }
    }
    fn run(self: &Rc<Self>) {
        assert!(!self.disposed.get(), "reading a disposed computation");
        if !self.dirty.get() {
            return;
        }
        assert!(!self.running.replace(true), "reactive cycle");
        let previous_observer = context(|c| {
            c.execution_depth += 1;
            c.observer.take()
        });
        let result = catch_unwind(AssertUnwindSafe(|| {
            let dependencies = self.dependencies.borrow().clone();
            for (source, _) in &dependencies {
                if let Some(source) = source.upgrade() {
                    source.refresh();
                }
            }
            let unchanged = !dependencies.is_empty()
                && dependencies.iter().all(|(source, version)| {
                    source
                        .upgrade()
                        .is_some_and(|s| s.version.get() == *version)
                });
            self.dirty.set(false);
            if unchanged {
                return;
            }
            self.detach();
            if let Some(scope) = self.run_scope.take() {
                scope.dispose();
            }
            let scope = Rc::new(ScopeInner::default());
            *self.run_scope.borrow_mut() = Some(scope.clone());
            let previous_owner = context(|c| {
                c.observer = Some(Rc::downgrade(self));
                c.owner.replace(Rc::downgrade(&scope))
            });
            let mut callback = self
                .callback
                .borrow_mut()
                .take()
                .expect("missing reactive callback");
            let called = catch_unwind(AssertUnwindSafe(&mut callback));
            context(|c| {
                c.owner = previous_owner;
                c.observer = None;
            });
            if !self.disposed.get() {
                *self.callback.borrow_mut() = Some(callback);
            }
            if let Err(error) = called {
                resume_unwind(error);
            }
        }));
        context(|c| {
            c.observer = previous_observer;
            c.execution_depth -= 1;
        });
        self.running.set(false);
        if let Err(error) = result {
            self.dispose();
            resume_unwind(error);
        }
    }
}

fn flush() {
    let start = context(|c| {
        if c.batch_depth > 0 || c.execution_depth > 0 || c.flushing {
            false
        } else {
            c.flushing = true;
            true
        }
    });
    if !start {
        return;
    }
    let result = catch_unwind(AssertUnwindSafe(|| loop {
        let next = context(|c| c.pending.pop_front());
        let Some(next) = next else { break };
        if let Some(next) = next.upgrade() {
            next.queued.set(false);
            if !next.disposed.get() {
                next.run();
            }
        }
    }));
    context(|c| c.flushing = false);
    if let Err(error) = result {
        resume_unwind(error);
    }
}

fn register(computation: &Rc<Computation>) -> bool {
    let owner = context(|c| c.owner.clone()).and_then(|o| o.upgrade());
    if let Some(owner) = owner {
        assert!(!owner.disposed.get(), "scope is disposed");
        *computation.owner.borrow_mut() = Some(Rc::downgrade(&owner));
        owner.computations.borrow_mut().push(computation.clone());
        true
    } else {
        false
    }
}

struct SignalInner<T> {
    value: RefCell<T>,
    source: Rc<Source>,
    updating: Cell<bool>,
}
/// A writable value. Clones share the same value and subscriptions.
pub struct Signal<T> {
    inner: Rc<SignalInner<T>>,
}
impl<T> Clone for Signal<T> {
    fn clone(&self) -> Self {
        Self {
            inner: self.inner.clone(),
        }
    }
}
/// Creates a typed signal on the current thread.
pub fn signal<T: Clone + PartialEq + 'static>(value: T) -> Signal<T> {
    Signal {
        inner: Rc::new(SignalInner {
            value: RefCell::new(value),
            source: Rc::default(),
            updating: Cell::new(false),
        }),
    }
}
impl<T: Clone + PartialEq + 'static> Signal<T> {
    pub fn get(&self) -> T {
        self.with(Clone::clone)
    }
    /// Reads by reference; the closure must not write this same signal.
    pub fn with<R>(&self, read: impl FnOnce(&T) -> R) -> R {
        self.inner.source.track();
        read(&self.inner.value.borrow())
    }
    pub fn set(&self, value: T) {
        assert!(
            !self.inner.updating.get(),
            "cannot set a signal inside its update closure"
        );
        if *self.inner.value.borrow() == value {
            return;
        }
        self.inner.source.assert_writable();
        *self.inner.value.borrow_mut() = value;
        self.inner.source.changed();
        flush();
    }
    /// Updates a local copy, committing once after the closure returns successfully.
    pub fn update(&self, update: impl FnOnce(&mut T)) {
        assert!(
            !self.inner.updating.replace(true),
            "nested update of the same signal"
        );
        let result = catch_unwind(AssertUnwindSafe(|| {
            let mut value = self.inner.value.borrow().clone();
            update(&mut value);
            value
        }));
        self.inner.updating.set(false);
        match result {
            Ok(value) => self.set(value),
            Err(error) => resume_unwind(error),
        }
    }
}

struct MemoInner<T> {
    value: RefCell<Option<T>>,
    source: Rc<Source>,
    computation: RefCell<Option<Rc<Computation>>>,
}
/// A lazily refreshed derived value. Equal outputs suppress downstream effects.
pub struct Memo<T> {
    inner: Rc<MemoInner<T>>,
}
impl<T> Clone for Memo<T> {
    fn clone(&self) -> Self {
        Self {
            inner: self.inner.clone(),
        }
    }
}
pub fn memo<T: Clone + PartialEq + 'static>(compute: impl Fn() -> T + 'static) -> Memo<T> {
    let inner = Rc::new(MemoInner {
        value: RefCell::new(None),
        source: Rc::default(),
        computation: RefCell::default(),
    });
    let weak = Rc::downgrade(&inner);
    let computation = Computation::new(
        Box::new(move || {
            if let Some(inner) = weak.upgrade() {
                let value = compute();
                if inner.value.borrow().as_ref() != Some(&value) {
                    *inner.value.borrow_mut() = Some(value);
                    inner.source.changed();
                }
            }
        }),
        Some(Rc::downgrade(&inner.source)),
    );
    *inner.source.producer.borrow_mut() = Some(Rc::downgrade(&computation));
    *inner.computation.borrow_mut() = Some(computation.clone());
    computation.run();
    register(&computation);
    Memo { inner }
}
impl<T: Clone + PartialEq + 'static> Memo<T> {
    pub fn get(&self) -> T {
        self.with(Clone::clone)
    }
    pub fn with<R>(&self, read: impl FnOnce(&T) -> R) -> R {
        self.inner.source.refresh();
        self.inner.source.track();
        read(
            self.inner
                .value
                .borrow()
                .as_ref()
                .expect("memo is not initialized"),
        )
    }
}
impl<T> Drop for MemoInner<T> {
    fn drop(&mut self) {
        if let Some(computation) = self.computation.get_mut().take() {
            computation.dispose();
        }
    }
}

/// A standalone subscription guard, or a handle to an effect owned by its scope.
pub struct Effect {
    computation: Rc<Computation>,
    scoped: bool,
}
impl Effect {
    pub fn dispose(&self) {
        self.computation.dispose();
    }
}
impl Drop for Effect {
    fn drop(&mut self) {
        if !self.scoped {
            self.computation.dispose();
        }
    }
}
/// Runs immediately, tracking signal and memo reads. A current scope retains the effect.
pub fn effect(callback: impl FnMut() + 'static) -> Effect {
    let computation = Computation::new(Box::new(callback), None);
    computation.run();
    let scoped = register(&computation);
    flush();
    Effect {
        computation,
        scoped,
    }
}

#[derive(Default)]
struct ScopeInner {
    disposed: Cell<bool>,
    computations: RefCell<Vec<Rc<Computation>>>,
    children: RefCell<Vec<Weak<ScopeInner>>>,
    cleanups: RefCell<Vec<Cleanup>>,
}
impl ScopeInner {
    fn dispose(&self) {
        if self.disposed.replace(true) {
            return;
        }
        let mut error = None;
        for child in self
            .children
            .take()
            .into_iter()
            .rev()
            .filter_map(|x| x.upgrade())
        {
            if let Err(e) = catch_unwind(AssertUnwindSafe(|| child.dispose())) {
                error.get_or_insert(e);
            }
        }
        for computation in self.computations.take().into_iter().rev() {
            if let Err(e) = catch_unwind(AssertUnwindSafe(|| computation.dispose())) {
                error.get_or_insert(e);
            }
        }
        for cleanup in self.cleanups.take().into_iter().rev() {
            if let Err(e) = catch_unwind(AssertUnwindSafe(|| untrack(cleanup))) {
                error.get_or_insert(e);
            }
        }
        if let Some(error) = error {
            if !std::thread::panicking() {
                resume_unwind(error);
            }
        }
    }
}
/// Owns subscriptions and cleanup callbacks until disposed or dropped.
pub struct Scope {
    inner: Rc<ScopeInner>,
}
impl Default for Scope {
    fn default() -> Self {
        Self::new()
    }
}
impl Scope {
    /// Creates an explicitly owned scope, unaffected by the current observer rerunning.
    pub fn detached() -> Self {
        Self {
            inner: Rc::new(ScopeInner::default()),
        }
    }
    pub fn new() -> Self {
        let inner = Rc::new(ScopeInner::default());
        if let Some(parent) = context(|c| c.owner.clone()).and_then(|x| x.upgrade()) {
            assert!(!parent.disposed.get(), "scope is disposed");
            let mut children = parent.children.borrow_mut();
            children.retain(|s| s.upgrade().is_some_and(|s| !s.disposed.get()));
            children.push(Rc::downgrade(&inner));
        }
        Self { inner }
    }
    pub fn run<R>(&self, f: impl FnOnce() -> R) -> R {
        assert!(!self.inner.disposed.get(), "scope is disposed");
        let previous = context(|c| c.owner.replace(Rc::downgrade(&self.inner)));
        let result = catch_unwind(AssertUnwindSafe(f));
        context(|c| c.owner = previous);
        match result {
            Ok(value) => value,
            Err(error) => {
                let _ = catch_unwind(AssertUnwindSafe(|| self.inner.dispose()));
                resume_unwind(error)
            }
        }
    }
    pub fn dispose(&self) {
        self.inner.dispose();
    }
}
impl Drop for Scope {
    fn drop(&mut self) {
        self.inner.dispose();
    }
}
/// Runs before the current effect reruns, or when the current scope is disposed.
pub fn on_cleanup(cleanup: impl FnOnce() + 'static) {
    assert!(
        try_on_cleanup(cleanup),
        "on_cleanup requires a scope or effect"
    );
}
/// Registers cleanup when a scope or effect owns this call.
pub fn try_on_cleanup(cleanup: impl FnOnce() + 'static) -> bool {
    let Some(owner) = context(|c| c.owner.clone()).and_then(|o| o.upgrade()) else {
        return false;
    };
    assert!(!owner.disposed.get(), "scope is disposed");
    owner.cleanups.borrow_mut().push(Box::new(cleanup));
    true
}
/// Coalesces writes until the outermost batch returns. Values are readable immediately.
pub fn batch<R>(f: impl FnOnce() -> R) -> R {
    context(|c| c.batch_depth += 1);
    let result = catch_unwind(AssertUnwindSafe(f));
    context(|c| c.batch_depth -= 1);
    let flushed = catch_unwind(AssertUnwindSafe(flush));
    match result {
        Err(error) => resume_unwind(error),
        Ok(value) => {
            if let Err(error) = flushed {
                resume_unwind(error);
            }
            value
        }
    }
}
/// Reads without subscribing the current effect or memo.
pub fn untrack<R>(f: impl FnOnce() -> R) -> R {
    let previous = context(|c| c.observer.take());
    let result = catch_unwind(AssertUnwindSafe(f));
    context(|c| c.observer = previous);
    match result {
        Ok(value) => value,
        Err(error) => resume_unwind(error),
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    fn panics(f: impl FnOnce()) {
        assert!(catch_unwind(AssertUnwindSafe(f)).is_err());
    }

    #[test]
    fn typed_models_and_updates_can_read_the_signal() {
        #[derive(Clone, PartialEq, Debug)]
        struct Model {
            title: String,
            rows: Vec<i32>,
        }
        let value = signal(Model {
            title: "Tasks".into(),
            rows: vec![1],
        });
        value.update(|model| {
            assert_eq!(value.get().rows, vec![1]);
            model.rows.push(2);
        });
        assert_eq!(value.with(|model| model.rows.len()), 2);
        panics(|| {
            value.update(|model| {
                model.rows.push(3);
                panic!("cancel");
            })
        });
        assert_eq!(value.get().rows, vec![1, 2]);
        value.update(|model| model.title = "Done".into());
        assert_eq!(value.get().title, "Done");
    }

    #[test]
    fn effects_are_independent_and_equal_writes_are_silent() {
        let a = signal(0);
        let b = signal(0);
        let calls = Rc::new(Cell::new(0));
        let count = calls.clone();
        let source = a.clone();
        let effect = effect(move || {
            source.get();
            count.set(count.get() + 1);
        });
        b.set(1);
        a.set(0);
        assert_eq!(calls.get(), 1);
        a.set(2);
        assert_eq!(calls.get(), 2);
        drop(effect);
        a.set(3);
        assert_eq!(calls.get(), 2);
        assert!(a.inner.source.users().is_empty());
    }

    #[test]
    fn memo_diamond_batches_are_glitch_free() {
        let input = signal(1);
        let a = input.clone();
        let left = memo(move || a.get() * 2);
        let a = input.clone();
        let right = memo(move || a.get() * 3);
        let seen = Rc::new(RefCell::new(Vec::new()));
        let out = seen.clone();
        let _effect = effect(move || out.borrow_mut().push((left.get(), right.get())));
        batch(|| {
            input.set(2);
            batch(|| input.set(3));
        });
        assert_eq!(*seen.borrow(), vec![(2, 3), (6, 9)]);
    }

    #[test]
    fn memo_equality_and_dynamic_branches() {
        let choose = signal(true);
        let a = signal(1);
        let b = signal(3);
        let select = choose.clone();
        let aa = a.clone();
        let bb = b.clone();
        let parity = memo(move || {
            if select.get() {
                aa.get() % 2
            } else {
                bb.get() % 2
            }
        });
        let calls = Rc::new(Cell::new(0));
        let count = calls.clone();
        let _effect = effect(move || {
            parity.get();
            count.set(count.get() + 1);
        });
        a.set(3);
        assert_eq!(calls.get(), 1);
        choose.set(false);
        assert_eq!(calls.get(), 1);
        assert!(a.inner.source.users().is_empty());
        a.set(2);
        assert_eq!(calls.get(), 1);
        b.set(4);
        assert_eq!(calls.get(), 2);
    }

    #[test]
    fn scoped_effects_and_cleanup_are_owned_without_guards() {
        let source = signal(0);
        let calls = Rc::new(Cell::new(0));
        let cleaned = Rc::new(Cell::new(0));
        for _ in 0..1000 {
            let scope = Scope::new();
            let s = source.clone();
            let count = calls.clone();
            let cleanup = cleaned.clone();
            scope.run(|| {
                effect(move || {
                    s.get();
                    count.set(count.get() + 1);
                });
                on_cleanup(move || cleanup.set(cleanup.get() + 1));
            });
            drop(scope);
            assert!(source.inner.source.users().is_empty());
        }
        source.set(1);
        assert_eq!(calls.get(), 1000);
        assert_eq!(cleaned.get(), 1000);
    }

    #[test]
    fn nested_effects_mount_and_unmount_on_parent_reruns() {
        let visible = signal(true);
        let value = signal(0);
        let calls = Rc::new(Cell::new(0));
        let cleaned = Rc::new(Cell::new(0));
        let show = visible.clone();
        let source = value.clone();
        let count = calls.clone();
        let clean = cleaned.clone();
        let parent = effect(move || {
            if show.get() {
                let source = source.clone();
                let count = count.clone();
                let clean = clean.clone();
                effect(move || {
                    source.get();
                    count.set(count.get() + 1);
                });
                on_cleanup(move || clean.set(clean.get() + 1));
            }
        });
        value.set(1);
        assert_eq!(calls.get(), 2);
        visible.set(false);
        assert_eq!(cleaned.get(), 1);
        value.set(2);
        assert_eq!(calls.get(), 2);
        assert!(value.inner.source.users().is_empty());
        visible.set(true);
        assert_eq!(calls.get(), 3);
        drop(parent);
        assert_eq!(cleaned.get(), 2);
    }

    #[test]
    fn effect_cleanup_runs_before_next_callback() {
        let source = signal(0);
        let input = source.clone();
        let events = Rc::new(RefCell::new(Vec::new()));
        let out = events.clone();
        let guard = effect(move || {
            let value = input.get();
            out.borrow_mut().push(format!("run {value}"));
            let out = out.clone();
            on_cleanup(move || out.borrow_mut().push(format!("clean {value}")));
        });
        source.set(1);
        drop(guard);
        assert_eq!(*events.borrow(), ["run 0", "clean 0", "run 1", "clean 1"]);
    }

    #[test]
    fn effects_can_write_independent_signals_without_reentrant_borrows() {
        let input = signal(0);
        let output = signal(0);
        let source = input.clone();
        let target = output.clone();
        let _effect = effect(move || target.set(source.get() * 2));
        let seen = Rc::new(Cell::new(0));
        let observed = seen.clone();
        let value = output.clone();
        let _sink = effect(move || observed.set(value.get()));
        input.set(4);
        assert_eq!(seen.get(), 8);
        let same = input.clone();
        panics(|| {
            effect(move || same.set(same.get() + 1));
        });
        assert_eq!(input.get(), 4);
        input.set(5);
        assert_eq!(seen.get(), 10);
    }

    #[test]
    fn untrack_and_panics_restore_thread_context() {
        let source = signal(0);
        let value = source.clone();
        let calls = Rc::new(Cell::new(0));
        let count = calls.clone();
        let _effect = effect(move || {
            untrack(|| value.get());
            count.set(count.get() + 1);
        });
        source.set(1);
        assert_eq!(calls.get(), 1);
        panics(|| untrack(|| panic!("test")));
        panics(|| {
            batch(|| {
                source.set(2);
                panic!("test")
            })
        });
        assert_eq!(source.get(), 2);
        context(|c| {
            assert_eq!(c.batch_depth, 0);
            assert_eq!(c.execution_depth, 0);
            assert!(c.observer.is_none());
            assert!(!c.flushing);
        });
        let scope = Scope::new();
        let clean = Rc::new(Cell::new(false));
        let cleanup = clean.clone();
        panics(|| {
            scope.run(|| {
                on_cleanup(move || cleanup.set(true));
                panic!("mount")
            })
        });
        assert!(clean.get());
    }

    #[test]
    fn cleanup_panic_still_disposes_all_resources() {
        let scope = Scope::new();
        let source = signal(1);
        let value = source.clone();
        let cleaned = Rc::new(Cell::new(false));
        let done = cleaned.clone();
        scope.run(|| {
            effect(move || {
                value.get();
            });
            on_cleanup(move || done.set(true));
            on_cleanup(|| panic!("cleanup"));
        });
        panics(|| scope.dispose());
        assert!(cleaned.get());
        assert!(source.inner.source.users().is_empty());
    }

    #[test]
    fn scoped_memo_and_effect_release_captured_models() {
        let model = Rc::new(());
        let weak = Rc::downgrade(&model);
        let scope = Scope::new();
        scope.run(|| {
            let memo = memo(move || {
                let _ = &model;
                1
            });
            effect(move || {
                memo.get();
            });
        });
        assert!(weak.upgrade().is_some());
        drop(scope);
        assert!(weak.upgrade().is_none());
    }

    #[test]
    fn explicit_child_scope_follows_parent_lifetime() {
        let parent = Scope::new();
        let source = signal(0);
        let value = source.clone();
        let calls = Rc::new(Cell::new(0));
        let count = calls.clone();
        let child = parent.run(|| {
            let child = Scope::new();
            child.run(|| {
                effect(move || {
                    value.get();
                    count.set(count.get() + 1);
                });
            });
            child
        });
        parent.dispose();
        source.set(1);
        assert_eq!(calls.get(), 1);
        panics(|| child.run(|| {}));
    }
}

#[cfg(test)]
mod lifecycle_tests {
    use super::*;
    #[test]
    fn detached_keyed_rows_preserve_local_state_until_removed() {
        struct Row {
            _scope: Scope,
            local: Signal<i32>,
        }
        let keys = signal(vec![1, 2]);
        let source = keys.clone();
        let rows = Rc::new(RefCell::new(std::collections::BTreeMap::<i32, Row>::new()));
        let mounted = rows.clone();
        let cleaned = Rc::new(Cell::new(0));
        let cleanup_count = cleaned.clone();
        let list = effect(move || {
            let keys = source.get();
            mounted.borrow_mut().retain(|key, _| keys.contains(key));
            for key in keys {
                if !mounted.borrow().contains_key(&key) {
                    let scope = Scope::detached();
                    let cleaned = cleanup_count.clone();
                    let local = scope.run(|| {
                        on_cleanup(move || cleaned.set(cleaned.get() + 1));
                        let local = signal(0);
                        let read = local.clone();
                        effect(move || {
                            read.get();
                        });
                        local
                    });
                    mounted.borrow_mut().insert(
                        key,
                        Row {
                            _scope: scope,
                            local,
                        },
                    );
                }
            }
        });
        rows.borrow()[&1].local.set(7);
        keys.set(vec![2, 1, 3]);
        assert_eq!(rows.borrow()[&1].local.get(), 7);
        assert_eq!(cleaned.get(), 0);
        keys.set(vec![2, 3]);
        assert_eq!(cleaned.get(), 1);
        drop(list);
        rows.borrow_mut().clear();
        assert_eq!(cleaned.get(), 3);
    }
    #[test]
    fn disposed_queued_effect_never_runs() {
        let value = signal(0);
        let source = value.clone();
        let count = Rc::new(Cell::new(0));
        let calls = count.clone();
        let effect = effect(move || {
            source.get();
            calls.set(calls.get() + 1);
        });
        batch(|| {
            value.set(1);
            effect.dispose();
        });
        assert_eq!(count.get(), 1);
    }
    #[test]
    fn callback_panic_disposes_its_children_and_restores_scheduler() {
        let value = signal(0);
        let source = value.clone();
        let released = Rc::new(Cell::new(0));
        let cleanup = released.clone();
        let _effect = effect(move || {
            let n = source.get();
            let cleanup = cleanup.clone();
            on_cleanup(move || cleanup.set(cleanup.get() + 1));
            assert_ne!(n, 1);
        });
        assert!(catch_unwind(AssertUnwindSafe(|| value.set(1))).is_err());
        assert_eq!(released.get(), 2);
        assert!(value.inner.source.users().is_empty());
        let other = signal(1);
        let source = other.clone();
        let _new = effect(move || {
            source.get();
        });
        other.set(2);
        context(|c| {
            assert_eq!(c.execution_depth, 0);
            assert!(!c.flushing);
            assert!(c.owner.is_none());
            assert!(c.observer.is_none());
        });
    }
}
