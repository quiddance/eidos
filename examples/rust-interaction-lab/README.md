# Interaction Lab

A native canvas contains persistent artwork that can be moved, scaled, and rotated. It displays active contacts separately and reports device, pressure, hover, wheel, and gesture events. The text field and buttons retain native editing, focus, and accessibility. Move, rotate, reset, and zoom buttons provide accessible alternatives to gestures.

Build with `cargo run -p eidos-cli -- build examples/rust-interaction-lab/Cargo.toml --target macos --out build/interaction-lab`, then `python3 scripts/build.py macos build/interaction-lab`. Choose the matching target and build platform for iOS, iPadOS, Windows, Linux, or Android.

Toggle the canvas off and on to remount it. Exclusive manipulation and wheel consumption apply on its next mount; use Apply options and remount to apply them immediately. Parent scrolling takes priority when exclusive manipulation is off. Gesture availability depends on native input devices and host support.

See [the interaction API](../../docs/interactions.md).
