# Native Studio

A platform slider mounted through a typed Rust contract. Change its value, disable it, or unmount and remount it. The surrounding Eidos labels show native events and application lifecycle notifications.

The native sources use NSSlider, UISlider, GtkScale, a Win32 trackbar, and Android SeekBar. Properties carry three little-endian doubles; events carry one. See the [native integration guide](../../docs/native-integration.md) for registration and packaging.

```sh
cargo run -p eidos-cli -- build examples/rust-native-studio --target macos --out build/native-studio
python3 scripts/build.py macos build/native-studio
```

Use the matching target and platform setup from the [main README](../../README.md) for other systems.
