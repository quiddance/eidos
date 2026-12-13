# Native appearance

Customize native text, buttons, inputs, toggles, rows, and a scroll area with shared style properties. Toggle Custom theme to apply or remove colors, fonts, borders, rounded corners, and opacity. The input and checkbox retain their state while styles change. Enable preview button controls whether its action can run.

In [src/lib.rs](src/lib.rs), `paint` returns a closure that reads the theme signal whenever Eidos evaluates the style.

The preview button also uses Android elevation and a macOS bezel style. Those prefixed capabilities apply only on their named platform. Common properties such as `font_size` and `background` stay unprefixed.

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-appearance --target macos --out build/appearance
python3 scripts/build.py macos build/appearance
open build/appearance/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
