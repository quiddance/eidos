# Native focus

Keep the `Element` returned by `ui.input` to move focus to that field from a button. Read its `focused()` memo to see whether the field received focus.

```rust
let name = eidos::signal(String::new());
let field = ui.input("Name", name.clone());
let focused = field.focused();
ui.text(move || format!("Name focused: {}", focused.get()));
ui.button("Focus name", move || field.request_focus());
```

## When to request focus

`request_focus()` queues a best-effort request after the current native updates and layout. The target must be attached, visible, enabled and able to accept focus in an already active or key host window. A request made before attachment or while the window is inactive may be discarded. Request focus from a user action or an appropriate active lifecycle callback after attachment. Native text controls may show the software keyboard when focused. The framework does not separately activate another window or retry automatically on attachment.

`focused()` returns a read-only `Memo<bool>`. It is true when the control or one of its internal editors owns native input focus or hardware-keyboard navigation focus. UIKit can have different owners for those two kinds of focus, so two elements may both report true. Native responder ownership is separate from application activation and can persist while a window is inactive.

## Lifetime and native behavior

Focus observation starts when first requested. Observers use ordinary reactive scopes. A surviving observer becomes false when its target is removed or the host closes. Stop reading the memo when its own scope ends. Removed targets ignore later focus requests and stale native reports.

Focus changes can update signals or mount and remove views. Both native owners are published together, so observers do not see a partially updated pair. Only observed controls whose focus membership changes are notified.

The platform handles Tab, Shift-Tab, arrow keys, editing and IME input. Register [keyboard shortcuts](shortcuts.md) separately. Focus requests do not move screen-reader accessibility focus. Keep accessible labels and visible focus indicators on interactive controls.

## Native extensions

Extensions can optionally forward focus requests to an internal native control. Without a forwarding hook, the host tries the extension's root view. UIKit extensions with nonstandard input responders report input ownership through the component's `iosInputFocusChanged` hook. The host detects ordinary descendant editors automatically.

Rebuild C extensions and native hosts together. The optional hooks preserve source compatibility, but independently built binaries may have different ABIs. See [native integration](native-integration.md) for host ownership and source packaging.

[Focus Lab](../examples/rust-focus-lab/README.md) exercises inputs, buttons, sliders, choices, disabled targets and conditional removal.
