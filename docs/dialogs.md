# Native alerts and confirmations

Use a scoped `System` handle to present a native dialog from an attached, active window:

```rust
use eidos::Confirmation;
let system = ui.system();
ui.button("Remove draft", move || {
    let document = document.clone();
    let request = system.confirm(
        Confirmation::new("Remove this draft?", "This removes the unsaved draft."),
        move |result| {
            if matches!(result, Ok(true)) {
                document.set(None);
            }
        },
    );
    // Handle an immediate error before presentation was queued.
    if let Err(error) = request {
        status.set(error.to_string());
    }
});
```

`Alert::new(title, message)` supplies an `OK` acknowledgement. `Confirmation::new(title, message)` supplies `Continue` and `Cancel`; its public `accept` and `cancel` fields let you name the action. Alert's acknowledgement field is `acknowledge`. Dismissing a confirmation without accepting it returns `false`.

A confirmation completes with `Ok(true)` for acceptance and `Ok(false)` for native dismissal, including its cancel button. An alert completes with `Ok(())` when dismissed. Presentation failures use `SystemError`. File pickers and dialogs share one native presentation slot, so a competing request returns `Busy` rather than stacking another modal surface.

Dropping a request handle leaves it running. Explicit `SystemRequest::cancel()`, disposal of the scope that created the `System` handle, or host closing cancels presentation and suppresses the callback. Completion runs on the UI thread after native presentation has ended. A cancelled native callback cannot revive a retired request.

Titles allow up to 256 UTF-8 bytes, messages 16 KiB, and button labels 128 bytes. Labels must be nonempty. NUL is forbidden throughout. Titles and buttons are single-line text; messages may contain newline and tab. Native platforms choose their own button order and appearance. Dialogs do not activate another application window or guarantee focus restoration to a removed control.

[Dialog Lab](../examples/rust-dialog-lab) provides editable dialog text, cancellation before presentation, and a confirmation opened from an alert completion.
