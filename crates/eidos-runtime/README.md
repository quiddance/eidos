# Eidos runtime

The runtime owns reactive state and a Taffy layout tree. Native adapters own controls, text measurement, input events, and drawing. The compiler registers an app through the [C ABI](../../include/eidos.h); the runtime does not parse app declarations.

## Rust graph

`Reactive` stores string values. A signal is writable, a computed value derives a string, and an effect applies values to something outside the graph. Reads inside a callback establish its dependencies. Each execution replaces those dependencies, so conditional reads work without an explicit dependency list.

```rust
use eidos_runtime::reactive::{Reactive, Scope};
use std::{cell::RefCell, rc::Rc};

let mut graph = Reactive::default();
let mut scope = Scope::default();
let count = scope.own(graph.signal("0"));
let label = scope.own(graph.computed(move |graph| {
    format!("Count: {}", graph.get(count))
}));
let rendered = Rc::new(RefCell::new(String::new()));
let output = rendered.clone();
scope.own(graph.effect(move |graph| {
    *output.borrow_mut() = graph.get(label);
}));

graph.batch(|graph| {
    graph.set(count, "1");
    graph.set(count, "2");
});
assert_eq!(&*rendered.borrow(), "Count: 2");
scope.dispose(&mut graph);
```

Effects run immediately when registered. Later signal writes flush affected effects synchronously, unless a batch is open. Nested batches flush when the outer batch ends. Computed values are refreshed before their consumers; assigning an equal string or deriving the same output does not rerun downstream effects.

Callbacks can call `get` and update external state. They cannot set signals, create or dispose graph nodes, or open or close batches. The runtime rejects those operations before changing the graph. Keep computed callbacks pure, and put state changes in event handlers outside reactive callbacks. Callback panics propagate to Rust callers; tracking and callback ownership are restored during unwinding.

`Scope` has an explicit lifetime. Register owned handles with `own`, add resource release functions with `on_cleanup`, and call `dispose(&mut graph)` when the owner closes. Disposal removes owned nodes in reverse registration order, then runs cleanup functions in reverse order. Dropping a `Scope` alone does not dispose graph nodes or execute cleanup. Dropping the graph releases its stored closures, but does not execute scope cleanup functions. Cleanup functions should not panic.

Disposing a node also disposes its subscribers, including subscribers owned by another scope. Keep shared source signals outside shorter-lived scopes. Handles are never reused within a graph; reading a disposed handle panics. Handles belong to their creating graph and must not be passed to another graph.

## Native integration

Create one `EidosApp` on the UI thread, then register signals and computed templates before nodes. Computed templates interpolate existing values with `{name}`. Register nodes parent-first, with one root. Native adapters connect their control events to `eidos_set` or `eidos_action`.

After an event, drain `eidos_poll_dirty`, read each changed node with `eidos_text`, and apply that property to its native control. Run `eidos_layout` with the available size and the native measurement callback, then obtain parent-relative frames with `eidos_rect`. Dirty polling drains a synchronous queue; it does not need a timer.

The measurement callback receives logical dimensions. A negative constraint means unconstrained; zero can represent a minimum-content measurement. Return the native control's measured size. Taffy caches measurements and invalidates them when node text changes. When a font, display scale, or other native intrinsic-size input changes, call `eidos_invalidate_measurements` before layout. Repeated layout with unchanged inputs can reuse the cache.

All C calls must stay on the creating thread and must not overlap. Measurement callbacks must not reenter the app. Pass valid NUL-terminated UTF-8 strings and writable output pointers. Returned strings belong to the runtime; copy them before the next mutation. `eidos_get` uses a shared result buffer, so copy its return value before another `eidos_get` call. Destroy the app exactly once after native callbacks have been disconnected.

Status functions return `1` on success and `0` on error; `eidos_poll_dirty` also returns `0` for an empty queue. Read `eidos_last_error` after a failed operation. Null pointers are checked, but the ABI cannot validate dangling or forged pointers. Rust panics are caught at the C boundary and reported as runtime errors.
