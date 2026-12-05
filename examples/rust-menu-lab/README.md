# Menu Lab

Enable or disable actions, change a checked option, and toggle an extra submenu. Open the anchored native menu to exercise the current model. Supported hosts also install the same actions in a native menu bar; unsupported availability is shown in the app.

Generate it with `cargo run -p eidos-cli -- build examples/rust-menu-lab/Cargo.toml --target macos --out build/menu-lab/macos`, then run `python3 scripts/build.py macos build/menu-lab/macos`. See [platform setup](../../docs/platforms.md) for other target routes.

Read [menus](../../docs/menus.md) for ownership, callbacks, and platform availability.
