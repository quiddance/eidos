# Controls Lab

Controls Lab uses the shared slider, single-choice and progress APIs. Change a negative fractional range, switch to continuous interaction, reorder or remove choices, and toggle determinate progress. Disable or unmount the controls to check their lifecycle behavior.

In [src/lib.rs](src/lib.rs), `ChoiceState` stores the selected key. Reverse the choices with Balanced selected, then remove the selected choice. The key stays `balanced` after reversal and clears on removal.

Enter a sample value in the masked field and press Return or Done. The submission count increases and the field clears. Turn off **Clear after submit** and repeat. The field now keeps the masked value. This example only counts submissions.

The [grouped code](../../docs/controls.md#grouped-codes) appears first as a read-only sample. **Change sample** updates the digits. Press **Focus code** and paste `0012-3456` into the editable field. The first two zeroes stay in place. Select digits across the gap to replace them. Return or Done checks that all eight digits are present and clears a complete code.

See [Native controls](../../docs/controls.md) for state validation, event ordering and appearance semantics. To register your own control, see [Native Studio](../rust-native-studio/README.md).

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-controls-lab --target macos --out build/controls-lab
python3 scripts/build.py macos build/controls-lab
open build/controls-lab/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
