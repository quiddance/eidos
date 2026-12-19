# Native alerts and confirmations

For an editable form or other custom content, see [dialogs and sheets](overlays.md#edit-a-draft-in-a-dialog).

Ask for confirmation from an attached, active window. Only remove the draft if the user accepts.

```rust
use eidos::{signal, Confirmation};
let document = signal(Some(String::from("Draft")));
let status = signal(String::new());
let display = status.clone();
ui.text(move || display.get());
let system = ui.system();
ui.button("Remove draft", move || {
    let document = document.clone();
    let failure = status.clone();
    let request = system.confirm(
        Confirmation::new("Remove this draft?", "This removes the unsaved draft."),
        move |result| match result {
            Ok(true) => document.set(None),
            Ok(false) => {}
            Err(error) => failure.set(error.to_string()),
        },
    );
    if let Err(error) = request {
        status.set(error.to_string());
    }
});
```

## Choose buttons and handle results

Use `system.alert(Alert::new(title, message), callback)` for a notice. Set `acknowledge` to change the default `OK` label. For a confirmation, set `accept` and `cancel` to replace `Continue` and `Cancel` with specific actions such as "Remove" and "Keep".

A confirmation completes with `Ok(true)` for acceptance and `Ok(false)` for native dismissal, including its cancel button. An alert completes with `Ok(())` when dismissed. Presentation failures use `SystemError`. File pickers and dialogs share one native presentation slot, so a competing request returns `Busy`.

## Cancel a pending dialog

Dropping a [request handle](system-services.md#cancellation-and-lifetime) leaves it running. Explicit `SystemRequest::cancel()`, disposal of the scope that created the `System` handle, or host closing cancels presentation and suppresses the callback. Completion runs on the UI thread after native presentation has ended. A cancelled native callback cannot revive a retired request.

## Dialog text

Titles allow up to 256 UTF-8 bytes, messages 16 KiB, and button labels 128 bytes. Labels must be nonempty. NUL is forbidden throughout. Titles and buttons are single-line text. Messages may contain newline and tab. Native platforms choose their own button order and appearance. Dialogs do not activate another application window or guarantee focus restoration to a removed control.

[Dialog Lab](../examples/rust-dialog-lab) provides editable dialog text, cancellation before presentation, and a confirmation opened from an alert completion.
