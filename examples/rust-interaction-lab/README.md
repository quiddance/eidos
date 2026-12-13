# Interaction Lab

Move, scale and rotate the artwork on the canvas. The canvas displays active contacts separately and reports device, pressure, hover, wheel, and gesture events. The text field and buttons retain native editing, focus, and accessibility. Move, rotate, reset, and zoom buttons provide accessible alternatives to gestures.

In [src/lib.rs](src/lib.rs), compare the gesture handlers with the buttons that change the artwork without pointer input.

Toggle the canvas off and on to remount it. Exclusive manipulation and wheel consumption apply on its next mount. Use Apply options and remount to apply them immediately. Parent scrolling takes priority when exclusive manipulation is off. Gesture availability depends on native input devices and host support.

See [the interaction API](../../docs/interactions.md).

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-interaction-lab --target macos --out build/interaction-lab
python3 scripts/build.py macos build/interaction-lab
open build/interaction-lab/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
