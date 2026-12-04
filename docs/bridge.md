# Rust and native views

Eidos keeps application state and layout in Rust. The native host owns platform views and delivers their events back to the application. The boundary is the C ABI in [`eidos_ui.h`](../include/eidos_ui.h).

## Update batches

`eidos_ui_updates` returns an ordered array of commands. Each command has a numeric operation and view ID, fixed-size properties, and borrowed byte slices for text. Text is UTF-8 with an explicit length. The bridge does not serialize application state or interpret JSON.

Creation commands arrive before their children. Removal commands arrive after their children. A move changes a view's position among siblings while retaining the native object. Removed IDs are never reused within an application instance.

Appearance commands contain a complete property snapshot and presence mask. A cleared bit restores the corresponding native default. Shared colors use packed RGBA values; platform-specific fields apply only to their named backend.

Apply the complete batch before calling another mutating bridge function. The returned arrays and strings belong to Rust and are valid until the next mutating call. Copy only data the native toolkit needs to retain. Empty slices can have a null data pointer, and strings are not NUL-terminated. Control text cannot contain a NUL character.

## Events and layout

Native button, text-edit, and toggle events call `eidos_ui_event`. Rust validates the view and event type, updates the relevant state, and queues any resulting property changes. The host drains those changes and asks for layout.

`eidos_ui_layout` uses Taffy and a native measurement callback. It returns changed frames in logical pixels, relative to the application's root. A native view nested under another native view subtracts its parent's origin when applying its frame. Scroll hosts also account for their current offset.

The host invalidates measurements when system font metrics or scale change. An unchanged layout returns an empty frame batch. Idle applications do not need to poll the bridge each frame.

## Ownership and failures

Create, update, and destroy an application on the same UI thread. Callbacks cannot reenter that application while a bridge call is active. Signals and UI handles stay on that thread; background work must deliver its result there before changing state.

Functions returning a status use `1` for success and `0` for failure. Read `eidos_ui_last_error` after a failed call. Rust panics are caught at the boundary and do not unwind through native code. An application factory that fails returns a null pointer.

The host owns the application pointer until it calls `eidos_ui_destroy`. Conditional views and removed keyed rows dispose their reactive subscriptions. Native hosts destroy the matching platform objects when they receive removal commands.

## Inspection

Call `Ui::inspect()` when you need a view snapshot. It returns view IDs, parent IDs, kinds, text, and Rust source locations. Snapshot allocation happens only when requested and is separate from native property updates.

Treat view IDs as inspection and bridge identifiers. Application state composition uses Rust values and signal handles, so app code does not need to manage those IDs.

The ABI is currently source-coupled: build the Rust library, generated header, and native host from the same Eidos revision. It is not a stable protocol for independently upgraded libraries or remote processes.
