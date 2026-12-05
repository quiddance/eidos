# File workbench

Open a file through the system picker, inspect its name and first 32 bytes, and export a copy. The initial sample includes non-text bytes. The app uses Rust signals, native controls and `Ui::system()`; the picker and file I/O belong to the native host.

The example accepts files up to 1 MiB. `System::open_file` supports limits up to 16 MiB and returns `SelectedFile { name, bytes }`. A file larger than the requested limit produces an error. Export takes an owned byte vector and a suggested filename; the user chooses its destination.

Build on macOS:

```sh
cargo run -p eidos-cli -- build examples/rust-file-workbench --target macos --out build/file-workbench
python3 scripts/build.py macos build/file-workbench
open build/file-workbench/build/Eidos.app
```

For Windows, Linux, Android, iPhone or iPad, use the corresponding target and build command in [Platform setup](../../docs/platforms.md). [System services](../../docs/system-services.md) describes result handling and cancellation.

Click Open file and select a small file. Its filename, byte count and hexadecimal preview appear in the window. Enter a portable filename such as `copy.bin`, then choose Export file. Cancelling a native picker reports `Cancelled`. An invalid export name reports `InvalidInput` without opening a picker.

The app receives a snapshot rather than a path or persistent permission. The host releases the selected resource after reading. Opening a provider-backed document may require network access managed by that provider. Export success follows the platform provider's completion rules; it does not promise cloud synchronization or crash durability.

On macOS, the package uses `apple.macos_entitlements` to enable sandboxed user-selected file access. That entitlement file is excluded from iPhone and iPad packages. Embedded hosts need an attached native window or activity before requesting a picker. A second file request while one is active returns `Busy`.

The source is [src/lib.rs](src/lib.rs). The app does not retain access to the original file, browse directories or edit a document in place.
