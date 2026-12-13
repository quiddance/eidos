# Controls Lab

Controls Lab uses the shared slider, single-choice and progress APIs. Change a negative fractional range, switch to continuous interaction, reorder or remove choices, and toggle determinate progress. Disable or unmount the controls to check their lifecycle behavior.

In [src/lib.rs](src/lib.rs), `ChoiceState` stores the selected key. Reverse the choices with Balanced selected, then remove the selected choice. The key stays `balanced` after reversal and clears on removal.

See [Native controls](../../docs/controls.md) for state validation, event ordering and appearance semantics. To register your own control, see [Native Studio](../rust-native-studio/README.md).

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-controls-lab --target macos --out build/controls-lab
python3 scripts/build.py macos build/controls-lab
open build/controls-lab/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
