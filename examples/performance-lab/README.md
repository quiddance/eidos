# Shared signal workload

One button updates a signal observed by 32 native labels arranged in eight rows. Reset writes zero to the same signal. Use a platform profiler to capture native control updates and layout while repeating these actions.

```sh
cargo run -p eidos-cli -- build examples/performance-lab/app.eidos --target macos --out /tmp/eidos-performance-lab
```

For separate runtime timing, see the [performance guide](../../benchmarks/README.md).
