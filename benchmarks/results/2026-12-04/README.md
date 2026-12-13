# Native performance measurements: 2026-12-04

These release builds used revision `14c28d5198bb985ff2d803c6bd046003ff7b2382` from a clean checkout. Virtualization kept the managed native view count at 53 or fewer across workloads with up to one million records. Updating those views still costs more than the handwritten baseline in most cases. Large retained drawings also exceed an 8.33 ms work budget on these environments.

Use the [full percentile tables](comparison.md) and [raw aggregate](comparison.json) to inspect a specific workload. The aggregate contains 198 measured cases and 90 matched Eidos/native comparisons. Each case has 20 warm-up iterations and 200 recorded samples. Percentiles use nearest rank. Raw samples remain in the [eight source reports](raw/).

The Windows runs in this report used Win32. For WinUI 3, use the [Windows surface measurements](../2026-12-13-winui/).

## Variable-height lists

The table shows Eidos p95 elapsed milliseconds for one million records. Each scroll advances 80 logical points. Jumps alternate between a quarter and three quarters of the way through the list. Expansion changes the text in the first visible row. Resizing switches the width between 240 and 360 points.

| Environment | Forward | Jump | Expand | Resize | Maximum managed views |
| --- | ---: | ---: | ---: | ---: | ---: |
| macOS, physical host | 0.523 | 6.521 | 0.200 | 0.862 | 52 |
| iOS simulator | 0.306 | 1.439 | 0.201 | 0.269 | 52 |
| iPadOS simulator | 0.309 | 1.376 | 0.201 | 0.261 | 52 |
| Android emulator | 0.380 | 1.863 | 0.164 | 0.481 | 52 |
| Linux ARM64 VM | 1.269 | 7.053 | 2.194 | 10.330 | 53 |
| Windows ARM64 VM, x64 emulation | 5.254 | 22.673 | 2.976 | 9.930 | 50 |

![Million-record native list p95 comparison](charts/list-p95.svg)

[PNG chart](charts/list-p95.png)

The counts cover managed row holders, padded columns, labels, and the viewport. Linux and Windows also count the managed root. Toolkit-owned scroll documents, scroll chrome, and outer application windows are excluded. These are view counts, not process-memory measurements. The Apple and Android reports record at most 17 mounted rows. Desktop reports record total managed views instead.

Across all three list sizes and four operations, Eidos/native p95 ratios range from 1.66 to 5.81× on macOS, 1.48 to 3.44× on iOS, 1.52 to 3.53× on iPadOS, 0.46 to 2.88× on Android, 3.27 to 7.19× on Linux, and 2.09 to 3.64× on Windows. A ratio above 1 means Eidos took longer. Compare implementations within the same environment. These ranges do not rank the operating systems.

Linux resize and Windows jump/resize exceed 8.33 ms at p95 at every measured record count. The million-record Windows jump reaches 22.673 ms, exceeding even a 16.67 ms work budget. The current results therefore do not support a blanket low-latency or 120 Hz claim. Cases below those thresholds still need native painting, compositor presentation, and input-to-display measurements before a frame-rate claim is justified.

## Retained drawing

Each group contains a rectangle, ellipse, cubic path, and text. The view box and offscreen bitmap are 800 × 600. A 10,000-group scene contains 40,000 drawing primitives and 70,005 binary display-list commands, including path construction and drawing state.

| Environment | 10,000 groups: replay p95 ms | Retained-list update p95 ms | Replay Eidos/native p95 ratio |
| --- | ---: | ---: | ---: |
| macOS, physical host | 140.330 | 32.564 | 1.05× |
| iOS simulator | 129.779 | 19.778 | 1.06× |
| iPadOS simulator | 161.006 | 19.409 | 1.00× |
| Android emulator | 45.896 | 4.442 | 0.95× |
| Linux ARM64 VM | 115.343 | 2.429 | 1.21× |
| Windows ARM64 VM, x64 emulation | 143.401 | 9.147 | 0.95× |

![Native offscreen drawing p95 comparison](charts/drawing-p95.svg)

[PNG chart](charts/drawing-p95.png)

Replay and retained-list updates are timed separately. Compare their percentiles separately. Every 10,000-group replay exceeds 16.67 ms at p95, and 1,000-group replay exceeds 8.33 ms everywhere except the Android emulator. Native baselines also spend substantial time drawing these scenes. Keeping a display list avoids Rust callbacks during painting, but does not make repeated rasterization free.

Apple and Android reports record zero mean channel difference for the compared bitmaps. The separate [desktop bitmap comparison](environment/desktop-bitmap-parity.json) records exact pixel parity at all three group counts. Windows parity uses matching opaque white backing. Different initial transparency changes antialiased boundary pixels. Bitmap parity does not establish visual parity for every drawing or frame presentation.

## Workload and measurement scope

The handwritten baselines call AppKit/CoreGraphics, UIKit/CoreGraphics, GTK 4/Cairo, Win32/GDI+, or Android Views/Canvas directly. They do not execute Eidos commands. These are not comparisons against SwiftUI, WinUI 3, or Jetpack Compose.

List measurements include visible native view updates, intrinsic measurement, layout, and frame application. Records have varying wrapped text, font size 14, padding 4, zero gap, and two overscan rows. The viewport is 360 × 480 logical points. The Windows scrollbar leaves a 343-point client width. Resize cases alternate outer widths of 240 and 360. The report's viewport field records the final width. Each Eidos/native pair uses matching geometry and environment metadata.

A monotonic clock measures elapsed time on the UI thread, including scheduling delays. Drawing replay targets an offscreen bitmap. Apple and Android list roots are detached during timing. That attachment scope is recorded in their metadata. These measurements do not qualify frame presentation, dropped frames, input latency, CPU utilization, RSS, power consumption, or endurance. The physical display's reported 120 Hz mode is not an application frame-rate result.

## Hardware and provenance

All environments ran on an Apple M5 Max host with 18 CPU cores, 40 GPU cores, and 128 GiB RAM, connected to AC power with power mode 0. The built-in display reports 3456 × 2234 physical pixels, 1728 × 1117 logical points, scale 2, and 120 Hz. Thermal status was unavailable and was not recorded. See [physical host metadata](environment/physical-host.json).

| Environment | System and toolkit | Execution context |
| --- | --- | --- |
| macOS | macOS 26.5; AppKit/CoreGraphics | ARM64 physical host; scale 2 |
| iOS | iOS 26.5; UIKit/CoreGraphics | iPhone 17 Pro simulator; scale 3; standard content-size category |
| iPadOS | iOS 26.5; UIKit/CoreGraphics | iPad Pro 11-inch (M5) simulator; scale 2; standard content-size category |
| Android | Android 16; Views/Canvas | ARM64 emulator; 4 vCPUs; about 3.83 GiB guest RAM; scale 2.625; font scale 1 |
| Linux | Ubuntu 26.04, kernel 7.0.0-44; GTK 4.22.4/Cairo 1.18.4 | Parallels ARM64 VM; 10 vCPUs; about 30.3 GiB guest RAM; scale 1 |
| Windows | Windows build 26300; Win32/GDI+ | Parallels ARM64 VM; 8 vCPUs; about 32 GiB guest RAM; x64 process emulation; scale 2 |

The Android active display reports 2208 × 1840 at approximately 60 Hz. Linux reports a 1712 × 1013 virtual display at about 59.984 Hz. Windows reports 3424 × 2026 at 120 Hz. Simulator, emulator, and VM results are not physical mobile-device measurements. Full [Linux](environment/linux-hardware.json), [Windows](environment/windows-hardware.json), and [Android](environment/android-device.txt) records are included.

Raw report metadata includes compiler versions and build modes. Apple and Android runs use Rust 1.96.0. Apple uses Swift 6.3.3. The [Android toolchain record](environment/android-toolchain.json) identifies NDK 30.0.16248370 with Clang 21.0.0 and build-tools 36.0.0 with D8 8.10.9-dev (build `a7ad18a70460b799d0482e497c109a75bf7f91de`). The JVM used by the build remains unknown. The recorded current Java launcher observation does not establish its identity. Linux uses Rust 1.93.1 and compiler 15.2.0. Windows uses the recorded Chromium Rust 1.101 nightly toolchain with MSVC 195237029. Apple/mobile reports also include a source fingerprint. The exact revision and clean-tree state are preserved in every canonical report.

## Reproduce the tables and charts

Run the [native workload commands](../../README.md#native-comparisons) for new measurements. Run the following command from the repository root to regenerate these archived tables.

```sh
python3 benchmarks/aggregate.py \
  macos=benchmarks/results/2026-12-04/raw/macos.json \
  ios=benchmarks/results/2026-12-04/raw/ios.json \
  ipados=benchmarks/results/2026-12-04/raw/ipados.json \
  android=benchmarks/results/2026-12-04/raw/android.json \
  linux=benchmarks/results/2026-12-04/raw/linux-native.json \
  linux=benchmarks/results/2026-12-04/raw/linux-eidos.json \
  windows=benchmarks/results/2026-12-04/raw/windows-native.json \
  windows=benchmarks/results/2026-12-04/raw/windows-eidos.json \
  --output benchmarks/results/2026-12-04/comparison.json \
  --markdown benchmarks/results/2026-12-04/comparison.md
```

Install Matplotlib in the chart exporter's Python environment. Eidos apps can run without it.

```sh
python3 benchmarks/plot.py benchmarks/results/2026-12-04/comparison.json \
  --out benchmarks/results/2026-12-04/charts
```

The [chart metadata](charts/chart-metadata.json) records its repository-relative input and included cases. The earlier [GTK resize diagnostic at revision 8aa2dfa](diagnostics/gtk-8aa2dfa/) is separate from these canonical timings and is not included in the aggregate.
