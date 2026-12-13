# Keyboard Lab

Focus the root target and press Primary+K, then focus the nested target and use the same chord. Only the nearest scope's counter changes. Primary means Command on Apple platforms and Control elsewhere.

Primary+comma increments a separate punctuation-command counter and explicitly allows text input.

The toggles enable the root command, change its key to L, and allow commands while typing. Editing is excluded by default. Composition remains protected when editing is allowed. The editing toggle applies to both root and nested commands, including Escape dismissal. Native focus eligibility follows platform settings. If buttons cannot receive keyboard focus, enable the editing toggle and focus the nested editor to try Escape. Showing it again creates a new registration.

The [shortcut registrations](src/lib.rs) read their key and editing policy from signals. Try changing the root binding to L while the nested command still uses K.

See [keyboard shortcuts](../../docs/shortcuts.md) for supported keys, scope rules, and delivery behavior.

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-keyboard-lab --target macos --out build/keyboard-lab
python3 scripts/build.py macos build/keyboard-lab
open build/keyboard-lab/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
