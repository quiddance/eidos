# State lab

Switch the observer to Right and increment the Left counter. Switch the observer to Left and watch the label pick up the current value.

The Left and Right cards each own a `Counter`. Their values change independently. The observer switch selects which counter the derived label reads, so the memo's dependencies follow the selected branch. The width switch changes each card's layout through `Element::style`.

`SharedState` shows a signal holding a struct. The name editor composes two string signals with a memo. Loading Grace Hopper changes both inputs in one batch.

The local panel creates its counter when mounted. Closing the panel disposes its scope and runs `on_cleanup`. Reopening it creates a fresh counter. Keyed rows have a different lifetime. Reversing them keeps each native row and its local value, while removing a row disposes its state subscriptions.

The implementation is in [src/lib.rs](src/lib.rs). `counter_card`, `shared_model`, `conditional_panel`, and `keyed_counters` are ordinary composition functions. They receive `&mut Ui`. App state never receives node IDs or graph handles.

The app starts with fresh state on each launch.

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-state-lab --target macos --out build/state-lab
python3 scripts/build.py macos build/state-lab
open build/state-lab/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
