# Build your first Eidos app

This guide builds a counter in a Rust library next to your Eidos checkout. You can test the view with Cargo before installing a native SDK. If you want to try a ready-made app first, use [Tasks](../examples/rust-task-manager/README.md).

## 1. Create the package

Install Rust with Cargo and Python 3.10 or later. Start in the directory that contains your `eidos` checkout. The commands below assume the directories `counter` and `eidos` sit side by side.

```sh
cargo new --lib --edition 2021 counter
cd counter
```

Replace `counter/Cargo.toml` with this manifest. The native host links the static library. The Rust library target also lets you import the app in tests.

```toml
[package]
name = "counter"
version = "0.1.0"
edition = "2021"

[lib]
crate-type = ["staticlib", "rlib"]

[dependencies]
eidos = { path = "../eidos/crates/eidos" }

[package.metadata.eidos]
title = "Counter"
identifier = "com.example.counter"
width = 360
height = 180
```

For an existing library, keep your package settings and adjust the dependency path. The [manifest reference](../crates/eidos-compiler/README.md#manifest-reference) covers defaults and identifier rules.

## 2. Build the view

Replace `counter/src/lib.rs` with the following code.

```rust
use eidos::{signal, ui, Ui};

fn app() -> Ui {
    let mut ui = Ui::new("Counter", "com.example.counter", 360., 180.);
    let count = signal(0_u64);
    let label = count.clone();

    ui! { ui,
        column(padding: 24, gap: 12) {
            text(move || format!("Count: {}", label.get()));
            button("Add one", move || count.update(|n| *n += 1));
        }
    }
    ui
}

eidos::app!(app);
```

`Ui::new` sets the running window's title, identifier and initial size. Keep these in sync with the package settings. The native host calls the factory exported by `eidos::app!` whenever it needs a new instance.

The label and the button each take ownership of a handle to the same count. Reading `label.get()` subscribes the text closure to that signal. Pressing **Add one** changes the value, which runs the text closure again. The app factory runs once per instance.

## 3. Test without opening a window

Append this test to `src/lib.rs`. It checks the initial Rust view tree. Native focus, appearance and input still need testing on the target platform.

```rust
#[test]
fn counter_starts_at_zero() {
    let ui = app();
    assert!(ui.inspect().iter().any(|node| node.text == "Count: 0"));
}
```

Run the test from `counter`, then switch to the Eidos checkout for the remaining commands.

```sh
cargo test --lib
cd ../eidos
cargo run -p eidos-cli -- check ../counter
```

## 4. Run the native app

Use the [platform setup guide](platforms.md) to install your target's development tools. On macOS with Xcode selected, run the following commands.

```sh
cargo run -p eidos-cli -- build ../counter --target macos --out build/counter
python3 scripts/build.py macos build/counter
open build/counter/build/Eidos.app
```

For [Linux](platforms.md#linux), [Windows](platforms.md#windows), [iPhone or iPad](platforms.md#iphone-and-ipad) or [Android](platforms.md#android), substitute `../counter` for `examples/rust-task-manager` in the platform commands. Use `com.example.counter` wherever the install or launch command uses the Tasks identifier.

You should see **Count: 0** above a button. Click it twice. The label should now read **Count: 2**.

## 5. Make a change

Change `*n += 1` to `*n += 5` and rename the button **Add five**. Close the app, repeat the Python build command and launch the result again. A click now adds five.

The generated project refers back to the original Rust package, but it contains copies of the native host and its configuration. If you edit the manifest settings, native source or ABI header, generate again with a fresh `--out` directory. Reusing a populated one reports `output directory is not empty`.

## Where to go next

- [Compose a form](../crates/eidos/README.md#native-primitives) with editable fields and conditional sections.
- [Keep a row alive when it moves](../crates/eidos/README.md#conditional-sections-and-keyed-collections) with a stable key.
- [Mount the view in another app](native-integration.md) when the parent already owns the window and event loop.
- [Browse the developer guides](README.md) or generate a [local API reference](README.md#rust-api-reference).
