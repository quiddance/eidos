# Virtual records explorer

Browse 1,000, 100,000, or 1,000,000 generated records using native controls. Rows have different text lengths; Expand / collapse adds more text and changes the measured row height. Filter to even records, reverse the order, jump to an index, or narrow the viewport to see wrapped text reflow. Edit Row text to update the content of visible and future rows. First and Last navigate to the ends of the current filtered order.

Only visible rows and a small overscan margin have native views. The source computes a record from its index without allocating the full dataset. Expansion and selection live outside row scopes, so they survive scrolling away and returning. The stable-key locator preserves the visible record through filtering and reversal when that record still exists.

```sh
cargo run -p eidos-cli -- build examples/rust-virtual-records/Cargo.toml --target macos --out /tmp/eidos-records
python3 scripts/build.py macos /tmp/eidos-records
```

Replace `macos` with another supported target. Jump uses the index in the current filtered order, starting at zero. Unmeasured rows use an estimated height until the native controls are created and measured.
