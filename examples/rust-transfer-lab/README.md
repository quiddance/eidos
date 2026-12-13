# Transfer Lab

Drag the labeled source to the target or to another native application. The source offers editable text, a generated `eidos-note.txt` file, or a file selected with Choose file to share. Dropping text updates the shared text signal. File drops report names, byte counts, and a bounded text preview. Share received file makes the first received file available for another copy.

The [content function](src/lib.rs) takes a shared text signal, so a second window can read and edit the same text.

The small byte limit applies after remounting the target. Cancel pending drop retires an asynchronous load without disabling later drops. Open transfer window creates another native host where supported. Both windows share text. Source and target availability remain unknown until native attachment.

All transfers copy data. Each file is a bounded snapshot in memory. The recipient gets no lasting access to the original. See [limits and native provider lifetimes](../../docs/interactions.md).

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-transfer-lab --target macos --out build/transfer-lab
python3 scripts/build.py macos build/transfer-lab
open build/transfer-lab/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
