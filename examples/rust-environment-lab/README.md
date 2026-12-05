# Environment Lab

Environment Lab displays the host's color and motion preferences. Turn the custom palette on or off, click the preview action, and enable the busy preview. The busy indicator uses native animation only when the host explicitly allows motion; reduced or unknown motion keeps it static. Change preferences through the operating system to see reactive updates.

The app does not modify system settings. Its custom colors do not change every native control's theme. Before the first native snapshot, the status says that it is waiting. Unknown preferences remain visible as unknown.

```sh
cargo run -p eidos-cli -- build examples/rust-environment-lab/Cargo.toml --target macos --out build/environment-lab
python3 scripts/build.py macos build/environment-lab
```

Use the normal `ios`, `ipados`, `android`, `windows` or `linux` compiler target for other hosts. Apple simulator builds use `ios-simulator` or `ipados-simulator` in the build script. Platform prerequisites are listed in [Platform setup](../../docs/platforms.md).

See [Native environment preferences](../../docs/environment.md) for API values, unknown states and observer lifetime.
