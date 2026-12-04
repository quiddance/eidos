# Eidos state

`eidos-state` provides typed signals, derived values, and effects on one UI thread. State lives in ordinary Rust values, including structs and collections. Cloning a signal or memo shares its value; it does not copy the state.

```rust
use eidos_state::{effect, memo, signal, Signal, Memo};

struct Counter {
    count: Signal<u64>,
    doubled: Memo<u64>,
}

fn counter() -> Counter {
    let count = signal(0);
    let input = count.clone();
    let doubled = memo(move || input.get() * 2);
    Counter { count, doubled }
}

let counter = counter();
let doubled = counter.doubled.clone();
let subscription = effect(move || println!("{}", doubled.get()));
counter.count.update(|count| *count += 1);
drop(subscription);
```

`get()` returns a cloned value. `with(|value| ...)` borrows it for a short read, which avoids cloning a whole collection. `set(value)` replaces the value. `update(|value| ...)` edits a local copy and commits it once the closure returns. The update closure can read the original signal; if it panics, the original value stays unchanged. Writing that same signal from inside its `with` or `update` closure is invalid.

Signal values implement `Clone + PartialEq`. Equal writes do not notify subscribers. A memo tracks the signals and other memos it reads, refreshes when needed, and suppresses downstream effects when its output is unchanged. Dependencies follow conditional reads automatically. Keep memo calculations pure.

Effects run immediately, then rerun when their dependencies change. They can update native controls, write independent signals, and create child effects. A write to a value that the running callback depends on is a reactive cycle and panics before changing that value. Scheduling waits for the active callback to finish, so a nested update does not reenter the callback's borrowed data.

```rust
use eidos_state::{batch, signal, untrack};

let first = signal("Ada".to_owned());
let last = signal("Lovelace".to_owned());
batch(|| {
    first.set("Grace".to_owned());
    last.set("Hopper".to_owned());
});
let snapshot = untrack(|| first.get());
```

Batches combine writes into one effect flush. Reads inside a batch see the latest values. Nested batches flush when the outer batch ends. `untrack` reads without subscribing the surrounding callback. If a batch body panics, writes already made remain committed, pending effects are flushed, and the panic propagates.

## Ownership

The UI layer owns scopes for mounted views. An effect created inside a scope stays active until that scope is disposed, even when its returned handle is ignored. Outside a scope, keep the returned `Effect` guard alive for as long as the subscription is needed. `Effect::dispose` stops it immediately.

```rust
use eidos_state::{effect, on_cleanup, signal, Scope};

let count = signal(0);
let scope = Scope::new();
scope.run(|| {
    let count = count.clone();
    effect(move || println!("{}", count.get()));
    on_cleanup(|| println!("view closed"));
});
count.set(1);
drop(scope);
```

Dropping a scope or calling `dispose()` releases its effects, memos, and cleanup callbacks. A nested `Scope::new()` also follows its parent's lifetime. Signal handles can outlive a scope; a memo owned by a disposed scope cannot be read afterward.

Every effect execution has its own child scope. Before the effect reruns, that scope disposes child effects and runs its cleanup callbacks. `on_cleanup` inside an effect therefore runs before the next execution and when the effect is removed. Cleanup reads are untracked. If one cleanup panics, the remaining cleanup callbacks still run.

A keyed list needs row scopes that survive the list observer rerunning. `Scope::detached()` creates a scope with an explicit lifetime: store it alongside the row and drop it when the row is removed. Reordering the row does not dispose that scope. Detached scopes still clean up on drop.

Callbacks that panic are disposed, including their child effects. Scope construction through `run` cleans up its subscriptions if the closure panics. Observer and scheduler state are restored before the panic propagates. Handles use `Rc` and cannot cross threads; send background results to the UI thread before setting a signal.
