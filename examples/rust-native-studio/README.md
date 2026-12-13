# Native Studio

Native Studio mounts a platform slider through a typed Rust contract. Change its value, disable it, or unmount and remount it. The surrounding Eidos labels show native events and application lifecycle notifications.

The adapters use [NSSlider and UISlider](native/apple/RangeControl.swift), [GtkScale](native/linux/range_control.c), [WinUI Slider](native/windows/RangeControl.cpp) and [SeekBar](native/android/RangeControl.java). Rust sends the minimum, maximum and current value as three little-endian `f64` values. A change event carries one `f64`. See the [native integration guide](../../docs/native-integration.md) for registration and packaging.

The [Rust contract](src/lib.rs) names the extension `dev.eidos.example.range`, version 1. The [manifest](Cargo.toml) maps each platform to its source directory and registration function.

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-native-studio --target macos --out build/native-studio
python3 scripts/build.py macos build/native-studio
open build/native-studio/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
