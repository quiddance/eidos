# Native surfaces, 13 December 2026

Each driver ran the [same Rust workloads](../../surfaces/README.md) twice. First the Rust view occupied the main content area. Then it shared the window or screen with native controls. Each series contains 120 measured updates after 20 warmups. The native resize reference ran last. See the [summary](summary.json) for nearest-rank p50, p95, p99 and budget counts.

For Windows, see the [later WinUI runs](../2026-12-13-winui/) for measurements after text caching and other optimizations. The tables below keep the original Windows samples.

## Embedded update p95 in milliseconds

| Workload | Windows | iOS | iPadOS | Android | Linux | macOS |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Sparse labels | 5.95 | 2.58 | 2.66 | 3.20 | 4.73 | 2.64 |
| Opacity | 5.38 | 2.38 | 2.66 | 1.09 | 4.18 | 3.39 |
| Resize | 30.17 | 4.11 | 4.20 | 11.00 | 4.24 | 6.75 |
| Keyed reorder | 3.53 | 1.42 | 1.43 | 1.14 | 0.81 | 1.64 |
| Nested springs | 0.98 | 0.31 | 0.30 | 0.38 | 0.42 | 0.44 |
| Mount / remove | 8.86 | 4.67 | 4.78 | 12.48 | 7.65 | 5.53 |
| Canvas drag | 1.24 | 0.08 | 0.07 | 0.17 | 0.08 | 0.17 |
| Multiline text | 24.63 | 2.97 | 3.13 | 2.68 | 7.72 | 2.85 |

## Resize p95 in milliseconds

Each update changes the width of 60 mounted paragraphs within a fixed window. The reference uses native text controls without Eidos. The last column counts embedded updates exceeding 16.67 ms.

| Runtime and raw samples | Native | Eidos main | Eidos embedded | Over 16.67 ms |
| --- | ---: | ---: | ---: | ---: |
| [Windows 11 ARM64 VM, WinUI 3, Windows App SDK 2.6.5](windows.jsonl) | 5.44 | 29.45 | 30.17 | 120 / 120 |
| [iPhone 17 Pro, iOS 26.5 simulator](ios.jsonl) | 3.75 | 4.16 | 4.11 | 0 / 120 |
| [iPad Pro 11-inch M5, iPadOS 26.5 simulator](ipados.jsonl) | 3.91 | 4.15 | 4.20 | 0 / 120 |
| [Android 16 ARM64 emulator, 2208 × 1840](android.jsonl) | 4.01 | 10.25 | 11.00 | 0 / 120 |
| [Ubuntu 26.04 ARM64 VM, GTK 4.22.4, Xvfb and Cairo](linux.jsonl) | 4.20 | 4.25 | 4.24 | 0 / 120 |
| [Physical Mac, macOS 26.5, AppKit](macos.jsonl) | 6.45 | 6.66 | 6.75 | 0 / 120 |

The Windows VM exceeded 16.67 ms on every embedded resize and multiline update. Its main-content resize also took 5.42 times the native p95. Android main-content resize took 2.56 times the native p95. Compare modes on the same device. The differences between platforms also reflect virtualization, rendering, display scaling and scheduling.

The samples measure elapsed work through synchronous native layout. The separate frame signals have different scopes. WinUI supplied XAML frame durations. Both Apple simulators reported a 60 Hz maximum and provided display-link target times. Android reported 60 Hz and returned 37 matched frame durations per multiline series and 120 for each other series. The Linux virtual display provided no completed presentation timestamps. No run measured physical scanout.

The [build record](environment.json) identifies the local source state and binary hashes. To recheck the data, copy the six JSON Lines files to a new folder and pass that directory to `python3 benchmarks/surfaces/summarize.py`.
