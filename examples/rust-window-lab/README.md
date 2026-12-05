# Window Lab

Open an independent child and edit the shared text or counter from either window. “Open child and close this window” queues creation and closes the opener in the same action, exercising independent ownership before the child attaches. Closed and failed handles are pruned on the next ordinary open. Unsupported managed-window capability is shown as an error.

Generate it with `cargo run -p eidos-cli -- build examples/rust-window-lab/Cargo.toml --target macos --out build/window-lab/macos`, then run `python3 scripts/build.py macos build/window-lab/macos`. See [platform setup](../../docs/platforms.md) for other target routes.

Read [windows](../../docs/windows.md) for ownership, callbacks, and platform availability.
