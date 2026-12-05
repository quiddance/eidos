# Dialog Lab

Edit the title and message, then show a native alert or confirmation. “Cancel queued dialog” cancels before presentation and leaves its completion callback suppressed. “Chain dialogs” opens a confirmation from the alert completion, after the first presentation has finished.

Generate it with `cargo run -p eidos-cli -- build examples/rust-dialog-lab/Cargo.toml --target macos --out build/dialog-lab/macos`, then run `python3 scripts/build.py macos build/dialog-lab/macos`. See [platform setup](../../docs/platforms.md) for other target routes.

Read [dialogs](../../docs/dialogs.md) for ownership, callbacks, and platform availability.
