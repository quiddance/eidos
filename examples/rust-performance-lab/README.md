# Native workload lab

Choose a row count and select Apply row count. Each row mounts a native text control in a scroll area. Update one changes the first row. Update all writes to every row in a batch. Reverse rows moves the existing controls. Turn mounting off and on to recreate the controls and their subscriptions.

The [count validator](src/lib.rs) accepts 100 or 1,000 rows on Windows. Other targets also accept 10,000. For lists that mount only the visible rows and a small margin, see [Virtual Records](../rust-virtual-records/README.md).

The displayed duration covers synchronous Rust state propagation and command queuing. It excludes native command application, layout after the event, drawing, and compositor presentation. Row-effect counts show how many row observers ran.

The [command-line microbenchmarks](../../benchmarks/README.md) provide repeated samples for typed state and layout. Use platform profilers to measure native rendering and presentation.

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-performance-lab --target macos --out build/performance-lab
python3 scripts/build.py macos build/performance-lab
open build/performance-lab/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
