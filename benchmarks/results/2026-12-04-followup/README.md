# Native performance follow-up: 2026-12-04

These runs compare Eidos with separate native implementations built from a clean checkout of `a6f499f112dbacf80b304d58e8b547dde8a5e671`. The [full tables](comparison.md), [aggregate](comparison.json), and [eight raw reports](raw/) contain all 198 measurement streams, 90 matched comparisons, and 39,600 samples. Each workload has 20 warm-up operations and 200 recorded samples. Percentiles use nearest rank.

Durations measure elapsed UI-thread work, including scheduling delays. List updates, retained-list replacement, and offscreen bitmap replay are separate measurements. Compare their percentiles separately.

The Windows runs in this report used Win32. For WinUI 3, use the [Windows surface measurements](../2026-12-13-winui/).

## Variable-height lists

Rows use native wrapped-text measurement, without a supplied item height. Each scroll advances 80 logical points. Jumps alternate between a quarter and three quarters of the way through the list. Expansion changes the text in the first visible row. Resizing switches the width between 240 and 360 points.

Each cell shows **Eidos / native p95 milliseconds** for one million records.

| Environment | Forward | Jump | Expand | Resize | Maximum managed views |
| --- | ---: | ---: | ---: | ---: | ---: |
| macOS, physical host | 0.282 / 0.291 | 1.346 / 1.014 | 0.110 / 0.064 | 0.294 / 0.145 | 52 |
| iPhone simulator | 0.337 / 0.208 | 0.742 / 0.458 | 0.122 / 0.118 | 0.225 / 0.123 | 52 |
| iPad simulator | 0.545 / 0.332 | 1.541 / 0.740 | 0.206 / 0.190 | 0.387 / 0.197 | 52 |
| Android emulator | 0.627 / 0.524 | 4.091 / 2.386 | 0.446 / 0.266 | 1.075 / 1.204 | 52 |
| Linux ARM64 VM | 0.265 / 0.211 | 1.614 / 0.328 | 0.223 / 0.170 | 0.137 / 0.074 | 53 |
| Windows ARM64 VM, x64 emulation | 2.092 / 1.911 | 9.610 / 6.425 | 1.476 / 1.410 | 2.183 / 3.091 | 50 |

![Million-record list p95](charts/list-p95.svg)

[PNG chart](charts/list-p95.png)

View counts stay bounded from 1,000 to one million records. They include row holders, padded columns, labels, and the viewport. Linux and Windows also include the managed root. Toolkit-owned scroll documents and chrome, outer windows, and application roots outside that scope are excluded. These counts do not measure process memory.

Windows jumps exceeded 8.33 ms. They took 8.814 ms p95 at 1,000 records and 9.610 ms at one million, before painting. Linux million-record jumps take 1.614 ms versus 0.328 ms native. The remaining gaps are visible in the complete tables, including p99 and maximum durations.

## Retained drawing

Each group contains a rectangle, ellipse, cubic path, and text. The largest scene contains 40,000 primitives and 70,005 display-list commands in an 800 by 600 view box and offscreen bitmap.

| Environment | Eidos replay p95 ms | Native replay p95 ms | Eidos/native | Retained-list update p95 ms |
| --- | ---: | ---: | ---: | ---: |
| macOS, physical host | 138.399 | 138.327 | 1.00x | 3.456 |
| iPhone simulator | 142.179 | 128.797 | 1.10x | 2.501 |
| iPad simulator | 242.592 | 273.506 | 0.89x | 6.127 |
| Android emulator | 96.826 | 97.123 | 1.00x | 6.981 |
| Linux ARM64 VM | 102.342 | 94.618 | 1.08x | 2.574 |
| Windows ARM64 VM, x64 emulation | 126.593 | 121.048 | 1.05x | 9.884 |

![Drawing replay p95](charts/drawing-p95.svg)

[PNG chart](charts/drawing-p95.png)

Windows has a 4.6% replay gap at 10,000 groups in this capture, down from 23% in the preceding capture. Linux and iPhone retain replay gaps of about 8% and 10%. The gap persists for smaller scenes. Linux at 1,000 groups takes 15.231 ms versus 9.628 ms native, and Windows at 100 groups takes 1.882 ms versus 1.437 ms. Every environment, including the native implementations, exceeds 16.67 ms for the largest scene. Retaining commands avoids Rust callbacks during painting. It does not remove rasterization cost.

All three drawing sizes have exact bitmap parity. Apple and Android record pixel comparisons in their raw reports. [Linux](environment/linux-bitmap-parity.jsonl) and [Windows](environment/windows-bitmap-parity.jsonl) provide separate records. Windows uses an opaque white backing in both renderers.

## Reading changes between captures

The [preceding capture](../2026-12-04-optimized/) uses the same operation timing scope. Windows drawing p95 changed from 142.315 to 126.593 ms while its native baseline changed from 116.040 to 121.048 ms. iPhone million-record jump p95 changed from 1.397 to 0.742 ms, with native values of 0.448 and 0.458 ms.

Some p95 times rose. Windows million-record jumps changed from 7.877 to 9.610 ms, and Linux from 1.349 to 1.614 ms. Both implementations ran more slowly on iPad and Android. Their native 10,000-group drawing p95 values changed from 152.092 to 273.506 ms and from 52.485 to 97.123 ms. These independent captures do not isolate code changes from run conditions. Thermal status was not recorded.

Both current and preceding Apple captures drain autorelease pools inside each timed operation and use separate workload lifetime pools. The [first capture](../2026-12-04/) lacks that cleanup scope and is not directly comparable with current Apple results.

## Windows ordering diagnostic

A [separate paired run](diagnostics/windows-paired-jump/) alternates which implementation runs first inside one process. Its p95 Eidos/native jump ratios are 1.201 at 1,000 records, 1.042 at 100,000, and 0.938 at one million. Absolute native timings were much higher than in the canonical capture, ranging from 19.626 to 38.482 ms. This ordering check does not establish that the small-list gap is fixed. Its raw samples and provenance are kept separate from the 198 canonical streams.

## Method and environment

The native implementations call AppKit/CoreGraphics, UIKit/CoreGraphics, GTK/Cairo, Win32/GDI+, and Android Views/Canvas directly. Each baseline implements its own list and calls the drawing API directly. SwiftUI, WinUI 3 and Jetpack Compose fall outside this comparison.

List geometry uses font size 14, padding 4, zero gap, and two overscan rows. The viewport is 360 by 480 logical points. Windows has a 343-point client width after its scrollbar. Apple and Android list roots are detached during timing. Each native/Eidos pair has matching environment and geometry metadata.

The physical host is an Apple M5 Max with 18 CPU cores and 128 GiB RAM on AC power. Linux has 10 virtual CPUs and about 30.3 GiB RAM. Windows has 8 virtual CPUs and about 32 GiB RAM, with x64 binaries running under ARM64 emulation. Apple mobile results use iOS 26.5 simulators. Android uses an ARM64 Android 16 emulator. Device, display, compiler, and power details are in the [environment records](environment/). Generated-source audits cover [Apple and Android](environment/apple-android-generated-sources.json), [Linux](environment/linux-generated-sources.json), and [Windows](environment/windows-source-provenance.json).

Frame presentation, input-to-display latency, dropped frames, CPU utilization, RSS, power consumption, endurance, and physical mobile-device behavior are outside these measurements. A short update duration alone does not establish 120 Hz presentation.

## Reproduce

Use the [native comparison commands](../../README.md#native-comparisons) for a new capture. Run the following command from the repository root to regenerate the tables.

```sh
python3 benchmarks/aggregate.py \
  macos=benchmarks/results/2026-12-04-followup/raw/macos.json \
  ios=benchmarks/results/2026-12-04-followup/raw/ios.json \
  ipados=benchmarks/results/2026-12-04-followup/raw/ipados.json \
  android=benchmarks/results/2026-12-04-followup/raw/android.json \
  linux=benchmarks/results/2026-12-04-followup/raw/linux-native.json \
  linux=benchmarks/results/2026-12-04-followup/raw/linux-eidos.json \
  windows=benchmarks/results/2026-12-04-followup/raw/windows-native.json \
  windows=benchmarks/results/2026-12-04-followup/raw/windows-eidos.json \
  --output benchmarks/results/2026-12-04-followup/comparison.json \
  --markdown benchmarks/results/2026-12-04-followup/comparison.md
```

Install Matplotlib to export the charts.

```sh
python3 benchmarks/plot.py benchmarks/results/2026-12-04-followup/comparison.json \
  --out benchmarks/results/2026-12-04-followup/charts
```

[Chart metadata](charts/chart-metadata.json) lists every plotted workload. The full tables retain all requested cases.
