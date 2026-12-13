# Native controls

`Ui::slider`, `Ui::choice` and `Ui::progress` create native controls. They return an `Element`, so layout and reactive `style` work as they do for buttons and inputs.

## Slider

A slider owns one signal containing its range, step and value. Update them together when changing the range:

```rust
use eidos::{signal, SliderState};
let adjustment = signal(SliderState {
    min: -1.0,
    max: 1.0,
    value: 0.0,
    step: Some(0.25),
});
ui.slider("Adjustment", adjustment.clone());
adjustment.set(SliderState {
    min: -2.5,
    max: 2.5,
    value: 0.0,
    step: Some(0.5),
});
```

Native edits update `value` while preserving the current range and step. `None` means continuous interaction. WinUI uses the semantic range and a step frequency of 1/1,048,576 of the span for continuous sliders. Android uses 1,048,576 normalized intervals. UIKit also uses normalized Float positions. Intermediate native values are quantized. Continuous interaction does not promise arbitrary floating-point precision.

A step must be positive and representable, with at most 1,048,576 intervals. Values are `min + n * step`, plus the exact maximum endpoint when the last interval is shorter. Interaction chooses the nearest value; ties choose the higher value. `SliderState::snap` applies that rule to a candidate value. Use it with a valid range and step when an application explicitly wants snapping.

The range, its width and the value must be finite. The value must lie within the range. Programmatic values may fall between steps; only user edits snap. Native display can quantize a value, but encoding never changes application state. `validate()` returns an error explaining an invalid state. Mounting or reactively supplying an invalid state fails instead of silently changing the model.

## Single choice

```rust
use eidos::{signal, Choice, ChoiceState};
let mode = signal(ChoiceState {
    items: vec![
        Choice { key: "quiet".into(), label: "Quiet".into() },
        Choice { key: "fast".into(), label: "Fast".into() },
    ],
    selected: Some("quiet".into()),
});
ui.choice("Mode", mode.clone());
```

Keys belong to the application. Reordering items retains selection by key. To remove a selected item, clear or replace `selected` in the same signal update. `None` represents no selection; native user selection sets a key. An empty list is valid. No default selection is written into the signal.

Keys must be unique, contain 1 to 256 UTF-8 bytes and contain no NUL. Labels may contain up to 4,096 UTF-8 bytes and no NUL. A control supports at most 4,096 choices, with a total encoded snapshot of at most 1 MiB. `ChoiceState::validate()` checks these constraints, including whether the selected key exists.

A native menu action created before the ordered options change is ignored. Old slider events are likewise ignored after a range or step change. Value-only updates do not cancel already queued user edits; those edits are processed in UI-loop order.

## Progress

```rust
ui.progress("Download", move || {
    if busy.get() {
        eidos::Progress::Indeterminate
    } else {
        eidos::Progress::Fraction(completed.get())
    }
});
```

Fractions must be finite and between zero and one. Progress has no edit callback. Native hosts own indeterminate animation and stop it when the control is removed or the host closes. The Rust application does not run an animation loop.

## Appearance and native behavior

Use `style` for layout, outer decoration and enabled state. An ancestor's disabled state prevents interaction with its controls. Native keyboard and accessibility behavior remain available; sliders expose semantic values rather than normalized internal positions. Android can publish a numeric accessibility range only when its Float endpoints and value remain finite and distinct. For wider or narrower double ranges, it announces the semantic value/range and provides increment/decrement actions instead of an unusable numeric range. Continuous accessibility increments use one hundredth of the span; if rounding leaves the value unchanged, they advance to the next representable value toward the endpoint.

Background, border and corner radius describe the outer view. They do not specify a slider thumb, track or progress fill. Native interiors use platform defaults in this API. Platform control shapes and selection presentations can differ: a mobile choice menu need not look like a desktop drop-down.

For custom interior presentation, register an exact-version native factory for the builtin identity. Application factories take precedence over framework defaults, including in embedded hosts. Implement the complete binary contract, native interaction and accessibility behavior on each target you support. Native Studio remains an example of registering an independent extension.

See [Controls Lab](../examples/rust-controls-lab/README.md) for dynamic ranges, keyed choices, progress modes and conditional mounting.
