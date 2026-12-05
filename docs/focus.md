# Native focus

Use an `Element` to request focus and observe native focus ownership. Application code does not need native view identifiers.

```rust
let field = ui.input("Name", name.clone());
let focused = field.focused();
ui.text(move || format!("Name focused: {}", focused.get()));
ui.button("Focus name", move || field.request_focus());
```

`request_focus()` queues a best-effort request after the current native updates and layout. The target must be attached, visible, enabled and able to accept focus in an already active or key host window. A request made before attachment or while the window is inactive may be discarded. Request focus from a user action or an appropriate active lifecycle callback after attachment. Native text controls may show the software keyboard when focused. The framework does not separately activate another window or retry automatically on attachment.

`focused()` returns a read-only `Memo<bool>`. It is true when the control or one of its internal editors owns native input focus or hardware-keyboard navigation focus. UIKit can have different owners for those two kinds of focus, so two elements may both report true. Native responder ownership is separate from application activation and can persist while a window is inactive.

## Lifetime and native behavior

Focus observation starts when first requested. Observers use ordinary reactive scopes. A surviving observer becomes false when its target is removed or the host closes; a memo created in a disposed scope must no longer be read, as with other scoped memos. Removed targets ignore later focus requests and stale native reports.

Focus changes can update signals or mount and remove views. Both native owners are published together, so observers do not see a partially updated pair. Only observed controls whose focus membership changes are notified.

This API does not add keyboard shortcuts or a custom traversal order. Existing Tab, Shift-Tab, arrow-key, text editing and IME behavior remains native. Focus requests do not move screen-reader accessibility focus. Keep accessible labels and visible focus indicators on interactive controls.

## Native extensions

Extensions can optionally forward focus requests to an internal native control. Without a forwarding hook, the host tries the extension's root view. UIKit extensions with nonstandard input responders report input ownership through the component's `iosInputFocusChanged` hook; ordinary descendant editors are detected by the host.

The optional forwarding hooks are source-compatible additions. Rebuild C extensions and native hosts together; this does not promise compatibility between independently built binary ABIs. See [native integration](native-integration.md) for host ownership and source packaging.

[Focus Lab](../examples/rust-focus-lab/README.md) exercises inputs, buttons, sliders, choices, disabled targets and conditional removal with the production focus API.
