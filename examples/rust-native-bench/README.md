# Native comparison fixture

Use the [native harnesses](../../benchmarks/README.md) to compare list layout and drawing with native implementations. The [Rust fixture](src/lib.rs) also supplies wrapping text for window resize tests.

## Run the macOS comparison

Run these commands from the repository root after [setting up macOS](../../docs/platforms.md#macos).

```sh
cargo run -p eidos-cli -- build examples/rust-native-bench --target macos --out build/native-bench
python3 benchmarks/native/apple/run.py build/native-bench build/macos-comparison.json
```

## Configure a workload

Call `eidos_bench_config(kind, count)` on the thread that will create the app, before construction. The function returns 1 on success or 0 for an invalid kind or count.

| Kind | Workload | Accepted count |
| --- | --- | --- |
| 0 | Variable-height virtual list | 1 to 1,000,000 records |
| 1 | Retained drawing | 1 to 1,000,000 groups |
| 2 | Scroll area with wrapping labels | 1 to 10,000 labels |

Use `eidos_bench_action(op, value)` to change a live list or drawing. The multiline workload has a fixed label count. Resize its window to change the wrapping.

| Operation | Value |
| --- | --- |
| 0 | Record or drawing-group count |
| 1 | Visible record index to scroll to |
| 2 | Record index whose expanded state is toggled |
| 3 | List width, 240 or 360 logical points |
| 4 | Drawing phase. Translation is phase modulo 2 |
| 5 | Empty drawing at 1. Restore the scene at 0 |

After each action, apply updates and layout until the bridge is quiet. The list viewport is 360 × 480, with font size 14, padding 4, zero gap, and two overscan rows. Drawing uses an 800 × 600 view box. The fixture contains no timing labels or extra controls that would change those workloads.

Native reports distinguish update/layout work from bitmap replay and actual frame presentation. CPU or offscreen measurements do not establish a refresh-rate guarantee.
