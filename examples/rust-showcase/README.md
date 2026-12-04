# Native component gallery

Search the supported primitives or select Controls, Layout, or Reactive. Each card contains a working preview. The custom styling toggle updates shared colors, fonts, and borders. Conditional sections and keyed collections demonstrate mounting, cleanup, and stable row identity.

```sh
cargo run -p eidos-cli -- build examples/rust-showcase/Cargo.toml --target macos --out /tmp/eidos-gallery
python3 scripts/build.py macos /tmp/eidos-gallery
```

Filtering unmounts hidden cards and disposes their local preview state. Returning to a card creates a fresh preview.
