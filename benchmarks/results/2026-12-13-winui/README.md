# WinUI surface performance, 13 December 2026

The [surface benchmark](../../surfaces/README.md) ran in a Windows 11 ARM64 Parallels VM with WinUI 3 and Windows App SDK 2.6.5. Both release builds used the same Rust workloads. Compare the before and after columns within each mode. The original executable matches the [six-platform run](../2026-12-13-surfaces/environment.json). The new build reuses text measurements, writes only changed properties, retains ordered rows and limits repainting for moving canvas fills.

## Update time

Each cell shows p95 in milliseconds from state or pointer input through synchronous XAML layout. Main content fills the window's content area. Embedded content shares the XAML tree with native controls.

| Workload | Main before | Main after | Embedded before | Embedded after |
| --- | ---: | ---: | ---: | ---: |
| Change 10 of 1,000 labels | 5.16 | 4.89 | 5.00 | 5.20 |
| Animate 500 opacity values | 4.93 | 2.09 | 4.93 | 2.05 |
| Resize 60 paragraphs | 27.28 | 9.00 | 29.99 | 8.19 |
| Rotate 100 keyed rows | 3.66 | 2.11 | 3.59 | 2.64 |
| Advance nested springs | 1.11 | 0.88 | 0.98 | 0.89 |
| Mount or remove 100 labels | 11.29 | 5.77 | 9.98 | 5.09 |
| Drag on the canvas | 1.49 | 0.86 | 1.48 | 0.73 |
| Change 20 of 100 paragraphs | 26.11 | 4.14 | 27.80 | 4.24 |

Across the eight equally weighted cases, main updates over 8.33 ms fell from 548 to 19 out of 1,920. Embedded updates over that threshold fell from 545 to 12. One update in each mode still exceeded 16.67 ms.

The sparse label results varied between runs. Embedded median time fell from 2.95 to 2.38 ms, but the two p95 readings went from 4.96 and 5.25 ms to 5.48 and 4.78 ms. The unchanged WinUI resize reference also varied, from 5.03 to 5.35 ms at pooled p95.

Resize changes the content width inside a fixed window. XAML reported p95 frame durations of 11.7 ms for main content and 11.0 ms for embedded content after optimization. Callback intervals and XAML frame durations are separate from synchronous update times. None measures physical display presentation.

## Samples

The run order was [after 1](after-1.jsonl), [before 1](before-1.jsonl), [before 2](before-2.jsonl), [after 2](after-2.jsonl). Each run skipped 20 warmups and recorded 120 updates per case. The [environment file](environment.json) lists SHA-256 hashes for the binaries and samples.

The [summary](summary.json) pools both runs of each build before taking nearest-rank percentiles. Each case has 240 update times (`ns`) and callback intervals (`gap`). The XAML frame durations (`rendered_ns`) have their own sample count. The summary reports milliseconds, counts above 1/120 and 1/60 second, and the percentage reduction in update p95.

## Profile

The [stage counters](profiles.json) come from separate instrumented runs. Read each pair as `[total nanoseconds, call count]` across 120 updates. Some timers overlap, so adding the columns would count work twice. `Flush` includes command application and layout. `Layout` includes measurement and placement. `Xaml` covers the following call to `UpdateLayout`.

In the original build every text measurement callback called WinUI. The optimized profile separates callbacks (`Measure`) from calls that reached WinUI (`Native`). Per embedded update, native measurements fell from 360 to 60 for resize, 280 to 20 for multiline edits and 50 to 10 for sparse labels. For opacity animation, mean time in `UpdateLayout` fell from 4.32 to 0.01 ms.
