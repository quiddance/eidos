# Transfer Lab

Drag the labeled source to the target or to another native application. The source offers editable text, a generated `eidos-note.txt` file, or a file selected with Choose file to share. Dropping text updates the shared text signal; file drops report names, byte counts, and a bounded text preview. Share received file makes the first received file available for another copy.

Build with `cargo run -p eidos-cli -- build examples/rust-transfer-lab/Cargo.toml --target macos --out build/transfer-lab`, then `python3 scripts/build.py macos build/transfer-lab`. Choose the matching target and build platform for iOS, iPadOS, Windows, Linux, or Android.

The small byte limit applies after remounting the target. Cancel pending drop retires an asynchronous load without disabling later drops. Open transfer window creates another native host where supported; both windows share text. Source and target availability remain unknown until native attachment.

All transfers copy data. Files are bounded in-memory snapshots, not persistent filesystem permissions. See [limits and native provider lifetimes](../../docs/interactions.md).
