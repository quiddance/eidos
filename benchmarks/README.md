# Framework performance

Run the release-mode microbenchmarks with:

```sh
cargo run -p eidos-cli -- bench --suite reactivity --output json
cargo run -p eidos-cli -- bench --suite layout --output json
```

Both suites run deterministic workloads at sizes 100, 1,000, and 10,000. Each workload has 20 warm-up samples followed by 200 recorded samples.

The reactivity suite changes one signal among independent signal/effect pairs. Each sample times 100 typed integer updates. Its percentiles describe the average duration per operation within each batch. They are not percentiles of individual update latency.

The layout suite alternates the viewport width of a Taffy tree with fixed-size leaves. It records one Taffy calculation and changed-frame bridge operation per sample. This workload excludes native measurement and control placement.

Each JSON report contains workload parameters, raw sample durations in nanoseconds, mean and percentile summaries, the OS and architecture, compiler information, and Git revision metadata. The report marks frame presentation and native baselines as unverified. These measurements exclude native drawing, compositor presentation, input latency, and dropped frames; they cannot establish a refresh-rate guarantee.

Measure native presentation with the platform profiler while running a generated app. The [native performance lab](../examples/rust-performance-lab) lets you create 100, 1,000, or 10,000 native rows, update one or all of them, reorder them, and mount or remove the collection. Windows limits this unvirtualized workload to 1,000 rows because each row consumes native window handles. Its displayed timings cover Rust propagation and command queuing; native application of those commands and frame presentation happen afterward. Keep the same hardware, display refresh rate, build configuration, and workload when comparing results.
