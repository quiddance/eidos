# Editing, pickers and split panes

Bind each editor, picker or split pane to a typed signal. Call `.style(...)` on the returned `Element` to control its layout and appearance. The [Editor Lab](../examples/rust-editor-lab), [Picker Lab](../examples/rust-picker-lab) and [Split Lab](../examples/rust-split-lab) contain complete applications. Native extension authors can use the [wire contract](native-editing-contract.md).

## Rich text

Start with plain text and use `format` to change just the attributes you need. This example makes the word `Hello` bold.

```rust
use eidos::{signal, EditorState, TextRange};
let document = signal(EditorState::plain("Hello 😀\nSecond line"));
ui.editor("Document", document.clone());
document.update(|state| {
    state.format(TextRange { start: 0, end: 5 }, |style| {
        style.bold = true;
    }).expect("valid range");
});
```

`EditorState` contains `text`, `selection`, `composition`, `runs` and `read_only`. Selection and composition are independent UTF-16 ranges with inclusive starts and exclusive ends. A range may be empty, but its endpoints must fall on Unicode scalar boundaries. For example, the emoji in `a😀z` occupies `1..3`. The range `1..2` cuts the emoji in half. Use `text.encode_utf16().count()` when constructing a selection that covers the whole document.

The shared text uses LF line endings. `EditorState::plain` converts CRLF and CR to LF. A directly constructed state containing CR or NUL fails validation. Native editing updates the signal with the same LF representation.

`TextStyle` supports bold, italic, underline, strikethrough and an optional foreground `Color`. `TextRun` applies a style to a nonempty range. Runs must be sorted and disjoint. Text outside them uses native defaults. `format(range, edit)` splits and merges runs as needed while retaining attributes that the closure does not change. Formatting an empty range does nothing. Set native typing attributes through the platform's editing commands when available.

On Windows, the editor uses a WinUI `RichEditBox`. Use a `TextRun` with a foreground `Color` to set the color of a range.

`validate()` checks the state before you submit it. The encoded document, including its text and formatting, must fit within 1 MiB and contain at most 4,096 runs. An oversized update fails validation. Eidos does not truncate the text.

### Composition and undo

User typing, selection and marked-text changes arrive as one document snapshot. `composition` reports the native IME's marked range. Let the IME start the composition session. Setting a new document or changing formatting or selection from Rust ends the current native composition. An accepted native edit can flow through a signal without resetting that composition or replacing the text again.

`read_only` prevents native text and formatting edits while allowing selection. Application code can still replace a read-only document. Native clipboard and undo commands operate on the editor. On Apple platforms, replacing the whole document from Rust clears that editor's undo history. Style-only toolbar edits register native undo. Android retains native text undo, but its public APIs do not provide rich-format undo grouping for direct external span edits. Undo grouping is platform-dependent.

## Date, time and color

Use separate signals for calendar dates and local times. This time picker allows appointments between 09:00 and 17:00.

```rust
use eidos::{signal, CivilDate, DatePickerState, TimeOfDay, TimePickerState, Color};
let date = signal(DatePickerState {
    value: CivilDate { year: 2026, month: 12, day: 5 },
    min: CivilDate { year: 2020, month: 1, day: 1 },
    max: CivilDate { year: 2030, month: 12, day: 31 },
});
let time = signal(TimePickerState {
    value: TimeOfDay { hour: 9, minute: 30 },
    min: TimeOfDay { hour: 9, minute: 0 },
    max: TimeOfDay { hour: 17, minute: 0 },
});
let color = signal(Color::rgb(0x3269d9));
ui.date_picker("Date", date.clone());
ui.time_picker("Time", time.clone());
ui.color_picker("Color", color.clone());
```

Dates are Gregorian calendar values between years 1601 and 9999. Times contain an hour from 0 to 23 and a minute from 0 to 59. They do not represent timestamps or carry a time zone. Time bounds apply within one day. Handle overnight intervals in your application.

Change a value and its bounds in the same signal update. Every state must satisfy `min <= value <= max`, and each date or time must be valid. Date and time state types provide `validate()`. A native event from an older application state is ignored.

Color pickers accept opaque RGB colors. The alpha byte of `Color` must be 255. `Color::rgb(...)` sets it for you. The control uses native color selection on Apple platforms, GTK and Windows. Android presents native red, green and blue sliders in an owned dialog because Android has no standard color dialog.

Apple color selection can update the signal continuously. Closing its panel retains the selected color. The WinUI color flyout commits on OK. Dismissing it preserves the original color. GTK color dialogs and Android picker dialogs commit on confirmation. Inline date and time controls apply changes immediately. A disabled or removed control dismisses its owned presentation and ignores any late result.

## Split panes

Set the minimum space each pane needs, then choose how to divide the extra space. A position of `0.5` splits the extra space evenly.

```rust
use eidos::{signal, style, SplitAxis, SplitState};
let split = signal(SplitState {
    position: 0.5,
    min_first: 120.0,
    min_second: 160.0,
    collapsed: None,
});
ui.split(SplitAxis::Horizontal, split.clone(), style! { grow: 1 },
    |ui| { ui.text(|| "First pane".into()); },
    |ui| { ui.text(|| "Second pane".into()); },
);
```

Horizontal splits place panes side by side. Vertical splits place the first pane above the second. Each builder creates an ordinary mounted container, so panes can contain editors, lists or another split.

Taffy owns all pane and divider geometry. The divider occupies 8 logical units. `min_first` and `min_second` are preferred minimum extents along the split axis. When there is room, `position` is the first pane's share of the space remaining after those minima and the divider. For a 708-unit horizontal split with minima 100 and 200, `position: 0.25` gives the first pane 200 units. The calculation is `100 + (708 - 8 - 100 - 200) * 0.25`.

If the viewport is smaller than the combined minima, Taffy shrinks both panes proportionally. Position must be finite and between 0 and 1. Minima must be finite, nonnegative and representable as layout dimensions. Split padding and gaps are zero. Put content padding inside each pane.

Set `collapsed` to `Some(SplitPane::First)` or `Some(SplitPane::Second)` to hide and disable that pane while keeping its children mounted. Set it to `None` to restore both panes. The visible pane fills the available space, and the divider can restore a collapsed pane. Dragging and keyboard adjustment change the signal. You can also reset it from Rust. Text and local signal state inside a pane survive dragging, collapse and restoration.
