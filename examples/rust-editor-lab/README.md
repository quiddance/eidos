# Editor Lab

Edit the multiline Unicode document, select a range, and apply bold, italic, underline, strike or a foreground color. Observe UTF-16 selection and native composition ranges. Toggle read-only mode or replace the document from Rust. Native clipboard and Undo commands work in the editor.

Choose Replace document and select the crab emoji. Its selection spans two UTF-16 code units. See [format_selection](src/lib.rs) for how the formatting buttons use the selected range.

See [Rich text](../../docs/editing.md#rich-text).

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-editor-lab --target macos --out build/editor-lab
python3 scripts/build.py macos build/editor-lab
open build/editor-lab/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
