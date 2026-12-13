# Native component gallery

Search the supported primitives or select Controls, Layout, or Reactive. Each card contains a working preview. The custom styling toggle updates shared colors, fonts, and borders. Conditional sections and keyed collections demonstrate mounting, cleanup, and stable row identity.

To add a card, follow an existing entry in `previews` and its corresponding branch in `preview` in [src/lib.rs](src/lib.rs).

Filtering unmounts hidden cards and disposes their local preview state. Returning to a card creates a fresh preview.

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-showcase --target macos --out build/showcase
python3 scripts/build.py macos build/showcase
open build/showcase/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
