# Native interactions contract

The bridge uses existing `EidosCommand` fields and little-endian payloads. Native hosts copy borrowed command data before returning the batch. All callbacks enter on the owning UI thread after borrowed batches end. Identifiers and revisions remain private to the bridge.

## Canvas pointer events

`eidos_ui_pointer` is the legacy pointer export. `eidos_ui_pointer_v2(app, EidosBytes)` accepts the following 72-byte payload:

| Offset | Type | Meaning |
|---|---|---|
| 0 | u32 | Version 1 |
| 4 | u32 | Canvas node |
| 8 | u32 | Phase: down 0, move 1, up 2, cancel 3, hover 4, leave 5, wheel 6 |
| 12 | u32 | Device: unknown 0, mouse 1, touch 2, pen 3 |
| 16 | u64 | Contact identifier, stable until up or cancellation |
| 24 | f64 | Monotonic timestamp in seconds; zero means unavailable |
| 32, 36 | f32 | View-local logical x, y |
| 40, 44 | u32 | Buttons and modifiers, using existing pointer bits |
| 48 | u32 | Pressure present: 0 or 1 |
| 52 | f32 | Normalized pressure in 0..1; zero when absent |
| 56, 60 | f32 | Wheel delta x, y in logical pixels; positive right/down |
| 64, 68 | u32 | Reserved, zero |

All numeric values must be finite; timestamps must be nonnegative. Wheel deltas are zero outside wheel events. Pointer positions retain the existing centered Contain conversion into canvas coordinates; wheel deltas use the same scale. A contact must start inside the canvas drawing and remains captured until up/cancel, even outside its bounds. No synthetic pointer is created from trackpad pinch. Maximum 32 active contacts per canvas; excess contacts are ignored until their end. Cancellation occurs on native capture loss, removal, disablement, detachment, or backgrounding. The legacy pointer export supplies an unknown device, unavailable timestamp and pressure, and zero wheel deltas.

## Gesture registration

Command 24 registers/replaces canvas gestures: `id=node`, `index=1`, `text=u64 revision; u32 enabledKinds; u32 flags`. Kind bits: pan 1, pinch 2, rotation 4, long press 8. Flags: consume wheel 1, exclusive manipulation 2; both default off. Unknown bits are invalid. Native parent scrolling wins by default and cancels owned contacts/gestures; exclusive mode deliberately gives the canvas ownership. Simultaneous recognition is limited to gestures on the same canvas. Wheel observation does not consume parent scrolling unless consume wheel is enabled. Command 25 removes registration (`id=node`, empty payload). Revisions are nonzero and strictly increase for replacements. Gesture registration is scoped and valid only on a canvas. Gesture recognition must not change adjacent native controls, selection, scrolling, or accessibility actions.

`eidos_ui_gesture(app, EidosBytes)` has exactly 56 bytes: `u32 version=1; u32 node; u64 revision; u32 kind; u32 phase; f64 timestamp; f32 x; f32 y; f32 scale; f32 rotation; u32 supportedKinds; u32 reserved=0`. Kind 0 is a capability snapshot, with phase and numeric fields zero. Gesture kinds are pan 1, pinch 2, rotation 3, long press 4. Phases are began 0, changed 1, ended 2, cancelled 3. Pan x/y is cumulative translation in canvas drawing units (scale conversion only). Long press x/y is the press location in drawing units, including the centered Contain offset. Pinch and rotation x/y are zero. Scale starts at 1 and stays positive; rotation is cumulative radians. Long press has scale 1 and rotation 0. Values must be finite. Native hosts report supportedKinds after registration, including an empty mask when unavailable. Unsupported requested gestures produce no synthetic events. Capability reports and gesture events are revision checked.

## Copy transfers

Built-in text inputs (kind 4) reject source and target registration as Unsupported to preserve editing and selection. Use a separate labeled transfer surface. Registrations on other elements are additive and must not replace arbitrary extension listeners or delegates. A source offers either text or files, never a mixture. A target declares accepted kinds before native drag negotiation. Operations are copy only. Native drag sessions retain immutable source snapshots, independent of later source updates. Inbound delivery is asynchronous, bounded, and scoped to the target registration.

At most 256 source, target, and gesture registrations may be live per host. Command 26 registers/replaces a source: `id=node`, `index=1`, text contains `u64 revision` followed by a data body. Command 27 registers/replaces a target: `id=node`, `index=1`, `text=u64 revision; u32 acceptedKinds; u32 maxFiles; u64 maxBytes`. Accepted bits: text 1, files 2. Command 28 removes a source; command 29 removes a target; both use `id=node`, empty payload. Target replacement/removal cancels pending loads and suppresses their late callbacks. An explicit Rust cancellation replaces the target revision with the same options, allowing subsequent drops. Native retained providers must not retain a dead host or activity.

A data body starts `u32 kind; u32 count`. Kind 1 text requires count 1 and `u32 byteLength; UTF-8 bytes`. Kind 2 files has count records of `u32 nameLength; u64 byteLength; UTF-8 basename; bytes`. Text is at most 1 MiB and must not contain NUL. Files are at most 16, aggregate bytes at most 16 MiB, with each basename 1..255 UTF-8 bytes and no NUL, slash, backslash, C0/C1 controls, or line/paragraph separator. Outgoing file names additionally follow the existing portable export-name rules, including Windows reserved names, punctuation, and trailing dot/space restrictions; incoming display names need not be Windows-portable. File bytes may be empty. Names `.` and `..` are invalid. Validate lengths before casting, allocation, or reading. Do not accept native filesystem paths from application payloads.

`eidos_ui_transfer(app, EidosBytes)` begins with 32 bytes: `u32 version=1; u32 node; u64 revision; u64 session; u32 state; u32 error`. Sessions are nonzero, monotonically increasing per host, and never reused. State 0 is loading (no body, error 0), state 1 is complete (data body, error 0), state 2 is failed (no body). Error kinds: unsupported 1, unavailable 2, invalid input 3, too large 4, cancelled 5, failed 6, busy 7. States 3 and 4 report source and target availability respectively: session 0, no body, error 0 for available or a typed error. Availability starts unknown before attachment. No native error string crosses this boundary. A target has at most one active load; a new accepted drop cancels the old session. Completion may arrive without loading. Each session has at most one terminal result; duplicates, old sessions, old revisions, removed targets and closed hosts are ignored. Loading and terminal callbacks run outside registry borrows.

Native acceptance checks the current enabled target, offered type, copy operation, and owner attachment. Provider content is still validated during asynchronous loading; advertised size is not trusted. Retained transfer payloads and their reserved transport metadata and scratch space share a 32 MiB budget per host. This is not a whole-process memory limit. Each target has at most one active incoming load, and each host has at most 16. Before incoming I/O, reserve the configured `maxBytes` plus bounded transport metadata and scratch space. Keep that reservation until both the worker and any queued completion have retired. Reject excess work as Busy rather than allocate an unbounded queue. Source data retirement and worker cancellation retain in-flight buffers until their native users actually retire.

Android outgoing files use a non-exported, grant-enabled content provider with authority `${applicationId}.eidos.drag`. Provider tokens are random per session and resolve only to bounded immutable bytes owned by that session. No externally supplied path is opened. Android provider and Linux file-URI successful sessions retain data for up to five minutes after native drag end, or until host close, whichever comes first. Unsuccessful sessions retire at native end. Open readers retain data until actual retirement; never evict active leases to admit another drag. These URIs are temporary transfer leases, not persistent references. Android hosts require the provider declaration in their manifest before advertising file drag sources as supported. Generated application manifests include this declaration.
