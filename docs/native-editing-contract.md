# Native editing extensions

The built-in editor, picker and split-divider factories use version 1 of `NativeExtension`. They share the existing extension creation, property-update and event transport. Application builders use the typed APIs in [the editing guide](editing.md); this document specifies the payloads for native host authors.

All integers and floats are little-endian. Payloads contain values and UTF-8 bytes, never pointers or native object layouts. Validate lengths, bounds, enum values and reserved bits before accessing data. Copy borrowed bytes before scheduling a callback. An extension must stop sending events when disposed or disabled by an ancestor, and must release any owned presentation or pointer capture.

## Editor

Factory name: `dev.eidos.editor`, version 1. Properties and events have the same layout:

| Byte offset | Type | Field |
| --- | --- | --- |
| 0 | u64 | Revision, nonzero |
| 8 | u64 | Event serial; properties use zero |
| 16 | u32 | Flags: bit 0 is read-only; other bits must be zero |
| 20 | u32 | Selection start in UTF-16 units |
| 24 | u32 | Selection end in UTF-16 units |
| 28 | u32 | Composition start, or `UINT32_MAX` |
| 32 | u32 | Composition end, or `UINT32_MAX` |
| 36 | u32 | UTF-8 text byte count |
| 40 | u32 | Formatting run count |
| 44 | bytes | Text, followed immediately by runs |

Each run occupies 16 bytes: `start: u32`, `end: u32`, `flags: u32`, `rgba: u32`. Style bits are bold (1), italic (2), underline (4), strikethrough (8) and foreground-present (16). No other bits are valid. RGBA has alpha in the least significant byte and must be zero when foreground-present is unset.

The total length must equal `44 + text_byte_count + run_count * 16`, fit within 1 MiB, and contain no more than 4,096 runs. Text must be valid UTF-8 without NUL or CR. LF is the shared newline representation. Ranges use inclusive starts and exclusive ends; both endpoints must fall on Unicode scalar boundaries in the UTF-16 encoding. Selection and composition may be empty and are independently valid within the text. Both composition fields must be `UINT32_MAX` when composition is absent. Runs must be nonempty, sorted and disjoint. Omitted ranges use native defaults.

Native storage may use CRLF or CR. Normalize only the outgoing snapshot to LF and map selection, composition and run offsets when CRLF collapses to one code unit. Do not rewrite an active IME's native storage just to normalize a snapshot. `EditorState::plain` normalizes application input; directly supplied states must already use LF.

A revision identifies an application-driven state. Accepted native events retain that revision. Before writing a native observation into the signal, the core records it as the comparison baseline, so the reactive echo does not create a new revision. Event serials must be nonzero and strictly increase within a revision. The core rejects stale revisions and repeated or decreasing serials. Read-only events may change selection or composition, but cannot change text, formatting or the read-only flag.

On an update with the same revision, the native editor retains its text, spans, selection and marked text. A new revision is an explicit application edit: end the native composition, then replace only the changed text, attributes and selection under callback suppression. A composition field in properties is an observation, not a request to install an IME session. Style-only updates must not set the text string.

Capture text, attributed runs, selection and composition as one atomic native snapshot. Coalesce identical snapshots and suppress callbacks while applying properties or disposing. Native clipboard, text undo, selection and IME behavior belong to the native editor. Host keyboard state must report text-input and composing state from the actual responder.

On Apple platforms, whole-document replacement clears that editor's undo history; style-only application edits register native undo. Android retains native text undo, but public platform APIs do not supply rich-format undo grouping for direct external span changes. Hosts need not promise identical undo grouping.

## Pickers

All picker properties begin with a nonzero `revision: u64`. Native events return that revision and the chosen value. The core advances it for external state changes, keeps it for accepted native echoes, and rejects stale or out-of-range events.

| Factory | Properties after revision | Property length | Event after revision | Event length |
| --- | --- | --- | --- | --- |
| `dev.eidos.date-picker` | Value, minimum and maximum dates | 44 bytes | Chosen date | 20 bytes |
| `dev.eidos.time-picker` | Value, minimum and maximum minutes | 20 bytes | Chosen minutes | 12 bytes |
| `dev.eidos.color-picker` | RGBA | 12 bytes | Chosen RGBA | 12 bytes |

A date is three consecutive `u32` values: year, month and day. Dates use the Gregorian calendar, with years 1601 through 9999. Time values are `u32` minutes since midnight in `0..=1439`. Date and time models must satisfy `minimum <= value <= maximum`. Times are civil values within one day; payloads carry no timestamp or time zone. RGBA is a packed `u32`, with alpha in the least significant byte; picker alpha must be 255.

Use native inline controls or owned native dialogs. Android color selection composes native channel sliders in a dialog because the platform has no standard color dialog. A native preview may update the signal continuously. Where the presentation offers Cancel, cancelling must retain the original value. Document whether each platform commits continuously or on confirmation.

Dismiss presentations on disable, removal and owner closure. Retain the host's presentation ownership rules. Do not let nested native loops reenter a borrowed Rust update batch; defer presentation and event delivery to a safe boundary. Labels, accessibility and shared outer appearance apply to these controls.

## Split divider

Factory name: `dev.eidos.split-divider`, version 1.

| Byte offset | Type | Property |
| --- | --- | --- |
| 0 | u64 | Nonzero revision |
| 8 | u32 | Axis: 0 for horizontal, 1 for vertical |
| 12 | u32 | Collapse: 0 for none, 1 for first pane, 2 for second pane |
| 16 | f64 | Position in `0..=1` |
| 24 | f64 | First pane's preferred minimum |
| 32 | f64 | Second pane's preferred minimum |

Properties are exactly 40 bytes. Events are exactly 16 bytes: `revision: u64`, then `position: f64`. Position and minima must be finite; minima must be nonnegative and representable as layout dimensions. The core advances revisions for external state changes, retains the revision for native echoes and rejects stale events. A valid divider event clears collapse.

The core mounts two ordinary pane containers and a native divider. Taffy is the sole geometry owner. Horizontal means side by side; vertical means top and bottom. The divider occupies 8 logical units. Pane flex bases are their preferred minima, with grow factors `position` and `1 - position`, shrink factors of 1, and minimum layout extents of zero. When space is insufficient, the bases shrink proportionally. This uses one ordinary Taffy layout pass.

For a pointer drag, calculate the desired position from actual geometry:

```text
extra = parent_extent - 8 - min_first - min_second
position = clamp((divider_origin + drag_delta - min_first) / extra, 0, 1)
```

Do not emit if `extra <= 0`. Use the actual divider origin at drag start rather than a previously requested fraction. The native divider can inspect its own frame and parent bounds, but must not resize the panes itself. Split padding and gaps are zero; outer width, height and grow properties still apply.

A collapsed pane remains mounted with zero basis and grow, opacity zero and disabled interaction; the other pane grows to fill the available space. Clip collapsed descendants. Restore both panes through a valid divider event or an external state change.

Capture the pointer or touch for the drag and cancel on capture loss, disable or disposal. Support arrow keys, Home and End, accessible adjustable values and a desktop resize cursor. Expand the touch target to at least 24 logical units through native hit slop where the host supports it. Keep pane children mounted throughout interaction and avoid permanent per-frame timers.
