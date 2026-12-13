# Eidos Layout

Resize the window and watch the right column take up the extra space. In [src/lib.rs](src/lib.rs), the left column asks for a width of 250 and the right uses `grow: 1`. The row leaves a gap of 16 between them. Change the gap or give both columns a grow factor and compare the result.

See [Layout](../../docs/layout.md) for sizing rules and [Layout Lab](../rust-layout-lab/README.md) for grids and overlays.

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-layout --target macos --out build/layout
python3 scripts/build.py macos build/layout
open build/layout/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
