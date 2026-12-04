# State lab

A native app for exploring typed state and view lifetimes. The app uses ordinary Rust structs and functions with `ui!` for the outer layout.

The Left and Right cards each own a `Counter`. Their values change independently. The observer switch selects which counter the derived label reads, so the memo's dependencies follow the selected branch. The width switch changes each card's layout through `Element::style`.

`SharedState` shows a signal holding a struct. The name editor composes two string signals with a memo; loading Grace Hopper changes both inputs in one batch.

The local panel creates its counter when mounted. Closing the panel disposes its scope and runs `on_cleanup`; reopening it creates a fresh counter. Keyed rows have a different lifetime: reversing them keeps each native row and its local value, while removing a row disposes its state subscriptions.

The implementation is in [src/lib.rs](src/lib.rs). `counter_card`, `shared_model`, `conditional_panel`, and `keyed_counters` are ordinary composition functions. They receive `&mut Ui`; app state never receives node IDs or graph handles.

Generate a native host from the Cargo package:

```sh
cargo run -p eidos-cli -- build examples/rust-state-lab --target macos --out build/state-lab-macos
python3 scripts/build.py macos build/state-lab-macos
```

Choose another supported target to generate its native host. The app starts with fresh state on each launch.
