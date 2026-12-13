# Signals, memos and effects

Use a signal for a value you write, a memo for a value you calculate and an effect for work you want to run when a value changes. All three live on the UI thread. Eidos apps can import them from `eidos`. If you only need the state library, import them from `eidos_state`.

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

Cloning the handle lets the effect and the caller share the same counter. Calling `get()` clones the value inside it.

## Read and write a signal

| Operation | When to use it |
| --- | --- |
| `items.get()` | You need an owned copy of the value. |
| `items.with(Vec::len)` | You only need the length. Borrow the vector to avoid copying it. |
| `items.set(next)` | You already have the replacement value. |
| `items.update(\|rows\| rows.clear())` | You want to edit a copy and commit it when the closure returns. |

During `update`, a read of the signal still returns the original value. If the closure panics, the signal keeps that value. Never write to the same signal inside its `with` or `update` closure.

Signals accept owned values that implement `Clone + PartialEq + 'static`, including structs and collections. Writing an equal value skips notification.

## Follow dependencies

A memo tracks what it reads each time it runs. For example, `if filtered.get() { results.get() } else { all.get() }` only subscribes to the active collection and the flag. Keep the calculation pure. A memo refreshes on demand and skips downstream effects if its result stays equal.

An effect runs immediately and again when its dependencies change. It can update a native control, write to an independent signal or start another effect. The scheduler waits for the current callback to finish before processing nested writes.

Writing to a signal the running callback depends on creates a cycle. Eidos panics before changing that signal. If you only need a snapshot, wrap the read in `untrack`.

## Change several fields together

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

An effect that reads both names sees Grace Hopper in a single update. Inside the batch, each read sees the latest write. With nested batches, effects wait for the outermost batch to finish. A panic leaves earlier writes in place. Eidos runs pending effects before propagating the panic.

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

Dropping a scope or calling `dispose()` stops its effects, disposes its memos and runs its cleanup callbacks. A nested `Scope::new()` follows its parent's lifetime. You can keep a signal handle after disposal. Reading a memo whose scope has ended will panic.

Every effect execution has its own child scope. Before the effect reruns, that scope disposes child effects and runs its cleanup callbacks. `on_cleanup` inside an effect therefore runs before the next execution and when the effect is removed. Cleanup reads are untracked. If one cleanup panics, the remaining cleanup callbacks still run.

Use `Scope::detached()` only when you manage the lifetime yourself. For instance, a keyed list keeps a scope with each row so that changing the order preserves subscriptions. Removing the row drops its scope.

If a callback panics, Eidos disposes it and its child effects. If the closure passed to `Scope::run` panics, Eidos cleans up its subscriptions. In both cases the scheduler restores its state before propagating the panic.

## Background work

Signal handles use `Rc` and stay on their original thread. Use `Ui::channel` in an Eidos app to send results back from a worker. Set the signal in the channel's UI callback.
