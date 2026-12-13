# Split Lab

Drag the outer side-by-side divider and the inner vertical divider. Focus a divider to adjust it with the keyboard. Edit text in each pane, collapse a pane, and restore it to see that its document stays mounted. Narrow the window to see preferred minima shrink proportionally.

The [nested split](src/lib.rs) uses separate signals for the horizontal and vertical dividers. Reset divider restores the outer position to 40 percent.

See [Split panes](../../docs/editing.md#split-panes).

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-split-lab --target macos --out build/split-lab
python3 scripts/build.py macos build/split-lab
open build/split-lab/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
