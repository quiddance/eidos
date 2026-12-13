# Virtual records explorer

Browse 1,000, 100,000, or 1,000,000 generated records using native controls. Rows have different text lengths. Expand / collapse adds more text and changes the measured row height. Filter to even records, reverse the order, jump to an index, or narrow the viewport to see wrapped text reflow. Edit Row text to update the content of visible and future rows. First and Last navigate to the ends of the current filtered order.

Only visible rows and a small overscan margin have native views. The source computes a record from its index without allocating the full dataset. Expansion and selection live outside row scopes, so they survive scrolling away and returning. The stable-key locator preserves the visible record through filtering and reversal when that record still exists.

The [record_id function](src/lib.rs) maps a position in the filtered list back to a stable record ID. Expand a row, reverse the order and find the same record again.

Jump uses the index in the current filtered order, starting at zero. Unmeasured rows use an estimated height until the native controls are created and measured.

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-virtual-records --target macos --out build/virtual-records
python3 scripts/build.py macos build/virtual-records
open build/virtual-records/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
