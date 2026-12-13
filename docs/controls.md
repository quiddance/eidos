# Native controls

Use a [slider](#slider) for a numeric range or a [choice](#single-choice) for a list of named options. Both write user edits back to a signal. A [progress indicator](#progress) only reads state. All three return an `Element` that accepts a reactive [style](layout.md#responsive-styles).

## Slider

Keep the range, step and value in a single `SliderState` signal. When the range changes, set all three together so the current value stays in bounds.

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

Native edits update `value` while preserving the current range and step. `None` means continuous interaction. WinUI uses the semantic range and a step frequency of 1/1,048,576 of the span for continuous sliders. Android uses 1,048,576 normalized intervals. UIKit also uses normalized Float positions. These controls can round intermediate values even in continuous mode.

A step must be positive and representable, with at most 1,048,576 intervals. Values are `min + n * step`, plus the exact maximum endpoint when the last interval is shorter. User edits snap to the nearest value, rounding ties up. `SliderState::snap` applies that rule to a candidate value. Use it with a valid range and step when an application explicitly wants snapping.

The range, its width and the value must be finite. The value must lie within the range. You can set a value between steps programmatically. Native display can quantize a value, but encoding never changes application state. `validate()` returns an error explaining an invalid state. Invalid states fail at mount time or when the signal updates.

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

Give each option a stable key so reordering the list preserves the selection. To remove a selected item, clear or replace `selected` in the same signal update. `None` represents no selection. Native user selection sets a key. An empty list is valid. No default selection is written into the signal.

Keys must be unique, contain 1 to 256 UTF-8 bytes and contain no NUL. Labels may contain up to 4,096 UTF-8 bytes and no NUL. A control supports at most 4,096 choices, with a total encoded snapshot of at most 1 MiB. `ChoiceState::validate()` checks these constraints, including whether the selected key exists.

A native menu action created before the ordered options change is ignored. Old slider events are likewise ignored after a range or step change. Value-only updates do not cancel already queued user edits. The UI loop processes them in order.

## Progress

```rust
let busy = eidos::signal(false);
let completed = eidos::signal(0.25);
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

Use `style` for layout, outer decoration and enabled state. An ancestor's disabled state prevents interaction with its controls. Native keyboard and accessibility behavior remain available. Sliders report values in the units of your range. Android can publish a numeric accessibility range only when its Float endpoints and value remain finite and distinct. For wider or narrower double ranges, it announces the semantic value/range and provides increment and decrement actions. Continuous accessibility increments use one hundredth of the span. If rounding leaves the value unchanged, they advance to the next representable value toward the endpoint.

Background, border and corner radius describe the outer view. They do not specify a slider thumb, track or progress fill. Native interiors use platform defaults in this API. For example, a choice may appear as a menu on a phone and a drop-down on a desktop.

To replace the interior, register a native factory with the [built-in control's identity and exact version](native-controls-contract.md). Application factories take precedence over framework defaults, including in embedded hosts. Implement the complete binary contract, native interaction and accessibility behavior on each target you support. [Native Studio](../examples/rust-native-studio) registers a separate extension.

See [Controls Lab](../examples/rust-controls-lab/README.md) for dynamic ranges, keyed choices, progress modes and conditional mounting.
