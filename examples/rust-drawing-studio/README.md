# Retained drawing studio

The chart uses native retained drawing for bars, text, clipping, and rounded shapes. Drag across it to select a month. Previous and Next data point provide the same selection through native buttons and expose the result as native text.

Turn off Interactive chart to show a deterministic drawing workload. Choose 100, 1,000, or 10,000 groups; each group contains a rectangle, ellipse, cubic path, and text. Shift retained scene changes a transform and rebuilds the display list. Native painting reuses the copied list without a Rust callback.

```sh
cargo run -p eidos-cli -- build examples/rust-drawing-studio/Cargo.toml --target macos --out /tmp/eidos-drawing
python3 scripts/build.py macos /tmp/eidos-drawing
```

The logical view box is 800 × 600 and fits the canvas with centered Contain scaling. Pointer coordinates use that logical space. Drawn shapes are not individual accessibility elements; the surrounding native controls provide an accessible interaction path.
