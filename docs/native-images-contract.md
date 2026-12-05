# Native image resource contract

Image sources contain immutable PNG or JPEG bytes. Decode frame zero only and display static output; animation is not part of this API. Resources belong to one host; nodes bind them through the existing native-extension transport. No network URL, filesystem path or borrowed application pointer is a source.

## Resource commands

Operation 11 registers a resource through existing typed command fields. `Command.id` is a nonzero resource ID in a separate namespace from node and service IDs; `index` is version 1; `kind` is format 1 (PNG) or 2 (JPEG). `Command.text` borrows the encoded bytes and `text.len` is their exact length. There is no additional byte header. Rust retains an immutable source reference in its owned command until the borrowed batch expires, without copying a static slice or owned vector into a second buffer.

Encoded data contains 1 through 16 MiB of bytes and the matching PNG signature or JPEG start signature. A matching signature is not proof of a valid image; decoding can fail later. Validate `text.len` before narrowing or allocating. Copy borrowed command data once before returning from the batch. Register before creating or updating a node that refers to the resource.

Operation 12 releases `Command.id`; text is empty. Release follows every binding update or node removal that drops the final reference. Resource IDs increase monotonically and are never reused within an app. Native release cancels queued work and invalidates completion of active work for that resource. Active decode ownership must survive cancellation until its completion retires safely.

The native pool reserves at most 64 MiB of encoded bytes and 128 MiB of decoded pixels. One decode runs at a time per host, with at most 64 queued decodes and 256 accepted live resources. Reject resource pressure with `ResourceLimit`; retain a lightweight failed resource record without encoded or decoded buffers until release. Failed records may scale with mounted bindings. A released active worker retains its encoded and decoded memory reservations until actual worker retirement. Do not evict live resources or silently add an LRU cache. A resource with no bindings is released, even if Rust source clones remain alive. Rebinding a failed resource that remains shared reports the same failure. Releasing all bindings and mounting again allocates a new resource ID and may retry.

Before pixel allocation, reject dimensions above 8,192 on either side or more than 16,777,216 pixels. Reserve decoded memory before allocation, including the output format's actual row stride. Start queued decoding asynchronously after the borrowed batch has ended, so a release in that batch can remove work before it starts. Decode and orientation handling run away from the UI thread. Apply JPEG EXIF orientations 1 through 8, including mirrors. PNG uses stored pixel order and ignores orientation metadata. Native pool mutations, view updates and event delivery run on the host's owning UI loop.

## Image binding

The builtin identity is `dev.eidos.image`, version 1. Properties are a complete packed snapshot:

```
u32 resource_id
u64 binding_revision
u32 fit                 // 0 contain, 1 cover, 2 stretch
u32 flags               // bit 0: decorative; other bits zero
u32 description_length
u8  description_utf8[description_length]
```

The fixed header is 24 bytes. Resource ID and revision are nonzero. Description is strict UTF-8, at most 4,096 bytes, without NUL. Decorative images require zero description length and do not become accessibility elements. A nondecorative description may be empty. Fit determines content geometry within the assigned native frame; outer clipping, border and opacity retain their shared style meanings.

Source changes increment the binding revision. Fit and description changes preserve it. An A → B → A binding has distinct revisions even when another node kept resource A alive. The native host binds its internal image factory to its own resource pool. The public extension factory ABI does not gain a resource accessor; an application override cannot assume access to opaque registered image bytes. Use an independent custom extension when an application needs its own native image source contract.

## Status events

The existing extension event entry point carries exactly 28 bytes:

```
u32 resource_id
u64 binding_revision
u32 state               // 0 loading, 1 ready, 2 failed
u32 width
u32 height
u32 error
```

Loading has zero dimensions and error. Ready has orientation-correct dimensions within the limits above and error zero. Failed has zero dimensions and one error: 1 `InvalidData`, 2 `UnsupportedFormat`, 3 `TooLarge`, 4 `ResourceLimit`, 5 `Unavailable`, 6 `Failed`. There are no arbitrary native error strings.

Capture resource ID and binding revision when work or binding notification is scheduled. Never retag old work with the current binding. Copy events and deliver them beyond borrowed update batches. Late events after removal or close are discarded. Rust also compares the current source before accepting an event, including when its reactive effect has not run yet.

Loading is optional and observed at most once; an already decoded shared resource may report Ready directly. A binding accepts at most one terminal state. Disabled images still receive loading/status observations; these are not user input. Fit or description updates must not repeat Ready. Invoke application callbacks outside node/pool borrows so callbacks can replace sources or unmount their image.

Pending and failed images have natural size zero. Ready images measure their orientation-correct pixel dimensions as logical dimensions, one pixel per logical unit. Explicit style constraints still apply. Completion invalidates measurement for the current bindings without invoking Rust during a native measurement callback.
