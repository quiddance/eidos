# Picker Lab

Choose a civil date, time and opaque RGB color. Limit the date to December or the time to working hours, then reset all settings. The values and bounds update together. If the dialog offers Cancel, use it to keep the previous value.

The [button handlers](src/lib.rs) clamp the selected value inside the same update that changes its bounds. Try a morning time before 09:00, then choose Working hours. The time moves to 09:00.

See [Date, time and color](../../docs/editing.md#date-time-and-color).

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-picker-lab --target macos --out build/picker-lab
python3 scripts/build.py macos build/picker-lab
open build/picker-lab/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
