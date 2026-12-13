# Eidos Hello

The [entire app](src/lib.rs) fits in one function and an `eidos::app!(app)` declaration. `Ui::new` sets the window title, app identifier and initial size. The `ui!` block puts one label in a column with 24 points of padding. Change "Hello, native world!" and rebuild to see your edit.

See [Getting started](../../docs/getting-started.md) for a walkthrough.

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-hello --target macos --out build/hello
python3 scripts/build.py macos build/hello
open build/hello/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
