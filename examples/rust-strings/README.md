# Eidos Strings

Edit the Georgian, Japanese and emoji text in the input. The label below it echoes your changes. In [src/lib.rs](src/lib.rs), the input receives a clone of the signal and the label reads that same signal with `value.get()`. The first label uses Rust escapes for literal quotes and a backslash.

For multiline text and selection ranges, try [Editor Lab](../rust-editor-lab/README.md).

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-strings --target macos --out build/strings
python3 scripts/build.py macos build/strings
open build/strings/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
