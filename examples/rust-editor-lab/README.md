# Editor Lab

Edit the multiline Unicode document, select a range, and apply bold, italic, underline, strike or a foreground color. Observe UTF-16 selection and native composition ranges. Toggle read-only mode or replace the document from Rust. Native clipboard and Undo commands work in the editor.

Build with `cargo run -p eidos-cli -- build examples/rust-editor-lab/Cargo.toml --target macos --out build/editor-lab`, then `python3 scripts/build.py macos build/editor-lab`. Choose the matching target and build platform for iOS, iPadOS, Windows, Linux or Android.

See [editing, picker and split APIs](../../docs/editing.md).
