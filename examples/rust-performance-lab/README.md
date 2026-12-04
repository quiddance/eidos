# Native workload lab

On Windows, enter `100` or `1000`, then choose Apply row count. Other platforms also offer `10000` as a stress workload. Rows are actual native text controls inside a scroll area. Update one changes the first row's signal; Update all batches a write to every row. Reverse rows moves keyed controls without rebuilding them. The mount toggle removes and recreates their subscriptions and native controls.

This example does not virtualize rows. On Windows, each row creates a native container and text control, so 10000 rows would exceed the default per-process USER-handle budget. The Windows app rejects that count before creating any rows. It does not change operating-system quotas.

```sh
cargo run -p eidos-cli -- build examples/rust-performance-lab/Cargo.toml --target macos --out /tmp/eidos-workload
python3 scripts/build.py macos /tmp/eidos-workload
```

The displayed duration covers synchronous Rust state propagation and command queuing. It excludes native command application, layout after the event, drawing, and compositor presentation. Row-effect counts show how many row observers ran. These numbers are not FPS, frame latency, or a refresh-rate guarantee.

The command-line microbenchmarks provide repeated samples for typed state and layout. Use platform profilers to measure native rendering and presentation.
