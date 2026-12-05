# Keyboard Lab

Keyboard Lab registers real scoped native shortcuts. Focus the root target and press Primary+K, then focus the nested target and use the same chord: only the nearest scope's counter changes. Primary means Command on Apple platforms and Control elsewhere.

Primary+comma increments a separate punctuation-command counter and explicitly allows text input.

The toggles enable the root command, change its key to L, and allow commands while typing. Editing is excluded by default; composition remains protected when editing is allowed. The editing toggle applies to both root and nested commands, including Escape dismissal. Native focus eligibility follows platform settings; if buttons cannot receive keyboard focus, enable the editing toggle and focus the nested editor to try Escape. Showing it again creates a new registration.

Generate the app with `cargo run -p eidos-cli -- build examples/rust-keyboard-lab/Cargo.toml --target macos --out build/keyboard-lab/macos`, then build it with `python3 scripts/build.py macos build/keyboard-lab/macos`. Use the matching target and build route from [platform setup](../../docs/platforms.md) for other platforms. Mobile keyboard commands require a hardware keyboard.

See [keyboard shortcuts](../../docs/shortcuts.md) for supported keys, scope rules, and delivery behavior.
