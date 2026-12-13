# Rust and native views

Eidos keeps application state and layout in Rust. The native host owns platform views and delivers their events back to the application. The boundary is the C ABI in [`eidos_ui.h`](../include/eidos_ui.h).

For a standalone app, start with [platform setup](platforms.md). To mount an Eidos view in an existing app, use the [native host APIs](native-integration.md). This reference covers the code that implements a host.

Build the Rust library, generated header and native host from the same Eidos revision. The ABI only supports in-process use with matching versions.

## Ownership and failures

Create, update, and destroy an application on the same UI thread. Callbacks cannot reenter that application while a bridge call is active. Signals and UI handles stay on that thread. Background work must deliver its result there before changing state.

Functions returning a status use `1` for success and `0` for failure. Read `eidos_ui_last_error` after a failed call. Rust panics are caught at the boundary and do not unwind through native code. An application factory that fails returns a null pointer.

The host owns the application pointer until it calls `eidos_ui_destroy`. Conditional views and removed keyed rows dispose their reactive subscriptions. Native hosts destroy the matching platform objects when they receive removal commands.

## Run the host loop

1. Call `eidos_app_create()` or a [custom factory](native-integration.md#embed-a-section-with-a-variable-height). Install the [worker waker](#native-extensions-and-worker-delivery), then send `EIDOS_LAUNCH` once through `eidos_ui_lifecycle`.
2. Drain [update batches](#update-batches) and create the native views. Call [layout](#events-and-layout), apply the frames and repeat while changes remain. Before the next mutating call, copy any data the toolkit needs to keep.
3. When native events or worker messages arrive, deliver them on the UI thread and repeat the update and layout steps. Wait for another event once the tree settles.
4. Send `EIDOS_CLOSING`, call `eidos_ui_clear_waker` and cancel outstanding native work. Disconnect callbacks before `eidos_ui_destroy`. Complete cleanup even if a closing callback fails.

## Update batches

`eidos_ui_updates` returns an ordered array of commands. Read the operation before interpreting the ID and payload. For view updates, the ID identifies the view. Other operations use it for requests, resources or registrations. Byte slices carry UTF-8 text with an explicit length or binary data depending on the operation.

Grid geometry uses ordinary container views. `EIDOS_UI_STACK` also creates a native container, with later children above earlier children. Hosts preserve this stacking order when applying `EIDOS_MOVE`.

Creation commands arrive before their children. Removal commands arrive after their children. A move changes a view's position among siblings while retaining the native object. Removed IDs are never reused within an application instance.

Appearance commands contain a complete property snapshot and presence mask. A cleared bit restores the corresponding native default. Shared colors use packed RGBA values. Platform-specific fields apply only to their named backend.

Apply the complete batch before calling another mutating bridge function. The returned arrays and strings belong to Rust and are valid until the next mutating call. Copy only data the native toolkit needs to retain. Empty slices can have a null data pointer, and strings are not NUL-terminated. Control text cannot contain a NUL character.

## Events and layout

Native button, text-edit, and toggle events call `eidos_ui_event`. Rust validates the view and event type, updates the relevant state, and queues any resulting property changes. The host drains those changes and asks for layout.

`eidos_ui_layout` uses Taffy and a native measurement callback. It returns changed frames in logical pixels, relative to the application's root. A native view nested under another native view subtracts its parent's origin when applying its frame. Scroll hosts also account for their current offset.

Viewport subscribers run before layout borrows the tree. If they create, remove or change native views, layout returns an empty frame batch until the host drains and applies those commands. Continue the normal update/layout loop before measuring the new view tree. Pure geometry changes can be resolved in the same layout call.

Call `eidos_ui_invalidate_measurements` when system font metrics or scale change, or when attachment applies control templates that affect size. Run layout again at the current width. An unchanged layout returns an empty frame batch. Idle applications do not need to poll the bridge each frame.

### Measure a section at a given width

For a width-constrained section, call `eidos_ui_layout_intrinsic` with the proposed width and an `EidosUiSize` output. The function commits changed frames and returns the preferred root size, even when the frame batch is empty. A preferred height of `-1` means the host must apply pending commands and retry. A subsequent `eidos_ui_layout` call restores fixed sizing.

### Exchange host messages

`eidos_ui_snapshot` delivers an application-defined payload to the selected root. Copy each `EIDOS_HOST_INTENT` payload from the command's `text` bytes and deliver it after the batch on the owning UI loop. Both directions accept binary messages up to 1 MiB.

## Virtual lists

`EIDOS_UI_VIRTUAL_LIST` owns the currently mounted row views. The host sends its logical scroll offset and viewport size through `eidos_ui_scroll`. `EIDOS_SET_VIRTUAL` supplies the estimated content extent and any offset correction after native row measurement. Offsets and extents use 64-bit floating-point values. Row frames stay close to the viewport even for large collections.

Rows do not need declared heights. Layout measures the mounted rows, updates the height index, and may enqueue another batch to fill the viewport or preserve the visible anchor. Apply the returned frames before draining that batch. Continue applying updates and layout until they settle. Defer scroll callbacks produced by native geometry changes so they cannot reenter Rust.

The native scroll surface can use a bounded physical track. Convert scrollbar positions to logical offsets, and add the current physical offset when placing a direct row child. Pointer and wheel movement should retain the platform's logical distance. Native hosts clip rows to the viewport.

## Retained drawings

`EIDOS_UI_CANVAS` receives `EIDOS_SET_DRAWING` commands. Each drawing has a logical width and height, an array of numeric drawing operations, and borrowed UTF-8 text. Copy the operations and text before another mutating bridge call. Replay the copy during native painting. Painting does not call into Rust.

Fit the drawing proportionally inside the canvas and center it in the available space. Colors use packed RGBA. Text positions refer to the top-left of the text box. Paths use nonzero winding and are consumed by fill, stroke, or clip. Save and restore scope transforms and clipping.

Send local pointer coordinates through `eidos_ui_pointer_v2`. The older `eidos_ui_pointer` supports a subset of the event fields. Rust maps them to drawing coordinates and tracks presses through release or cancellation. Disconnect native callbacks when removing a canvas. An accessible canvas label describes the surface. Application controls provide access to the content and actions within it.

## Native extensions and worker delivery

Kind `EIDOS_UI_EXTENSION` identifies a registered native extension. Construction carries its name, version, and borrowed binary properties. Property commands replace the complete payload. Copy bytes before mutating calls. Send validated native events with `eidos_ui_extension_event`, and notify intrinsic-size changes with `eidos_ui_invalidate_node`. Dispose native callbacks when removing the component.

See the [control](native-controls-contract.md) and [editing](native-editing-contract.md) contracts for versioned property and event layouts.

Install a thread-safe wake callback with `eidos_ui_set_waker`. It schedules work on the owning UI loop. It must not call Rust inline from a worker. Call `eidos_ui_dispatch` on the UI thread, then drain resulting native commands and layout. Remove the waker before disposing the host. Forward application state through `eidos_ui_lifecycle`. The [integration guide](native-integration.md) covers scoped channels and host ownership.

## System service requests

For `EIDOS_SERVICE_REQUEST`, read the request ID from `id`, the operation from `kind` and the operands from `text` and `label`. Request IDs have a separate namespace from view IDs. `EIDOS_SERVICE_CANCEL` cancels a request. Neither operation creates or updates a view.

Copy service operands before releasing the borrowed batch. Defer work and replies to the native event loop so a service cannot reenter Rust while the host is applying a batch. Remove cancelled queued work before execution. Native teardown cancels outstanding work and deliveries before destroying the application pointer.

Return results through `eidos_ui_service_result`. Capability results are an eight-byte little-endian operation bitmask. String results and error messages are UTF-8. Unit results and absent values have empty payloads. The header defines operation codes, result statuses and payload limits. Service statuses differ from the bridge function's own `1`/`0` success result. Rust validates payloads and suppresses duplicate, cancelled and unknown replies.

Application code uses the typed [system service API](system-services.md), without native request identifiers.

## Native image resources

For `EIDOS_IMAGE_REGISTER`, `id` is the resource identifier, `index` is version 1, `kind` selects PNG or JPEG, and `text` borrows the encoded bytes. Resource identifiers have a separate namespace from view and service identifiers. Rust retains the immutable source through the borrowed batch. The host copies its bytes before releasing that batch. Image bindings use small native-extension payloads containing the resource identifier, binding revision, fit and description. Fit or description changes do not resend the image bytes.

`EIDOS_IMAGE_RELEASE` follows the update or removal that drops the final binding. Start bounded asynchronous decoding after the borrowed batch ends, so a release can cancel queued work before it starts. Active jobs retain their buffers and reservations until their workers retire. Deliver status on the owning UI loop and discard results for retired bindings or closed hosts. See the [native image contract](native-images-contract.md) for payload layouts, limits and cancellation rules.

## Environment snapshots

Pass exactly 12 little-endian bytes to `eidos_ui_environment`. Encode a `u32` version of 1, a `u32` color preference (0 unknown, 1 light, 2 dark), and a `u32` motion preference (0 unknown, 1 allow, 2 reduce). The host copies or constructs this small snapshot before delivery on its owning UI thread. Malformed snapshots return an error without changing state.

Deliver outside borrowed batches and layout callbacks. Environment effects can mount or remove views, so drain resulting commands before measuring. Equal snapshots have no effect. Valid snapshots after `Closing` are ignored. Dispose native observers and queued deliveries during host teardown. Application code reads the scoped memo described in [Native environment preferences](environment.md).

## Native focus

`EIDOS_REQUEST_FOCUS` (operation 13) identifies a target element in `id`. `EIDOS_OBSERVE_FOCUS` (operation 14) has `id` zero and starts observation once per host. Both have empty payloads. Create the native coordinator lazily for either command. Defer requests until the borrowed batch and layout finish. Recheck the target's lifetime, visibility, enabled state and active window before making one native attempt.

Send exactly 12 little-endian bytes to `eidos_ui_focus`. Include `u32` version 1, a native input-owner ID and a hardware-navigation-owner ID. Zero means no owner. Map internal editors to their owning Eidos control. The two owners may differ. Their order and duplication do not affect per-element membership. Unknown or removed IDs are filtered out, malformed snapshots leave state unchanged, and valid snapshots after `Closing` are ignored.

Deliver outside borrowed bridge calls. Rust publishes changed observed memberships atomically and can enqueue native mutations from effects. Drain those updates before measuring. Dispose native observation and queued requests when the host closes. The [focus guide](focus.md) covers application API and platform behavior.

## Scoped keyboard commands

`EIDOS_SHORTCUT_UPSERT` (15) carries a private registration ID, its owning container in `parent`, and version 1 in `index`. Its 28-byte little-endian payload contains a revision (`u64`), key kind, key value, modifiers, enabled flag, and editing policy (five `u32` values). The label is separate UTF-8 text. `EIDOS_SHORTCUT_REMOVE` (16) retires that registration.

Native matching consumes eligible input synchronously and queues a bounded invocation. Send 16 little-endian bytes to `eidos_ui_shortcut`. Encode version 1 (`u32`), registration ID (`u32`), and captured revision (`u64`). Delivery rechecks the current descriptor and scope. Stale actions are discarded without replaying the original key. Application code uses [typed shortcuts](shortcuts.md), without registration or container identifiers.

## Dialogs, menus, and windows

Alerts and confirmations use the scoped service queue and share native presentation ownership with file dialogs. Menus carry bounded versioned trees. Actions return private IDs and captured revisions so application model changes cannot retarget an old selection. Menu state reports native availability and presentation errors.

Independent windows use one-time process-local tokens. A native owner claims the child Rust root after releasing its borrowed command batch, then supplies that root to a normal host. Child roots are detached from the opener's scope. Pending updates in other roots wake their own native dispatchers after a Rust boundary, allowing shared signals to update independently hosted views.

See [dialogs](dialogs.md), [menus](menus.md), and [windows](windows.md) for application APIs. The [native presentation contract](native-presentations-contract.md) specifies payloads and ownership. Native embedding hosts report their actual presentation capabilities. They do not gain authority to close the embedding application's window automatically.

## Canvas interactions and copy transfers

Canvas pointer and gesture events use bounded versioned binary payloads. Scoped element registrations configure native copy sources and drop targets. Native providers copy borrowed source snapshots and load incoming data asynchronously. Revisions and session identifiers reject stale completion after cancellation or removal. See the [interaction wire contract](native-interactions-contract.md) for layouts, limits, and provider lifetimes.

## Inspection

Call `Ui::inspect()` when you need a view snapshot. It returns view IDs, parent IDs, kinds, text, and Rust source locations. Snapshot allocation happens only when requested and is separate from native property updates.

Treat view IDs as inspection and bridge identifiers. Application state composition uses Rust values and signal handles, so app code does not need to manage those IDs.
