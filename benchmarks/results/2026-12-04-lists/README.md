# Desktop list measurements: 2026-12-04

These Linux and Windows results come from a clean checkout of `b71fd18af34e37c19ae6973472bfb38bb63bafea`. The [tables](comparison.md), [aggregate](comparison.json), and [four raw reports](raw/) contain 66 measurement streams, 30 matched comparisons, and 13,200 samples. Each workload has 20 warm-up operations and 200 recorded samples. Percentiles use nearest rank.

The [six-platform list and drawing report](../2026-12-04-followup/) remains the reference for Apple and Android. Their native backends did not change in this desktop follow-up.

The Windows runs in this report used Win32. For WinUI 3, use the [Windows surface measurements](../2026-12-13-winui/).

## Variable-height lists

Rows use native wrapped-text measurement with no supplied item height. Each scroll advances 80 logical points. Jumps alternate between a quarter and three quarters of the way through the list. Expansion changes the text in the first visible row. Resizing switches the width between 240 and 360 points.

Each cell shows **Eidos / native p95 milliseconds** at one million records.

| Environment | Forward | Jump | Expand | Resize |
| --- | ---: | ---: | ---: | ---: |
| Linux ARM64 VM | 0.267 / 0.209 | 1.420 / 0.342 | 0.260 / 0.181 | 0.332 / 0.079 |
| Windows ARM64 VM, x64 emulation | 2.502 / 2.245 | 7.801 / 7.337 | 0.864 / 1.481 | 2.154 / 3.082 |

![Million-record list p95](charts/list-p95.svg)

At smaller list sizes, jumps took longer in Eidos on both platforms.

| Records | Linux Eidos / native p95 ms | Windows Eidos / native p95 ms |
| ---: | ---: | ---: |
| 1,000 | 1.580 / 0.331 | 8.864 / 7.523 |
| 100,000 | 2.124 / 0.344 | 7.727 / 6.233 |
| 1,000,000 | 1.420 / 0.342 | 7.801 / 7.337 |

Windows now dispatches native leaf messages through the window's stored node pointer instead of two window-property reads and a node-map lookup. Compared with the preceding capture, million-record jump p95 changed from 9.610 to 7.801 ms, while native changed from 6.425 to 7.337 ms. These separate captures include scheduling variation and do not isolate the code change. At 1,000 records, Eidos still exceeds an 8.33 ms work budget before painting.

A [separate Windows ordering diagnostic](diagnostics/windows-paired-jump/) alternates which implementation runs first. Its p95 Eidos/native jump ratios are 1.016, 0.914, and 0.964 at the three sizes. Those supplemental samples are separate from the canonical tables and do not establish that every jump gap is closed.

## Linux measurement cost

The Linux backend is unchanged. A [bounded diagnostic](diagnostics/linux-label-pool/) attributes 71 to 75% of native measurement time to horizontal intrinsic measurement. GTK uses that measurement when constraining wrapped labels, including native CSS minimum sizes.

Reused labels initially skipped this work, but GTK kept dimensions from the previous CSS rules. One renamed label measured 71 points. An equivalent fresh label measured 200. Explicit native resize invalidation restored correct sizing and removed the shaping benefit. Across 220 jump operations plus setup, native measurement totals stayed near 210 to 225 ms with or without the pool despite 3,488 reuse hits. Whole-update gains were inconsistent, and forward scrolling sometimes regressed. The measured build uses fresh widgets.

## Retained drawing

Each group contains a rectangle, ellipse, cubic path, and text. The largest scene contains 40,000 primitives and 70,005 display-list commands in an 800 by 600 view box and bitmap.

| Environment | Eidos replay p95 ms | Native replay p95 ms | Retained-list update p95 ms |
| --- | ---: | ---: | ---: |
| Linux ARM64 VM | 98.969 | 122.400 | 2.416 |
| Windows ARM64 VM, x64 emulation | 122.941 | 118.494 | 9.564 |

![Drawing replay p95](charts/drawing-p95.svg)

Drawing code did not change in this revision. Linux's native replay tail rose from 94.618 ms in the preceding capture, while Eidos changed from 102.342 to 98.969 ms. This reversal is not evidence of a new renderer optimization. Windows retains a 3.8% replay gap. Both implementations exceed 16.67 ms for the largest scene. All three sizes retain exact bitmap parity in the [Linux](environment/linux-bitmap-parity.jsonl) and [Windows](environment/windows-bitmap-parity.jsonl) records.

## Scope and reproduction

The independent native implementations use GTK/Cairo and Win32/GDI+ directly. List geometry uses font size 14, padding 4, zero gap, and two overscan rows. The viewport is 360 by 480 logical points. Windows has a 343-point client width after its scrollbar. Managed view counts remain bounded across all three record counts. Their exact scope is recorded in each raw report. They do not measure process memory.

The physical host is an Apple M5 Max with 18 CPU cores and 128 GiB RAM. Linux has 10 virtual CPUs and about 30.3 GiB RAM. Windows has 8 virtual CPUs and about 32 GiB RAM, running x64 binaries under ARM64 emulation. [Environment records](environment/) include hardware, display, load, compiler, source hashes, and generated-source provenance.

Durations measure elapsed UI-thread work, including scheduling delays. List updates, retained-list replacement, and offscreen bitmap replay are separate measurements. Compare their percentiles separately. Frame presentation, input-to-display latency, CPU utilization, RSS, power use, endurance, and physical Windows/Linux hardware are not qualified by these VM runs.

Use the [native comparison commands](../../README.md#native-comparisons) for a new capture. Run these commands from the repository root to regenerate the report.

```sh
python3 benchmarks/aggregate.py \
  linux=benchmarks/results/2026-12-04-lists/raw/linux-native.json \
  linux=benchmarks/results/2026-12-04-lists/raw/linux-eidos.json \
  windows=benchmarks/results/2026-12-04-lists/raw/windows-native.json \
  windows=benchmarks/results/2026-12-04-lists/raw/windows-eidos.json \
  --output benchmarks/results/2026-12-04-lists/comparison.json \
  --markdown benchmarks/results/2026-12-04-lists/comparison.md
python3 benchmarks/plot.py benchmarks/results/2026-12-04-lists/comparison.json \
  --out benchmarks/results/2026-12-04-lists/charts
```

Only the chart exporter needs Matplotlib.
