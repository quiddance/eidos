# Image Gallery

Image Gallery binds one immutable source to two native views. Switch between the included PNG and JPEG, change contain/cover/stretch, toggle decorative descriptions, unmount both views, and observe loading or failure. The corrupt-PNG action has a valid signature and invalid contents, so it exercises asynchronous decoding failure.

The included 96 by 64 color study is original generated artwork. The JPEG was converted from the PNG with the platform image tool. Neither asset contains network content or application data.

The [describe function](src/lib.rs) turns each `ImageStatus` into a label. Try the corrupt image to see how a decode failure reaches the UI.

The file action uses `System::open_file`. Its macOS package includes the sandbox and user-selected-file read entitlement described in [System services](../../docs/system-services.md).

See [Images](../../docs/images.md) for source ownership, status ordering, limits and natural sizing.

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-image-gallery --target macos --out build/image-gallery
python3 scripts/build.py macos build/image-gallery
open build/image-gallery/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
