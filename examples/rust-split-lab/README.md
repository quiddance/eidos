# Split Lab

Drag the outer side-by-side divider and the inner vertical divider. Focus a divider to adjust it with the keyboard. Edit text in each pane, collapse a pane, and restore it to see that its document stays mounted. Narrow the window to see preferred minima shrink proportionally.

Build with `cargo run -p eidos-cli -- build examples/rust-split-lab/Cargo.toml --target macos --out build/split-lab`, then `python3 scripts/build.py macos build/split-lab`. Choose the matching target and build platform for iOS, iPadOS, Windows, Linux or Android.

See [editing, picker and split APIs](../../docs/editing.md).
