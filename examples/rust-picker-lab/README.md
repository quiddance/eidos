# Picker Lab

Choose a civil date, time and opaque RGB color. Limit the date to December or the time to working hours, then reset all settings. The values and bounds update together. Cancel in a dialog that provides it leaves the prior signal value unchanged.

Build with `cargo run -p eidos-cli -- build examples/rust-picker-lab/Cargo.toml --target macos --out build/picker-lab`, then `python3 scripts/build.py macos build/picker-lab`. Choose the matching target and build platform for iOS, iPadOS, Windows, Linux or Android.

See [editing, picker and split APIs](../../docs/editing.md).
