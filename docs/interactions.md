# Canvas input and native transfers

Canvas pointer callbacks receive down, move, up, cancel, hover, leave, and wheel events. A contact identifier stays stable until release or cancellation. Coordinates are in the drawing's viewBox, including its centered Contain fit. Device kind distinguishes mouse, touch, pen, and unknown input. Pressure is optional. Timestamps use a native monotonic clock; some hosts record callback receipt rather than hardware sampling time. They do not provide a shared clock across devices.

Keep contact state keyed by `pointer_id`. Remove it on both `Up` and `Cancel`. Native capture can end when scrolling wins, a control is disabled, or its host detaches. Hover and wheel do not start a contact. Wheel deltas use drawing units, positive right and down; observing them does not consume parent scrolling by default. Wheel steps follow native scroll settings and platform conversion, so deltas are not a physical-distance measurement.

## Gestures

Register gestures on a canvas with `Element::gestures`:

```rust
let registration = canvas.gestures(
    GestureOptions { pan: true, pinch: true, ..Default::default() },
    move |event| {
        match event {
            GestureEvent::Capabilities(supported) => capabilities.set(supported),
            GestureEvent::Gesture { kind, phase, x, y, scale, rotation, .. } => {
                // Update the application transform from these cumulative values.
            }
        }
    },
)?;
```

A capability event identifies which gesture kinds the native host supports. It does not guarantee that the current input device can produce each gesture. Pan translation, pinch scale, and rotation are cumulative within a gesture. Rotation uses radians. Long press reports its location. Every recognized gesture has a began phase and an ended or cancelled phase. Keep a transform snapshot at the beginning instead of adding each cumulative update to the previous value.

Parent scrolling takes priority by default. Set `exclusive: true` only for a canvas intended to own manipulation, such as an editor surface. `consume_wheel: true` separately consumes wheel input. These options do not alter adjacent native controls. Supply ordinary labeled controls for equivalent keyboard and screen-reader actions; drawn shapes do not automatically become accessible controls.

## Copying text and files

Attach a source and target to labeled native elements:

```rust
let source = label.drag_source(move || DragData::Text(document.get()))?;
let target = destination.drop_target(DropOptions::default(), move |result| {
    match result {
        Ok(DropData::Text(text)) => received.set(text),
        Ok(DropData::Files(files)) => show_files(files),
        Err(error) => status.set(error.to_string()),
    }
})?;
```

The source reader reacts to signals and supplies an immutable snapshot for each native drag. Changes during a drag apply to the next drag. Transfers are copy-only. A source contains text or files; each file is a `SelectedFile { name, bytes }`. File names are basenames, never paths. Outgoing names follow the same portable rules as file export.

Text is limited to 1 MiB and cannot contain NUL. A transfer contains up to 16 files and 16 MiB of file bytes in total. File names contain at most 255 UTF-8 bytes. `DropOptions` can reduce the accepted count and byte limit or accept only text or files. Native providers load asynchronously, and their advertised sizes are checked while reading. Large or unsupported data reports a typed `TransferError`.

`source.availability()` and `target.availability()` return memos whose initial value is `None`. Native attachment reports `Some(Ok(()))` or an error. Retain each memo outside reactive readers. `target.state()` observes idle, loading, complete, or failed state. `target.cancel()` cancels the current load and suppresses its callback; the target remains registered for another drop. Removing its UI scope or element also retires callbacks. Dropping a registration handle alone leaves it registered.

Registrations on native text inputs return `Unsupported` so the editor retains its own selection and transfer behavior. Use a separate labeled surface beside the editor. Other controls keep their native actions. Transfer support does not grant general filesystem access or a persistent reference to the original file. Direct file drops on Apple and GTK read regular files without following symlinks; directories are not expanded. GTK rejects remote URI schemes. On Windows, WinUI accepts storage items from the drag data package, including streamed files. A source that offers only raw OLE formats may be unavailable.

Each host limits retained transfer data to 32 MiB and incoming loads to 16. Incoming loads reserve their configured byte limit plus bounded transport overhead before reading. Existing source snapshots and pending results share that budget, so two maximum-size loads may not fit simultaneously. Busy work is rejected rather than queued without a bound. Cancellation retains in-flight buffers until the native reader and queued completion actually retire. This is a transfer-payload budget, not a whole-process memory limit.

Android provider URIs and Linux outgoing file URIs have a temporary read lease of up to five minutes after a successful drag ends, or until the host closes. Already-open readers retain their data until they finish. Do not store these URIs as permanent document references. Android embedding hosts must register the generated `EidosDragProvider` with their application-specific `.eidos.drag` authority, `exported=false`, and `grantUriPermissions=true`; no storage permission is required.

[Interaction Lab](../examples/rust-interaction-lab) combines contacts, gestures, hover and wheel with adjacent native controls. [Transfer Lab](../examples/rust-transfer-lab) demonstrates text and file sources, limits, cancellation, target remounting, and transfers between independent windows.
