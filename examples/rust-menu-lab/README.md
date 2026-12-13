# Menu Lab

Enable or disable actions, change a checked option, and toggle an extra submenu. Open the anchored native menu to exercise the current model. Supported hosts also install the same actions in a native menu bar. Check Capabilities to see whether the host provides a menu bar.

The [items function](src/lib.rs) builds the menu from the current signals. Change Checked option before opening the menu again.

Read [menus](../../docs/menus.md) for ownership, callbacks, and platform availability.

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-menu-lab --target macos --out build/menu-lab
python3 scripts/build.py macos build/menu-lab
open build/menu-lab/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
