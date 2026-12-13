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

## Main content and embedded surfaces

The [six-platform surface measurements](results/2026-12-13-surfaces/) cover sparse text updates, opacity animation, resizing, keyed reordering, nested springs, mounting and removal, canvas dragging and multiline text. The [surface drivers](surfaces/) include a native resize reference for each toolkit.

The [paired WinUI runs](results/2026-12-13-winui/) compare both Windows builds on the same VM. They include separate timings for native text measurement and XAML layout.

## Native list and drawing comparisons

See the [latest six-platform measurements](results/2026-12-04-followup/) for raw samples, native-baseline ratios, charts, hardware details, and workload limits. The [preceding capture](results/2026-12-04-optimized/) and [first capture](results/2026-12-04/) remain available with their original measurement scopes.

The [native fixture](../examples/rust-native-bench) uses the production virtual-list and retained-canvas APIs. Independent platform fixtures use the same text, viewport dimensions, drawing primitives, and operation sequences. List cases cover 1,000, 100,000, and 1,000,000 variable-height records. Drawing cases contain 100, 1,000, or 10,000 groups.

List durations cover updating visible native views and measuring/layout. Drawing reports separate retained-list updates from offscreen bitmap replay. The runners time UI-thread work with a monotonic clock, including scheduling delays; they do not measure CPU utilization or compositor presentation. Reports include mounted rows, managed native view counts, and bitmap comparison metrics. View-count fields state whether they include toolkit-owned scroll documents and other helper views. The independent baseline calls platform drawing APIs directly.

Apple samples include draining an autorelease pool for each timed operation. A separate pool bounds each workload's native object lifetime. This matches normal event cleanup and prevents temporary objects from accumulating across the whole suite.

The Linux and Windows runners reject generated backends or ABI headers that differ from the current repository. Regenerate the project in a fresh output directory with a CLI built from that repository before comparing it. This keeps a report's source revision tied to the code being measured.

On macOS, prepare the fixture and run both implementations:

```sh
cargo run -p eidos-cli -- build examples/rust-native-bench/Cargo.toml --target macos --out /tmp/eidos-native-bench
python3 benchmarks/native/apple/run.py /tmp/eidos-native-bench /tmp/macos-comparison.json
```

For an iOS or iPadOS simulator, prepare and build the fixture for that target, then pass its simulator identifier with `--udid` to the Apple runner. The runner restores the normal application after the comparison.

On a Linux desktop with GTK 4 development packages:

```sh
cargo run -p eidos-cli -- build examples/rust-native-bench/Cargo.toml --target linux --out /tmp/eidos-native-bench
python3 scripts/build.py linux /tmp/eidos-native-bench
python3 benchmarks/native/linux/run.py > /tmp/linux-native.json
python3 benchmarks/native/linux/run-eidos.py /tmp/eidos-native-bench > /tmp/linux-eidos.json
```

On Windows, use a Visual Studio Developer PowerShell with Rust and Python available:

```powershell
cargo run -p eidos-cli -- build examples/rust-native-bench/Cargo.toml --target windows --out C:/eidos-native-bench
python scripts/build.py windows C:/eidos-native-bench
./benchmarks/native/windows/run.ps1 -Output C:/windows-native.json
./benchmarks/native/windows/run.ps1 -Source C:/eidos-native-bench -Output C:/windows-eidos.json
```

For Android, set up the SDK and NDK as described in the [platform guide](../docs/platforms.md). Replace `DEVICE_SERIAL` with the identifier from `adb devices`:

```sh
cargo run -p eidos-cli -- build examples/rust-native-bench/Cargo.toml --target android --out /tmp/eidos-native-bench
python3 scripts/build.py android /tmp/eidos-native-bench
python3 benchmarks/native/android/run.py /tmp/eidos-native-bench DEVICE_SERIAL /tmp/android-comparison.json
```

The Android runner installs the comparison app, collects its report, and restores the normal fixture APK. Keep the device available until it finishes.

Combine reports into raw JSON and a compact table:

```sh
python3 benchmarks/aggregate.py \
  macos=/tmp/macos-comparison.json \
  linux=/tmp/linux-native.json linux=/tmp/linux-eidos.json \
  --output /tmp/eidos-comparison.json --markdown /tmp/eidos-comparison.md
```

Input labels are explicit: `macos`, `ios`, `ipados`, `windows`, `linux`, or `android`. The aggregator accepts individual reports and paired `{baseline, eidos}` reports. It preserves raw samples and case metadata, calculates nearest-rank p50/p95/p99, and compares only matching workload dimensions and environment metadata. Missing or different device/build environments produce summaries without a ratio. A ratio above 1 means Eidos took longer than the native baseline for that measurement.

The [desktop list follow-up](results/2026-12-04-lists/) contains newer Linux and Windows measurements and the rejected GTK label-reuse diagnostic. The [six-platform capture](results/2026-12-04-followup/) remains the latest comprehensive comparison.

## Visible macOS pacing

The [built-in ProMotion display report](results/2026-12-04-promotion/) separates display-link callback cadence, elapsed update and draw work, and a separate own-window composition capture. It records target-completion overruns and composition gaps without treating them as physical presentation measurements.

On a Mac with a built-in display advertising 120 Hz, run the primary test and the optional capture separately, keeping the benchmark window visible:

```sh
python3 benchmarks/native/apple/visible.py build/promotion-primary --warmup 120 --samples 600
python3 benchmarks/native/apple/visible.py build/promotion-composition --warmup 120 --samples 600 --capture-composition
```

Use new output directories. The second command captures only the harness's own window and stores timestamp metadata, not images or audio. See the report for workload scope, raw data, and summary reproduction.

## Multiline window resizing on macOS

On macOS 14 or later, keep the benchmark window visible while it resizes from 640 to 800 points and back in four-point steps.

```sh
python3 benchmarks/native/apple/resize.py build/resize-check --labels 60 --samples 240
```

The benchmark mounts all labels in a scroll view. It runs four trials in one process, with measurement reuse disabled for the first and last trials and enabled for the middle two. Each trial skips 40 warmup updates. The harness checks that every native view has the same frame at each width in both modes.

Choose a fresh output directory for each run. `raw.json` records individual updates and `summary.json` groups them by mode. Compare `measurements` and `hits` to see how often AppKit measured a label or reused a result. `totalMs` covers the window resize, Eidos layout and AppKit layout. `intervalMs` measures the time between display-link callbacks. Neither measures physical frame presentation.
