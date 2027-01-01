# Native control factory contracts

For application code, see [controls](controls.md). To replace a built-in factory, [register your implementation](native-integration.md#add-a-native-control) with the name and version below.

Create version 1 controls with `EIDOS_UI_EXTENSION` (kind 9). Apply each `EIDOS_SET_EXTENSION` (operation 8) as a complete property snapshot. Send edits through `eidos_ui_extension_event`. Do not retain borrowed C pointers. Copy event bytes and defer delivery beyond the current borrowed batch.

In standalone and embedded hosts, look up the exact name and version in the application's registry first. If the registry has no match, try the built-in factory. Report an error if neither matches.

## Decode a property snapshot

All integers and IEEE-754 doubles use little-endian encoding, without alignment padding. Decoders must consume the exact payload and validate it before changing native state.

| Name | Properties | Event |
| --- | --- | --- |
| `dev.eidos.separator` | `u32 orientation` (4 bytes) | No events |
| `dev.eidos.slider` | `u64 revision; f64 min, max, value, step` (40 bytes) | `u64 revision; f64 value` (16 bytes) |
| `dev.eidos.progress` | `u32 mode; f64 fraction` (12 bytes) | No events |
| `dev.eidos.progress-options` | `u32 mode; f64 fraction` (12 bytes) | No events |
| `dev.eidos.progress-ring` | `u32 mode; f64 fraction` (12 bytes) | No events |
| `dev.eidos.choice` | `u64 revision; u32 count, selectedIndex`, then `count` items | `u64 revision; u32 index` (12 bytes) |

### Choice

A choice item is `u32 keyBytes; u32 labelBytes; key UTF-8; label UTF-8`. `selectedIndex == UINT32_MAX` means no selection. Event indices must identify an item. Keys are unique, nonempty, at most 256 bytes. Labels can contain up to 4,096 bytes. Neither permits NUL. Count is at most 4,096 and the full property snapshot at most 1 MiB. Check remaining bytes before allocating or decoding strings. Empty lists are valid.

### Slider

Slider step zero means continuous. Nonzero steps are finite and positive. Range endpoints, width and value are finite, `min < max`, and the value is in range. Programmatic values may fall between steps and must not be written back while applying properties.

User edits snap to `min + n * step` or the exact maximum. There are at most 1,048,576 intervals, counting a shorter final interval. Adjacent values must be representable. Choose the nearest stepped value, including the maximum endpoint. Ties choose the higher value. Reject invalid programmatic values without clamping them. For continuous controls with integer storage, map positions 0 through 1,048,576 back to the slider's range before sending events.

### Separator

Orientation is fixed at creation. Use 0 for a horizontal line with intrinsic size 0 × 1 and 1 for a vertical line with intrinsic size 1 × 0. Reject other values. Draw a single device pixel across the assigned length using the current theme and scale. Exclude the line from hit testing, keyboard focus and accessibility navigation.

### Progress

The original `dev.eidos.progress` factory accepts only modes 0 and 1. Register `dev.eidos.progress-options` separately to support all five modes.

| Mode | Presentation | Accessibility |
| --- | --- | --- |
| 0 | Measured fraction | Expose the value |
| 1 | Indeterminate activity | Expose the activity |
| 2 | Measured fraction | Decorative |
| 3 | Indeterminate activity | Decorative |
| 4 | Inactive indeterminate indicator | Decorative |

Modes 0 and 2 require a finite fraction in `[0, 1]`. In the other modes the fraction field must be zero and carries no measurement. Reject all other modes. Keep mode 4 stopped across reattachment and resume. Restore the native accessible control when switching back to mode 0 or 1.

### Progress ring

`dev.eidos.progress-ring` shares modes 0–3 and the fraction validation rules above. For rings, mode 4 means stationary unknown progress with an accessible label and no numeric value. Mode 5 draws the same stationary arc as decoration. Both require zero in the fraction field. Reject other modes.

Keep the native view passive for pointer and keyboard input. Stop animation on suspension and disposal. On resume, animate only modes 1 and 3 when motion is allowed. Switching between modes must preserve the view and clear any obsolete accessible percentage.

## Revision and event delivery

Revisions begin at one and change when slider endpoints/step or the ordered choice key/label list changes. Value and selection changes alone retain the revision. A native action captures its revision when it originates, before asynchronous delivery. Old menu actions must not be retagged with the current revision. Rebuild or dismiss native menus when options change.

The Rust handler checks the current signal configuration as well as the revision, even if its property effect has not run yet. Stale revisions, out-of-range values and invalid selection indices do not edit application state. Malformed payloads are errors. Programmatic native updates must not emit user edits. Controls removed or disabled before delivery cannot accept an edit.

## Native ownership and accessibility

Factories own callback targets, listeners and animation resources until disposal. Remove callbacks before returning from dispose. GTK pulse sources and native indeterminate animation must stop on determinate transition, removal and host shutdown. Do not invoke Rust each frame. Suspend animation while detached or not presented.

Forward the disabled state of ancestors to the native control and its accessibility state. Expose the slider's actual minimum, maximum and current value. Native accessibility APIs may round these values.

- WinUI uses the range of the native `Slider`.
- UIKit uses normalized `Float` positions. Report the actual value and implement adjustable accessibility actions.
- Android translates normalized integer positions. Use numeric `RangeInfo` and `SET_PROGRESS` only if conversion to `Float` preserves finite endpoints, a finite value and an increasing range. Otherwise announce the double value and range and provide increment and decrement actions.

For continuous accessibility adjustments, use one hundredth of the span. If rounding leaves the value unchanged, advance to the next representable value toward the endpoint and clamp. Apply the same step rule to keyboard, pointer and accessibility edits.

Native choice callbacks preserve application keys through the index/revision mapping. Native programmatic selection, including initialization or list replacement, must not generate an application edit. Preserve a no-selection state without silently selecting the first item.

Outer `EidosAppearance` decoration does not imply thumb, track or progress-fill tint. A custom factory can provide interior presentation while preserving this interaction contract.
