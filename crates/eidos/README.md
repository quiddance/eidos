# Building an Eidos app

Eidos apps are ordinary Rust crates. Typed signals hold application state, `ui!` expands into Rust builder calls, and native hosts create the controls. There is no runtime declaration file.

```rust
use eidos::{signal, style, ui, Ui};

fn app() -> Ui {
    let mut ui = Ui::new("Counter", "dev.example.counter", 640., 480.);
    let count = signal(0);
    ui! { ui,
        column(padding: 24, gap: 12) {
            text({
                let count = count.clone();
                move || format!("Count: {}", count.get())
            }).style(|| style! { font_size: 24, foreground: 0x174d75ffu32 });
            button("Add one", move || count.update(|value| *value += 1));
        }
    }
    ui
}

eidos::app!(app);
```

Configure the library and packaging metadata:

```toml
[lib]
crate-type = ["staticlib", "rlib"]

[package.metadata.eidos]
title = "Counter"
identifier = "dev.example.counter"
width = 640
height = 480
```

Keep this metadata consistent with `Ui::new`. Metadata supplies the package identity; the Rust constructor supplies the native window configuration. Identifiers use letter-led ASCII alphanumeric segments separated by dots, with at most 128 characters overall. Titles and control strings cannot contain NUL.

## Start a separate project

From the Eidos checkout, create a sibling crate:

```sh
cargo new --lib --edition 2021 ../my-app
cd ../my-app
cargo add eidos --path ../eidos/crates/eidos
```

Add `[lib]` with `crate-type = ["staticlib", "rlib"]` and the packaging metadata shown above to the new `Cargo.toml`. Replace `src/lib.rs` with the counter example. `staticlib` is the library linked into native hosts; `rlib` allows normal Rust tests.

Return to the Eidos checkout to prepare and build it:

```sh
cd ../eidos
cargo run -p eidos-cli -- check ../my-app/Cargo.toml
cargo run -p eidos-cli -- build ../my-app/Cargo.toml --target macos --out /tmp/my-app-native
python3 scripts/build.py macos /tmp/my-app-native
```

For an existing crate, add the same path dependency instead of running `cargo new`. Adjust the path when the framework checkout is elsewhere.

## State and ownership

Use `signal(value)` for writable state, `memo(move || value)` for derived state, and `effect(move || { ... })` for side effects. Values are typed Rust data: numbers, strings, structs, enums, or collections. Clone a handle to share the same state with another closure.

`get()` returns a cloned value. `with()` borrows a value for a closure. `set()` replaces it; `update()` edits it. `batch()` groups writes so observers see the completed update. Use `untrack()` when a read should not subscribe the current observer.

The app factory owns a reactive scope. Conditional sections and keyed rows own child scopes. Removing a section disposes its observers, event callbacks, and registered `on_cleanup` callbacks. A signal can outlive a section when another part of the app retains its handle.

## Native primitives

`column`, `row`, and `scroll` accept nested content. `scroll` supplies one content column internally, so its body can contain several elements. Give it a height or a flex allocation to create a bounded viewport.

`text` accepts a static literal in `ui!`, or a closure returning `String`. `button` accepts a label and click closure. `input` binds a `Signal<String>` and requires an accessible label. `toggle` binds a `Signal<bool>` and accepts its visible label. Native editing, selection, focus, and control accessibility remain with the platform.

```rust
use eidos::{signal, ui, Ui};
let mut ui = Ui::new("Form", "dev.example.form", 640., 480.);
let name = signal(String::new());
let subscribed = signal(false);
ui! { ui,
    column(gap: 12) {
        input("Name", name.clone());
        toggle("Subscribe", subscribed.clone());
        text(move || format!("Hello, {}", name.get()));
    }
}
```

Builder methods work alongside the macro. They return an `Element` for reactive text or style updates. The `rust { ... }` macro block accepts ordinary Rust when construction needs a loop or a local binding.

## Conditional sections and keyed collections

`show_when(condition, build)` mounts content while its condition is true. Closing the section disposes its local state; opening it runs the builder again.

`for_each_keyed(items, key, render)` retains native rows by key. The renderer receives a `Signal<T>` containing the current item. Replacing an item with the same key updates that signal without rebuilding the row. Reordering moves existing controls and preserves row-local state. Duplicate keys are rejected before changing the tree.

```rust
use eidos::{signal, Ui};
let mut ui = Ui::new("List", "dev.example.list", 640., 480.);
let tasks = signal(vec![(1, "First task".to_string())]);
ui.for_each_keyed(
    move || tasks.get(),
    |task| task.0,
    |ui, task| { ui.text(move || task.get().1); },
);
```

## Shared styles

Use `style!` for layout and appearance. Shared properties have the same name on every platform. A style closure returns a complete snapshot: omitted appearance properties restore native defaults, and omitted layout properties return to their defaults. Include any layout values that should remain in a reactive style.

| Property | Value |
| --- | --- |
| `gap`, `padding`, `grow`, `shrink` | Nonnegative number |
| `width`, `height` | Nonnegative logical size; omit for intrinsic sizing |
| `background`, `foreground`, `border_color` | Packed `0xRRGGBBAA` color or `Color` |
| `font_size` | Positive logical size, adjusted for mobile accessibility text scaling |
| `border_width`, `radius` | Nonnegative logical size |
| `opacity` | Number from 0 to 1 |
| `enabled` | Boolean; disabled ancestors also block child events |

`Color::rgb(0x173247)` supplies opaque RGB. Styles apply to the selected element; colors and fonts do not implicitly cascade through containers. Native controls keep their behavior and accessibility when decorated. These properties do not replace a control with an arbitrary custom renderer.

Prefixes name capabilities that only exist on a specific platform:

```rust
use eidos::{style, MacosBezelStyle};
let button_style = style! {
    font_size: 18,
    background: 0x28628affu32,
    android::elevation: 4,
    macos::bezel_style: MacosBezelStyle::Rounded,
};
```

Other platforms ignore those native-only capabilities. Shared properties never take prefixes: `macos::background` is a compile error. macOS bezel choices are `Rounded`, `Square`, `Circular`, and `Inline`.

## Layout, updates, and inspection

Taffy calculates layout from native intrinsic measurements. Layout and appearance updates share the same style closure, but a color or opacity change does not invalidate text measurement. The native bridge receives borrowed command batches and only changed frame rectangles. It sends typed input events back by stable internal control IDs.

`Ui::inspect()` returns an explicit snapshot with control IDs, parent IDs, text, and Rust source locations. It is separate from the update path and does not expose a reactive graph to application code.

The [task manager](../../examples/rust-task-manager), [profile form](../../examples/rust-form), and [appearance app](../../examples/rust-appearance) show these APIs together.
