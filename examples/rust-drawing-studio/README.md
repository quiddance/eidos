# Retained drawing studio

The chart uses native retained drawing for bars, text, clipping, and rounded shapes. Drag across it to select a month. Previous and Next data point provide the same selection through native buttons and expose the result as native text.

Turn off Interactive chart to show a deterministic drawing workload. Choose 100, 1,000, or 10,000 groups. Each group contains a rectangle, ellipse, cubic path, and text. Shift retained scene changes a transform and rebuilds the display list. Native painting reuses the copied list without a Rust callback.

The [scene function](src/lib.rs) builds the drawing for a given group count and phase. Change the phase to move the same shapes.

The logical view box is 800 × 600 and fits the canvas with centered Contain scaling. Pointer coordinates use that logical space. Drawn shapes are not individual accessibility elements. The surrounding native controls provide an accessible interaction path.

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-drawing-studio --target macos --out build/drawing-studio
python3 scripts/build.py macos build/drawing-studio
open build/drawing-studio/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
