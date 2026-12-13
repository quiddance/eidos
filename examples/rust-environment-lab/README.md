# Environment Lab

Environment Lab displays the host's color and motion preferences. Turn the custom palette on or off, click the preview action, and enable the busy preview. The busy indicator uses native animation only when the host explicitly allows motion. Reduced or unknown motion keeps it static. Change preferences through the operating system to see reactive updates.

The app does not modify system settings. Its custom colors do not change every native control's theme. Before the first native snapshot, the status says that it is waiting. Unknown preferences remain visible as unknown.

The [palette function](src/lib.rs) accepts an optional environment so the preview can draw before the host reports its preferences.

See [Native environment preferences](../../docs/environment.md) for API values, unknown states and observer lifetime.

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-environment-lab --target macos --out build/environment-lab
python3 scripts/build.py macos build/environment-lab
open build/environment-lab/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
