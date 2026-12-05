# Images

`ImageSource` owns immutable encoded PNG or JPEG data. Clones share the same source and can cross threads. `from_static` borrows a static byte slice without copying it; `from_bytes` consumes a `Vec<u8>` without copying its contents.

```rust
use eidos::{Image, ImageFit, ImageSource, ImageStatus};
let source = ImageSource::from_static(include_bytes!("photo.png"))?;
ui.image(
    move || Image {
        source: source.clone(),
        fit: ImageFit::Contain,
        description: Some("A tree beside a lake".into()),
    },
    |status| match status {
        ImageStatus::Loading => {},
        ImageStatus::Ready { width, height } => println!("{width} by {height}"),
        ImageStatus::Failed(error) => eprintln!("{error}"),
    },
);
```

Images display the first frame as a static image. This PNG/JPEG API does not provide animation.

Source construction checks the encoded size and signature. Empty data, unsupported signatures and data above 16 MiB return an `ImageError` immediately. A file with a PNG or JPEG signature can still be corrupt; native decoding reports that failure asynchronously.

## Reactive bindings

The properties closure can read ordinary signals. Changing its source rebinds the view. Changing only fit or description preserves the binding and does not repeat its terminal status. Cloning one source into several views shares one native resource within that host; separately constructed sources remain distinct even if their bytes match.

The callback observes optional `Loading`, then at most one `Ready` or `Failed` for each binding. An already decoded shared source may report Ready directly. Old results are discarded after source replacement, including A to B to A changes. Disabled images still receive status observations. A callback can update signals or remove its image; it runs outside resource and node borrows.

The framework requests native resource release after the last view unbinds. Queued decoding is cancelled before it starts; an active job keeps its encoded bytes and memory reservations until its worker retires. Keeping a Rust source clone does not keep decoded native memory alive. Rebinding a failed source while another view still holds it reports the same failure. Removing all bindings and mounting again creates a new resource and may retry.

## Layout and accessibility

`Contain` preserves aspect ratio and fits the whole image inside its frame. `Cover` preserves aspect ratio and fills the frame, cropping overflow. `Stretch` fills the frame without preserving aspect ratio. Fit controls drawing inside the assigned frame, not the layout dimensions. Use ordinary `style` dimensions, clipping, border and opacity to shape the outer view.

Pending and failed images have natural size zero. JPEG decoding applies EXIF orientations 1 through 8, including mirrors; PNG uses stored pixel order and ignores orientation metadata. A ready image uses the resulting pixel dimensions as its natural logical size: one pixel is one logical unit. Explicit width, height, min/max constraints and flexible layout still apply. Set a size when the surrounding layout should remain stable while loading.

`description: Some(text)` exposes an image description to accessibility. Descriptions allow up to 4,096 UTF-8 bytes and no NUL. `None` marks the image as decorative and removes it from accessibility navigation.

## Limits and failures

Native decoders reject images larger than 8,192 pixels on either side or 16,777,216 pixels in total. Each host reserves at most 64 MiB for encoded resources and 128 MiB for decoded pixels, with one active decode, at most 64 queued decodes and 256 accepted live resources. These reservations cover encoded data and decoded pixel output; opaque codec scratch memory, GPU resources and native presentation allocations are outside these budgets. The 128 MiB budget is not a whole-process memory cap. Resource pressure reports `ImageError::ResourceLimit`; it does not evict images that are still bound.

Other error categories are `InvalidData`, `UnsupportedFormat`, `TooLarge`, `Unavailable` and `Failed`. Match categories rather than platform error messages. Decode work runs away from the UI thread; completion and callbacks return to the UI thread. Closing the host stops new work and discards late results.

Images do not load URLs or filesystem paths. Use `System::open_file` to obtain user-selected bytes, or deliver worker-produced bytes through a UI channel before binding them. [Image Gallery](../examples/rust-image-gallery/README.md) demonstrates both built-in assets and file selection. For native source/rendering APIs outside this contract, use an independent custom native extension.
