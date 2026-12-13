# Native control factory contracts

These version 1 factories use the existing native-extension transport: creation kind 9, property update operation 8 and `eidos_ui_extension_event`. Snapshots are complete, owned byte sequences. Do not retain borrowed C pointers. Copy event bytes and defer delivery beyond the current borrowed batch.

Application-registered exact name/version factories take precedence. If none exists, the host resolves a framework builtin of that exact version. Unknown identities or versions are errors. This lookup applies to standalone and embedded hosts.

All integers and IEEE-754 doubles use little-endian encoding, without alignment padding. Decoders must consume the exact payload and validate it before changing native state.

| Name | Properties | Event |
| --- | --- | --- |
| `dev.eidos.slider` | `u64 revision; f64 min, max, value, step` (40 bytes) | `u64 revision; f64 value` (16 bytes) |
| `dev.eidos.progress` | `u32 mode; f64 fraction` (12 bytes) | No events |
| `dev.eidos.choice` | `u64 revision; u32 count, selectedIndex`, then `count` items | `u64 revision; u32 index` (12 bytes) |

A choice item is `u32 keyBytes; u32 labelBytes; key UTF-8; label UTF-8`. `selectedIndex == UINT32_MAX` means no selection. Event indices must identify an item. Keys are unique, nonempty, at most 256 bytes; labels at most 4,096 bytes. Neither permits NUL. Count is at most 4,096 and the full property snapshot at most 1 MiB. Check remaining bytes before allocating or decoding strings. Empty lists are valid.

Slider step zero means continuous. Nonzero steps are finite and positive. Range endpoints, width and value are finite, `min < max`, and the value is in range. Programmatic values may fall between steps and must not be written back while applying properties. User edits snap to `min + n * step` or the exact maximum. There are at most 1,048,576 intervals, counting a shorter final interval. Adjacent values must be representable. Choose the nearest stepped value, including the maximum endpoint; ties choose the higher value. Programmatic invalid states are errors, not inputs to clamp. Continuous integer-backed hosts use positions 0 through 1,048,576 and emit semantic values, not positions.

Progress mode 0 is determinate with a finite fraction in `[0, 1]`. Mode 1 is indeterminate with fraction exactly zero. Other modes are invalid.

## Revision and event delivery

Revisions begin at one and change when slider endpoints/step or the ordered choice key/label list changes. Value and selection changes alone retain the revision. A native action captures its revision when it originates, before asynchronous delivery. Old menu actions must not be retagged with the current revision. Rebuild or dismiss native menus when options change.

The Rust handler checks the current signal configuration as well as the revision, even if its property effect has not run yet. Stale revision, out-of-range values and invalid selection indices do not edit application state. Malformed payloads are errors. Programmatic native updates must not emit user edits. Controls removed or disabled before delivery cannot accept an edit.

## Native ownership and accessibility

Factories own callback targets, listeners and animation resources until disposal. Remove callbacks before returning from dispose. GTK pulse sources and native indeterminate animation must stop on determinate transition, removal and host shutdown; do not invoke Rust each frame. Suspend animation while detached or not presented.

Sliders must expose their semantic minimum, maximum and current value to accessibility. WinUI exposes the semantic range through Slider. Android range/action adapters translate normalized integer positions. UIKit uses normalized Float positions and semantic accessibility value/increment behavior; native accessibility does not promise arbitrary double precision. Android numeric RangeInfo/SET_PROGRESS are available only when conversion to Float preserves finite endpoints/value and an increasing range; otherwise announce the semantic double value/range and provide increment/decrement actions. Continuous accessibility increments use span/100; if rounding leaves the value unchanged, advance to the next representable value toward the endpoint and clamp. Keyboard, pointer and accessibility edits use the same step rule. Forward effective ancestor-disabled state to the actual native control and accessible state.

Native choice callbacks preserve application keys through the index/revision mapping. Native programmatic selection, including initialization or list replacement, must not generate an application edit. Preserve a no-selection state without silently selecting the first item.

Outer `EidosAppearance` decoration does not imply thumb, track or progress-fill tint. A custom factory can provide interior presentation while preserving this interaction contract.
