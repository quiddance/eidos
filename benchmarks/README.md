# Measure Eidos performance

Choose the benchmark that matches the question you need to answer.

| Question | Where to start |
| --- | --- |
| How much work does an update take in a real window or an embedded view? | [Native surface suite](surfaces/README.md) |
| How much time does Rust spend on state and layout? | [Microbenchmarks](#rust-microbenchmarks) |
| How do scrolling and drawing compare with platform code? | [Virtual lists and drawing](#native-comparisons) |
| How regularly does a Mac deliver frames? | [Display callbacks and window composition](#visible-macos-pacing) |
| Does reusing text measurements help during live resizing? | [AppKit resize test](#multiline-window-resizing-on-macos) |

Run commands from the repository root. Use release builds and keep the hardware, display settings and workload fixed for each comparison.

## Rust microbenchmarks

```sh
cargo run -p eidos-cli -- bench --suite reactivity --output json
cargo run -p eidos-cli -- bench --suite layout --output json
```

Both suites run deterministic workloads at sizes 100, 1,000, and 10,000. Each workload has 20 warm-up samples followed by 200 recorded samples.

The reactivity suite changes one signal among independent signal/effect pairs. Each sample times 100 typed integer updates. Each percentile describes the distribution of batch averages. A slow individual update can disappear in that average.

The layout suite alternates the viewport width of a Taffy tree with fixed-size leaves. It records one Taffy calculation and changed-frame bridge operation per sample. This workload excludes native measurement and control placement.

Each JSON report contains workload parameters, raw sample durations in nanoseconds, mean and percentile summaries, the OS and architecture, compiler information, and Git revision metadata. The timers stop before native drawing and presentation. Use a platform profiler to investigate input latency or dropped frames.

For an interactive test, the [native performance lab](../examples/rust-performance-lab) lets you create 100, 1,000, or 10,000 native rows, update one or all of them, reorder them, and mount or remove the collection. The example caps Windows at 1,000 rows. Its timer stops after Rust propagates changes and queues commands. The native host applies them afterward.

## Native GPU canvas

The [macOS Folio benchmark](results/2026-12-25-folio/) measures a native
document renderer on a detached Metal layer. It includes display scale changes,
resizing and input dispatch on two board sizes.

## Main content and embedded surfaces

The [six-platform surface measurements](results/2026-12-13-surfaces/) cover sparse text updates, opacity animation, resizing, keyed reordering, nested springs, mounting and removal, canvas dragging and multiline text. The [surface drivers](surfaces/) include a native resize reference for each toolkit.

The [paired WinUI runs](results/2026-12-13-winui/) compare both Windows builds on the same VM. They include separate timings for native text measurement and XAML layout.

## Native comparisons

The [six-platform list and drawing report](results/2026-12-04-followup/) includes raw samples, ratios, charts and hardware details. The [desktop follow-up](results/2026-12-04-lists/) examines Windows list jumps and GTK label reuse. See the [earlier run](results/2026-12-04-optimized/) and [first run](results/2026-12-04/) for differences in timing scope.

The December 4 Windows measurements used Win32 and GDI+. For current Windows apps, start with the [WinUI 3 suite](surfaces/README.md).

The [native fixture](../examples/rust-native-bench) uses the production virtual-list and retained-canvas APIs. Independent platform fixtures use the same text, viewport dimensions, drawing primitives, and operation sequences. List cases cover 1,000, 100,000, and 1,000,000 variable-height records. Drawing cases contain 100, 1,000, or 10,000 groups.

List timings include changes to visible views, measurement and layout. Drawing reports separate retained-list updates from offscreen bitmap replay. The runners time UI-thread work with a monotonic clock, including scheduling delays. CPU utilization and display presentation fall outside this interval. Reports include mounted rows, managed native view counts, and bitmap comparison metrics. View-count fields state whether they include toolkit-owned scroll documents and other helper views. The independent baseline calls platform drawing APIs directly.

Apple samples include draining an autorelease pool for each timed operation. A separate pool bounds each workload's native object lifetime. This matches normal event cleanup and prevents temporary objects from accumulating across the whole suite.

The Linux and historical Windows runners check the generated host and ABI header against the checkout. If either file differs, rebuild the CLI from that checkout and generate a fresh project.

### macOS, iPhone and iPad

```sh
cargo run -p eidos-cli -- build examples/rust-native-bench/Cargo.toml --target macos --out /tmp/eidos-native-bench
python3 benchmarks/native/apple/run.py /tmp/eidos-native-bench /tmp/macos-comparison.json
```

For an iOS or iPadOS simulator, prepare and build the fixture for that target, then pass its simulator identifier with `--udid` to the Apple runner. The runner restores the normal application after the comparison.

### Linux

Use a graphical session with the GTK 4 development packages installed.

```sh
cargo run -p eidos-cli -- build examples/rust-native-bench/Cargo.toml --target linux --out /tmp/eidos-native-bench
python3 scripts/build.py linux /tmp/eidos-native-bench
python3 benchmarks/native/linux/run.py > /tmp/linux-native.json
python3 benchmarks/native/linux/run-eidos.py /tmp/eidos-native-bench > /tmp/linux-eidos.json
```

### Reproduce a historical Windows run

Open a Visual Studio Developer PowerShell in a checkout of the exact revision named in the report. The PowerShell runner depends on the old Win32 host.

```powershell
cargo run -p eidos-cli -- build examples/rust-native-bench/Cargo.toml --target windows --out C:/eidos-native-bench
python scripts/build.py windows C:/eidos-native-bench
./benchmarks/native/windows/run.ps1 -Output C:/windows-native.json
./benchmarks/native/windows/run.ps1 -Source C:/eidos-native-bench -Output C:/windows-eidos.json
```

### Android

Follow the [SDK and NDK setup](../docs/platforms.md#android). Replace `DEVICE_SERIAL` with the identifier from `adb devices`.

```sh
cargo run -p eidos-cli -- build examples/rust-native-bench/Cargo.toml --target android --out /tmp/eidos-native-bench
python3 scripts/build.py android /tmp/eidos-native-bench
python3 benchmarks/native/android/run.py /tmp/eidos-native-bench DEVICE_SERIAL /tmp/android-comparison.json
```

The Android runner installs the comparison app, collects its report, and restores the normal fixture APK. Keep the device available until it finishes.

### Compare matching reports

```sh
python3 benchmarks/aggregate.py \
  macos=/tmp/macos-comparison.json \
  linux=/tmp/linux-native.json linux=/tmp/linux-eidos.json \
  --output /tmp/eidos-comparison.json --markdown /tmp/eidos-comparison.md
```

Choose from `macos`, `ios`, `ipados`, `windows`, `linux`, or `android`. The aggregator accepts individual reports and paired `{baseline, eidos}` reports. It preserves raw samples and case metadata, calculates nearest-rank p50/p95/p99, and compares only matching workload dimensions and environment metadata. Missing or different device/build environments produce summaries without a ratio. A ratio above 1 means Eidos took longer than the native baseline for that measurement.

## Visible macOS pacing

The [ProMotion report](results/2026-12-04-promotion/) records when display callbacks arrived, how long updates and drawing took, and when the benchmark window appeared in a composition capture. These timestamps can reveal missed deadlines. They cannot tell you exactly when a pixel changed on the panel.

On a Mac with a built-in display advertising 120 Hz, run the primary test and the optional capture separately, keeping the benchmark window visible.

```sh
python3 benchmarks/native/apple/visible.py build/promotion-primary --warmup 120 --samples 600
python3 benchmarks/native/apple/visible.py build/promotion-composition --warmup 120 --samples 600 --capture-composition
```

Use new output directories. The second command captures only the harness's own window and stores timestamps. It saves no images or audio. See the report for workload scope, raw data, and summary reproduction.

## Multiline window resizing on macOS

On macOS 14 or later, keep the benchmark window visible while it resizes from 640 to 800 points and back in four-point steps.

```sh
python3 benchmarks/native/apple/resize.py build/resize-check --labels 60 --samples 240
```

The benchmark mounts all labels in a scroll view. It runs four trials in one process, with measurement reuse disabled for the first and last trials and enabled for the middle two. Each trial skips 40 warmup updates. The harness checks that every native view has the same frame at each width in both modes.

Choose a fresh output directory for each run. `raw.json` records individual updates and `summary.json` groups them by mode. Compare `measurements` and `hits` to see how often AppKit measured a label or reused a result. `totalMs` covers the window resize, Eidos layout and AppKit layout. `intervalMs` measures the time between display-link callbacks. Physical presentation happens outside both measurements.
