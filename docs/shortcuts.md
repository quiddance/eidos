# Keyboard shortcuts

Register a shortcut with `ui.shortcut(read, action)`. The reader returns a `Shortcut`; signals read there update the native registration. The action runs on the UI thread after native key handling.

```rust
use eidos::{Shortcut, ShortcutEditing, ShortcutKey, ShortcutModifiers};

ui.shortcut(|| Shortcut {
    key: ShortcutKey::Character('k'),
    modifiers: ShortcutModifiers::Primary,
    label: "Open search".into(),
    enabled: true,
    editing: ShortcutEditing::OutsideTextInput,
}, move || search.request_focus());
```

`Primary` means Command on Apple platforms and Control elsewhere. `PrimaryShift` adds Shift. Characters cover printable ASCII (U+0020 through U+007E), including space and punctuation, and require one of those modifiers. ASCII letters are normalized to lowercase. `Escape` requires `None`. Matching uses the keyboard layout's base logical character with Shift handled separately; it does not identify a physical key or scancode. Labels must contain 1 to 256 UTF-8 bytes without control characters or line/paragraph separators (C0, C1, U+2028, and U+2029).

A registration belongs to its current container and reactive scope. It is eligible only while keyboard focus belongs to that Eidos host. The closest ancestor of the focused control wins; within one container, earlier registrations win. Removing the container or disposing its scope retires its shortcuts. Root registrations do not handle keys from unrelated controls in an embedding window.

`OutsideTextInput` leaves shortcuts inactive in editors. Choose `AllowInTextInput` explicitly for commands such as search that should work while typing; a matching command can then take priority over ordinary editing. Composition and AltGr input remain protected. Custom native editors must report their editing and composition state; an unknown state blocks shortcuts even with this opt-in. System-reserved keys and native responder behavior still apply.

Native matching consumes the original event before the Rust action runs. The host and Rust both recheck availability and revision before delivery. If focus, composition, the descriptor, or its scope changes meanwhile, the action can be discarded; the consumed key cannot be replayed. Hosts allow up to 64 queued invocations and 1,024 live registrations.

Native control focus eligibility follows platform settings. A button may not accept keyboard focus under the current settings; an editor with explicit editing opt-in can provide an alternative command target.

These are host-scoped keyboard commands, not global hotkeys or a custom focus-traversal system. UIKit exposes eligible commands through its native keyboard-command mechanism. See [native integration](native-integration.md) when embedding Eidos in another application, and [Keyboard Lab](../examples/rust-keyboard-lab) for editable fields, reactive rebinding, and nested scopes.

On Windows, character shortcuts require Windows 10 version 1607 or later and an accurate application compatibility manifest. Unsupported or unreported versions leave those keys to native handling. Standard editor composition is protected through the platform input APIs; custom editors must supply their keyboard-state hook. This does not promise coverage of every third-party input method.
