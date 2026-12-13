# Native performance measurements: 2026-12-04

The release builds compare Eidos with separate native implementations at revision `d486831ef64be4ee0b4f26f5da8cae4126b93271`. Every capture used a clean working tree. The [full tables](comparison.md), [aggregate](comparison.json), and [eight raw reports](raw/) contain 198 measurement streams, 90 matched native comparisons, and 39,600 recorded samples.

Each workload has 20 warm-up operations and 200 recorded samples. Percentiles use nearest rank. Durations measure elapsed UI-thread work, including scheduling delays. They do not measure presented frames or CPU utilization.

The Windows runs in this report used Win32. For WinUI 3, use the [Windows surface measurements](../2026-12-13-winui/).

## Variable-height lists

Rows contain wrapped text and get their height from native measurement. No per-item height is supplied. Each scroll advances 80 logical points. Jumps alternate between a quarter and three quarters of the way through the list. Expansion changes the text in the first visible row. Resizing switches the width between 240 and 360 points.

Each cell below shows **Eidos / native p95 milliseconds** for one million records.

| Environment | Forward | Jump | Expand | Resize | Maximum managed views |
| --- | ---: | ---: | ---: | ---: | ---: |
| macOS, physical host | 0.288 / 0.303 | 1.320 / 1.055 | 0.106 / 0.066 | 0.327 / 0.146 | 52 |
| iPhone simulator | 0.444 / 0.207 | 1.397 / 0.448 | 0.273 / 0.118 | 0.345 / 0.128 | 52 |
| iPad simulator | 0.325 / 0.210 | 0.741 / 0.444 | 0.126 / 0.114 | 0.254 / 0.121 | 52 |
| Android emulator | 0.213 / 0.160 | 1.504 / 0.574 | 0.217 / 0.090 | 0.404 / 0.319 | 52 |
| Linux ARM64 VM | 0.235 / 0.189 | 1.349 / 0.327 | 0.195 / 0.169 | 0.128 / 0.073 | 53 |
| Windows ARM64 VM, x64 emulation | 2.160 / 1.737 | 7.877 / 7.862 | 1.105 / 1.246 | 2.264 / 3.375 | 50 |

![Million-record list p95 comparison](charts/list-p95.svg)

[PNG chart](charts/list-p95.png)

Virtualization keeps the native view count bounded as the dataset grows from 1,000 to one million records. Counts include row holders, padded columns, labels, and the viewport. Linux and Windows also count the managed root. Toolkit-owned scroll documents, scroll chrome, and outer application windows are excluded. These counts do not measure process memory.

At one million records, Windows jumps are close to the native baseline. The 1,000-record Windows jump case reaches 9.36 ms p95 versus 6.41 ms native, exceeding an 8.33 ms work budget before painting. Linux jumps still spend about 1.02 ms more than native at one million records. The largest Linux jump ratio across dataset sizes is 5.67 times native. iPhone and Android also retain extra tail latency. The full tables include these cases and their p50, p95, p99, and maximum durations.

## Retained drawing

Each group contains a rectangle, ellipse, cubic path, and text. At 10,000 groups, the scene has 40,000 primitives and 70,005 display-list commands. The view box and offscreen bitmap are 800 by 600.

| Environment | Eidos replay p95 ms | Native replay p95 ms | Eidos/native | Retained-list update p95 ms |
| --- | ---: | ---: | ---: | ---: |
| macOS | 131.599 | 142.323 | 0.92x | 2.647 |
| iPhone simulator | 113.576 | 122.455 | 0.93x | 2.688 |
| iPad simulator | 150.052 | 152.092 | 0.99x | 2.758 |
| Android emulator | 48.420 | 52.485 | 0.92x | 4.399 |
| Linux VM | 94.187 | 93.976 | 1.00x | 2.408 |
| Windows VM, x64 emulation | 142.315 | 116.040 | 1.23x | 8.912 |

![Drawing replay p95 comparison](charts/drawing-p95.svg)

[PNG chart](charts/drawing-p95.png)

Windows retains a 23% replay gap at the largest scene. Every environment exceeds 16.67 ms for that scene, including the native baselines. A retained display list avoids Rust callbacks during painting, but replaying thousands of primitives still has a substantial raster cost. Update and replay are timed separately. Compare their percentiles separately.

All three drawing sizes have exact bitmap parity. Apple and Android record the comparison in their raw reports. [Linux](environment/linux-bitmap-parity.jsonl) and [Windows](environment/windows-bitmap-parity.jsonl) have separate pixel records. Windows uses the same opaque white backing for both renderers.

## Comparing with the earlier capture

The following Eidos p95 values use the same operation timing scope in both captures. Values are **earlier to current milliseconds**, at one million records.

| Environment | Forward | Jump | Expand | Resize |
| --- | ---: | ---: | ---: | ---: |
| Linux | 1.269 to 0.235 | 7.053 to 1.349 | 2.194 to 0.195 | 10.330 to 0.128 |
| Windows | 5.254 to 2.160 | 22.673 to 7.877 | 2.976 to 1.105 | 9.930 to 2.264 |
| Android | 0.380 to 0.213 | 1.863 to 1.504 | 0.164 to 0.217 | 0.481 to 0.404 |

Android expansion has a higher p95 in this capture. The raw samples preserve that result alongside the improvements. The Linux native fixture also uses a more efficient direct allocation container, so its current baseline is lower than in the earlier capture.

Apple results are not directly comparable with the [earlier capture](../2026-12-04/). The current sampler drains an autorelease pool inside each timed operation and uses a separate pool for each workload's object lifetime. The earlier sampler allowed temporary native objects to accumulate across the suite. Both Apple implementations now include the same cleanup cost.

## Scope and environment

The native fixtures call AppKit/CoreGraphics, UIKit/CoreGraphics, GTK/Cairo, Win32/GDI+, and Android Views/Canvas directly. They use independent list implementations and direct drawing calls. They are not SwiftUI, WinUI 3, or Jetpack Compose comparisons.

List geometry uses font size 14, padding 4, zero gap, and two overscan rows. The viewport is 360 by 480 logical points. The Windows scrollbar leaves a 343-point client width. Apple and Android list roots are detached during timing. Raw metadata records this scope, toolkit versions, compiler versions, and source revision.

The host is an Apple M5 Max with 18 CPU cores and 128 GiB RAM, on AC power. Linux has 10 virtual CPUs and about 30.3 GiB RAM. Windows has 8 virtual CPUs and about 32 GiB RAM. Windows runs x64 binaries under ARM64 emulation. The iPhone 17 Pro and iPad Pro 11-inch (M5) use iOS 26.5 simulators. Android uses an ARM64 Android 16 emulator with 4 virtual CPUs and about 3.83 GiB RAM. Its build uses Temurin 21.0.13, NDK 30.0.16248370, and build-tools 36.0.0.

See the [host](environment/physical-host.json), [Linux](environment/linux-hardware.json), [Windows](environment/windows-hardware.json), and [Android](environment/android-device.txt) records, plus the [Android toolchain](environment/android-toolchain.json). Source audits cover [Apple/Android generated projects](environment/apple-android-generated-sources.json), [Linux generated projects](environment/linux-generated-sources.json), and the [Windows source copy](environment/windows-source-provenance.json).

Frame presentation, input-to-display latency, dropped frames, CPU utilization, RSS, power consumption, and physical mobile-device behavior are outside these captures. Thermal status was not recorded. A low list-update duration alone does not establish a 120 Hz frame-rate guarantee.

## Reproduce the report

Use the [native comparison commands](../../README.md#native-comparisons) to capture a new run. Run the following command from the repository root to regenerate these tables.

```sh
python3 benchmarks/aggregate.py \
  macos=benchmarks/results/2026-12-04-optimized/raw/macos.json \
  ios=benchmarks/results/2026-12-04-optimized/raw/ios.json \
  ipados=benchmarks/results/2026-12-04-optimized/raw/ipados.json \
  android=benchmarks/results/2026-12-04-optimized/raw/android.json \
  linux=benchmarks/results/2026-12-04-optimized/raw/linux-native.json \
  linux=benchmarks/results/2026-12-04-optimized/raw/linux-eidos.json \
  windows=benchmarks/results/2026-12-04-optimized/raw/windows-native.json \
  windows=benchmarks/results/2026-12-04-optimized/raw/windows-eidos.json \
  --output benchmarks/results/2026-12-04-optimized/comparison.json \
  --markdown benchmarks/results/2026-12-04-optimized/comparison.md
```

Install Matplotlib to export the charts.

```sh
python3 benchmarks/plot.py benchmarks/results/2026-12-04-optimized/comparison.json \
  --out benchmarks/results/2026-12-04-optimized/charts
```

The [chart metadata](charts/chart-metadata.json) lists every included workload. No requested cases are omitted.
