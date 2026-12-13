# Tasks

Add two tasks, edit their titles and mark one complete. Switch filters to see which rows remain visible. Reverse order moves the existing native rows, preserving their controls and state. Clear completed removes matching rows and disposes their subscriptions.

Follow the [visible list](src/lib.rs) while filtering and reversing tasks. For another keyed list with derived totals, see the [Accounts dashboard](../rust-dashboard/README.md).

The model uses typed signals and a memo for the visible list. The keyed renderer receives a signal for each row's value. Task data lives for the current app session.

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-task-manager --target macos --out build/task-manager
python3 scripts/build.py macos build/task-manager
open build/task-manager/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
