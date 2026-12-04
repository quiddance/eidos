# Tasks

A Rust task manager with editable titles, completion toggles, filtering, deletion, and a scrollable list. Reverse order moves the existing native rows, preserving their controls and state. Clear completed removes matching rows and disposes their subscriptions.

```sh
cargo run -p eidos-cli -- build examples/rust-task-manager/Cargo.toml --target macos --out /tmp/eidos-tasks
python3 scripts/build.py macos /tmp/eidos-tasks
```

The model uses typed signals and a memo for the visible list. The keyed renderer receives a signal for each row's value. Task data lives for the current app session.
