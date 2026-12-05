# Controls Lab

Controls Lab uses the shared slider, single-choice and progress APIs. Change a negative fractional range, switch to continuous interaction, reorder or remove choices, and toggle determinate progress. Disable or unmount the controls to check their lifecycle behavior.

Build for your target with the normal compiler:

```sh
cargo run -p eidos-cli -- build examples/rust-controls-lab --target macos --out build/controls-lab
python3 scripts/build.py macos build/controls-lab
```

Use `ios`, `ipados`, `android`, `windows` or `linux` as compiler targets. Apple simulator builds use `ios-simulator` or `ipados-simulator` with `scripts/build.py`.

See [Native controls](../../docs/controls.md) for state validation, event ordering and appearance semantics. Native Studio separately demonstrates application-defined factories.
