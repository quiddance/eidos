# Images

`ImageSource` owns immutable encoded PNG or JPEG data. Clones share the same source and can cross threads. `from_static` borrows a static byte slice without copying it. `from_bytes` consumes a `Vec<u8>` without copying its contents.

Place `photo.png` beside the Rust source file. The `?` operator passes source errors to the caller, so use this snippet in a function returning `Result<_, ImageError>`.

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

Eidos displays only the first frame of an animated image.

Source construction checks the encoded size and signature. Empty data, unsupported signatures and data above 16 MiB return an `ImageError` immediately. A file with a PNG or JPEG signature can still be corrupt. Native decoding reports that failure asynchronously.

## Reactive bindings

The properties closure can read ordinary signals. Changing its source rebinds the view. Changing only fit or description preserves the binding and does not repeat its terminal status. Cloning one source into several views shares one native resource within that host. Separately constructed sources remain distinct even if their bytes match.

The callback observes optional `Loading`, then at most one `Ready` or `Failed` for each binding. An already decoded shared source may report `Ready` directly. Old results are discarded after source replacement, including A to B to A changes. Disabled images still receive status observations. A callback can update signals or remove its image. It runs outside resource and node borrows.

The framework requests native resource release after the last view unbinds. Queued decoding is cancelled before it starts. An active job keeps its encoded bytes and memory reservations until its worker retires. Keeping a Rust source clone does not keep decoded native memory alive. Rebinding a failed source while another view still holds it reports the same failure. Removing all bindings and mounting again creates a new resource and may retry.

## Layout and accessibility

`Contain` preserves aspect ratio and fits the whole image inside its frame. `Cover` preserves aspect ratio and fills the frame, cropping overflow. `Stretch` fills the frame without preserving aspect ratio. Changing the fit leaves the frame size unchanged. Use ordinary `style` dimensions, clipping, border and opacity to shape the outer view.

Pending and failed images have natural size zero. JPEG decoding applies EXIF orientations 1 through 8, including mirrors. PNG uses stored pixel order and ignores orientation metadata. A ready image uses the resulting pixel dimensions as its natural size, with one logical unit per pixel. Explicit width, height, min/max constraints and flexible layout still apply. Set a size when the surrounding layout should remain stable while loading.

`description: Some(text)` exposes an image description to accessibility. Descriptions allow up to 4,096 UTF-8 bytes and no NUL. `None` marks the image as decorative and removes it from accessibility navigation.

## Limits and failures

| Resource | Limit |
| --- | --- |
| Encoded image | 16 MiB |
| Decoded image | 8,192 pixels per side and 16,777,216 pixels total |
| Encoded data per host | 64 MiB |
| Decoded pixels per host | 128 MiB |
| Decoding per host | 1 active job and 64 queued |
| Live resources per host | 256 |

 These reservations cover encoded data and decoded pixel output. Opaque codec scratch memory, GPU resources and native presentation allocations are outside these budgets. The 128 MiB budget is not a whole-process memory cap. Resource pressure reports `ImageError::ResourceLimit`. Images that are still bound stay in memory.

Other error categories are `InvalidData`, `UnsupportedFormat`, `TooLarge`, `Unavailable` and `Failed`. Match on the error category. Platform messages can vary. Decoding runs on a worker and callbacks run on the UI thread. Closing the host stops new work and discards late results.

Images do not load URLs or filesystem paths. Use [`System::open_file`](system-services.md#selected-files) to obtain user-selected bytes, or deliver worker-produced bytes through a UI channel before binding them. [Image Gallery](../examples/rust-image-gallery/README.md) demonstrates both built-in assets and file selection. For native source/rendering APIs outside this contract, use an independent custom native extension.
