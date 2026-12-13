# Native image resource contract

For the application API, see [images](images.md). Host implementations use [update batches](bridge.md#update-batches) for resource registration and binding.

Each host owns its image resources. Bind nodes to them through native extensions. Accept only immutable PNG or JPEG bytes and display the first frame. Reject URLs, file paths and application pointers.

## Resource commands

Process `EIDOS_IMAGE_REGISTER` (11) before creating or updating any node that references the resource.

| Command field | Value |
|---|---|
| `id` | Nonzero resource ID, separate from node and service IDs |
| `index` | Version 1 |
| `kind` | PNG 1 or JPEG 2 |
| `text` | Exactly `text.len` encoded bytes without an extra header |

Rust holds the original immutable slice or vector until the batch expires. Encoded data must be between 1 byte and 16 MiB inclusive and start with the matching PNG or JPEG signature. Decoding can still fail after the signature check. Validate `text.len` before narrowing or allocating. Copy borrowed command data once before returning from the batch.

`EIDOS_IMAGE_RELEASE` (12) carries the resource ID in `id` and empty `text`. Release follows every binding update or node removal that drops the final reference. Resource IDs increase monotonically and are never reused within an app. Native release cancels queued work and invalidates completion of active work for that resource. Keep active decode buffers alive until the worker finishes.

### Limit the decode queue

The native pool reserves at most 64 MiB of encoded bytes and 128 MiB of decoded pixels. One decode runs at a time per host, with at most 64 queued decodes and 256 accepted live resources. Reject work that exceeds a limit with `ResourceLimit`. Retain a lightweight failed resource record without encoded or decoded buffers until release. Failed records may scale with mounted bindings. Keep both memory reservations until the worker finishes, even after release. Do not evict live resources or silently add an LRU cache.

A resource with no bindings is released, even if Rust source clones remain alive. Rebinding a failed resource that remains shared reports the same failure. Releasing all bindings and mounting again allocates a new resource ID and may retry.

### Decode off the UI thread

Before pixel allocation, reject dimensions above 8,192 on either side or more than 16,777,216 pixels. Reserve decoded memory before allocation, including the output format's actual row stride. Start queued decoding asynchronously after the borrowed batch has ended, so a release in that batch can remove work before it starts. Decode and orientation handling run away from the UI thread. Apply JPEG EXIF orientations 1 through 8, including mirrors. PNG uses stored pixel order and ignores orientation metadata. Native pool mutations, view updates and event delivery run on the host's owning UI loop.

## Image binding

Each update to `dev.eidos.image` version 1 contains a complete packed snapshot.

```
u32 resource_id
u64 binding_revision
u32 fit                 // 0 contain, 1 cover, 2 stretch
u32 flags               // bit 0: decorative; other bits zero
u32 description_length
u8  description_utf8[description_length]
```

The fixed header is 24 bytes. Resource ID and revision are nonzero. Description is strict UTF-8, at most 4,096 bytes, without NUL. Decorative images require zero description length and do not become accessibility elements. A nondecorative description may be empty. Fit determines content geometry within the assigned native frame. Outer clipping, border and opacity retain their shared style meanings.

Source changes increment the binding revision. Fit and description changes preserve it. An A → B → A binding has distinct revisions even when another node kept resource A alive. The native host binds its internal image factory to its own resource pool. The public extension factory ABI gives overrides no access to the registered bytes. Use an independent custom extension when an application needs its own native image source contract.

## Status events

Send exactly 28 bytes to `eidos_ui_extension_event`.

```
u32 resource_id
u64 binding_revision
u32 state               // 0 loading, 1 ready, 2 failed
u32 width
u32 height
u32 error
```

Loading has zero dimensions and error. Ready has orientation-correct dimensions within the limits above and error zero. Failed has zero dimensions and one numeric error code. Use 1 for `InvalidData`, 2 `UnsupportedFormat`, 3 `TooLarge`, 4 `ResourceLimit`, 5 `Unavailable`, 6 `Failed`. Omit native error strings.

Capture resource ID and binding revision when work or binding notification is scheduled. Never retag old work with the current binding. Copy events and deliver them beyond borrowed update batches. Late events after removal or close are discarded. Rust also compares the current source before accepting an event, including when its reactive effect has not run yet.

Loading is optional and observed at most once. An already decoded shared resource may report Ready directly. A binding accepts at most one terminal state. Continue reporting status for disabled images. Fit or description updates must not repeat Ready. Invoke application callbacks outside node/pool borrows so callbacks can replace sources or unmount their image.

Pending and failed images have natural size zero. Ready images measure their orientation-correct pixel dimensions as logical dimensions, one pixel per logical unit. Explicit style constraints still apply. Completion invalidates measurement for the current bindings without invoking Rust during a native measurement callback.
