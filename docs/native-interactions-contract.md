# Native interactions contract

For Rust handlers and examples, see [canvas and transfer interactions](interactions.md). Use the formats below to connect native events to the [bridge](bridge.md).

Encode `EidosCommand` payloads in little-endian order. Native hosts copy borrowed command data before returning the batch. All callbacks enter on the owning UI thread after borrowed batches end. Identifiers and revisions remain private to the bridge.

## Canvas pointer events

Pass exactly 72 bytes to `eidos_ui_pointer_v2(app, EidosBytes)`.

| Offset | Type | Meaning |
|---|---|---|
| 0 | u32 | Version 1 |
| 4 | u32 | Canvas node |
| 8 | u32 | Phase down 0, move 1, up 2, cancel 3, hover 4, leave 5, wheel 6 |
| 12 | u32 | Device unknown 0, mouse 1, touch 2, pen 3 |
| 16 | u64 | Contact identifier, stable until up or cancellation |
| 24 | f64 | Monotonic timestamp in seconds, zero means unavailable |
| 32, 36 | f32 | View-local logical x, y |
| 40, 44 | u32 | Buttons and modifiers, using existing pointer bits |
| 48 | u32 | Pressure present 0 or 1 |
| 52 | f32 | Normalized pressure in 0..1, zero when absent |
| 56, 60 | f32 | Wheel delta x, y in logical pixels, positive right/down |
| 64, 68 | u32 | Reserved, zero |

All numeric values must be finite. Timestamps must be nonnegative. Wheel deltas are zero outside wheel events. Rust maps positions into the centered drawing using Contain scaling. Wheel deltas use the same scale. A contact must start inside the canvas drawing and remains captured until up/cancel, even outside its bounds. No synthetic pointer is created from trackpad pinch.

Track at most 32 active contacts per canvas. Excess contacts are ignored until their end. Cancellation occurs on native capture loss, removal, disablement, detachment, or backgrounding. The older `eidos_ui_pointer` export supplies an unknown device, unavailable timestamp and pressure, and zero wheel deltas.

## Gesture registration

Command 24 registers or replaces gestures on one canvas. Set `id` to the canvas node and `index` to 1. Pack these fields into `text`.

| Field | Type | Allowed values |
|---|---|---|
| Revision | `u64` | Nonzero, strictly increasing on replacement |
| Enabled kinds | `u32` | Pan 1, pinch 2, rotation 4, long press 8 |
| Flags | `u32` | Consume wheel 1, exclusive manipulation 2 |

Reject unknown bits. Both flags default to off. Parent scrolling normally cancels the canvas's contacts and gestures. Exclusive manipulation gives the canvas ownership. Wheel events still reach the parent unless the canvas consumes them. Only gestures on the same canvas can run together. Preserve other controls' selection, scrolling, actions and accessibility behavior.

Remove the registration when its scope ends with command 25, the same node ID and an empty payload.

### Report capabilities and gestures

Send exactly 56 bytes to `eidos_ui_gesture(app, EidosBytes)`. The event kind is an ordinal. The enabled and supported kinds are bitmasks.

| Offset | Type | Field |
|---|---|---|
| 0, 4 | `u32` | Version 1, node ID |
| 8 | `u64` | Captured registration revision |
| 16 | `u32` | Capabilities 0, pan 1, pinch 2, rotation 3, long press 4 |
| 20 | `u32` | Began 0, changed 1, ended 2, cancelled 3 |
| 24 | `f64` | Nonnegative timestamp |
| 32, 36 | `f32` | x, y |
| 40, 44 | `f32` | Scale, rotation |
| 48, 52 | `u32` | Supported kinds, reserved zero |

After registration, report capabilities with phase, timestamp, coordinates, scale and rotation set to zero. Send an empty mask if no gestures are available. Only emit supported gestures. Rust checks the revision on both capabilities and events.

Use finite numbers. Pan reports cumulative translation in drawing units, applying only the scale conversion. Long press reports the drawing location including the centered Contain offset. Both use scale 1 and rotation 0. Pinch and rotation use zero coordinates. Pinch starts at scale 1, stays positive and uses rotation 0. Rotation reports cumulative radians with scale 1.

## Copy transfers

Built-in text inputs (kind 4) reject source and target registration as Unsupported to preserve editing and selection. Use a separate labeled transfer surface. Registrations on other elements are additive and must not replace arbitrary extension listeners or delegates. A source offers either text or files, never a mixture. A target declares accepted kinds before native drag negotiation. Operations are copy only. Native drag sessions retain immutable source snapshots, independent of later source updates. Inbound delivery is asynchronous, bounded, and scoped to the target registration.

### Register a source or target

Each host can have up to 256 live registrations across sources, targets and gestures. Set `id` to the node in all four commands.

| Command | Fields |
|---|---|
| 26, register or replace a source | `index = 1`, then in `text` a `u64` revision followed by the data body |
| 27, register or replace a target | `index = 1`, then in `text` a `u64` revision, `u32` accepted kinds (text 1, files 2), `u32 maxFiles` and `u64 maxBytes` |
| 28, remove a source | Empty payload |
| 29, remove a target | Empty payload |

Replacing or removing a target cancels pending loads and suppresses late callbacks. Explicit cancellation in Rust changes the revision and keeps the options so the target can accept another drop. Retained providers must release references to closed hosts and activities.

### Validate the data body

Start the body with a `u32` kind and a `u32` count.

- For text (kind 1), set the count to 1. Write a `u32` length followed by that many UTF-8 bytes. Reject NUL and text longer than 1 MiB.
- For files (kind 2), write one record per file. Each record contains a `u32` name length, a `u64` data length, the UTF-8 basename and the file data. Both lengths count bytes.

Accept up to 16 files and 16 MiB of file data in total. Each basename must contain 1 to 255 UTF-8 bytes. Reject NUL, slash, backslash, C0/C1 controls and line or paragraph separators. Outgoing file names additionally follow the existing portable export-name rules, including Windows reserved names, punctuation, and trailing dot/space restrictions. Incoming display names need not be Windows-portable. File bytes may be empty. Names `.` and `..` are invalid. Validate lengths before casting, allocation, or reading. Do not accept native filesystem paths from application payloads.

### Report a transfer

Start each `eidos_ui_transfer(app, EidosBytes)` payload with this 32-byte header.

```text
u32 version = 1
u32 node
u64 revision
u64 session
u32 state
u32 error
```

| State | Session | Body | Error |
|---|---|---|---|
| 0 loading | Nonzero | Empty | 0 |
| 1 complete | Nonzero | Data body | 0 |
| 2 failed | Nonzero | Empty | Error code |
| 3 source availability | 0 | Empty | 0 if available, otherwise error code |
| 4 target availability | 0 | Empty | 0 if available, otherwise error code |

Use code 1 for unsupported, 2 for unavailable, 3 for invalid input, 4 for too large, 5 for cancelled, 6 for failed and 7 for busy. Omit native error strings. Availability stays unknown until attachment.

Assign increasing session numbers per host without reuse. A new accepted drop cancels the target's old session. Loading is optional. Deliver at most one terminal result per session. Ignore duplicates, old sessions, stale revisions and callbacks for removed targets or closed hosts. Release registry borrows before invoking loading or terminal callbacks.

### Bound asynchronous work

Before accepting a copy, check that the target is enabled, its owner is attached and the target accepts the offered type. Verify the size while reading from the provider. Retained transfer payloads and their reserved transport metadata and scratch space share a 32 MiB budget per host. The budget covers only transfer work. Each target has at most one active incoming load, and each host has at most 16. Before incoming I/O, reserve the configured `maxBytes` plus bounded transport metadata and scratch space. Keep that reservation until both the worker and any queued completion have retired. Reject excess work with `Busy`. After removing a source or cancelling a worker, keep its buffers until the last native reader finishes.

### Manage temporary file access

Android outgoing files use a non-exported, grant-enabled content provider with authority `${applicationId}.eidos.drag`. Provider tokens are random per session and resolve only to bounded immutable bytes owned by that session. No externally supplied path is opened.

After a successful drag, keep Android provider data and Linux file URIs available for five minutes or until the host closes, whichever comes first. End unsuccessful sessions when the drag ends. Keep data for any open readers until they finish. Never evict active leases to admit another drag. Treat the URIs as temporary leases. Android hosts require the provider declaration in their manifest before advertising file drag sources as supported. Generated application manifests include this declaration.
