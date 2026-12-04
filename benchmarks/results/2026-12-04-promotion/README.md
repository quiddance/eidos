# Visible macOS pacing: 2026-12-04

Eidos and the independent AppKit baseline both received approximately 120 display-link callbacks per second in this bounded test on the built-in ProMotion display. A separate own-window composition run also measured about 120 Hz, with one interval above 12.5 ms during expansion in each implementation. These observations do not prove that every application update reached the physical panel.

Both runs use clean source revision `e084787cdd8d680aa7814a4b31bf90719b03e6a1`. Each of six workloads runs sequentially for native and Eidos, with 120 warm-up callbacks and 600 recorded callbacks per case: 7,200 records per run. The window stays visible on the built-in display and requests a fixed 120 Hz display-link range. Drawing follows normal deferred AppKit scheduling; the harness does not force synchronous display.

## Update and draw durations

The primary run has no ScreenCaptureKit capture. Each cell below is elapsed UI-thread update/apply/layout p95 in milliseconds, including scheduling delays and autorelease cleanup. Percentiles use nearest rank.

| Workload | Native p95 ms | Eidos p95 ms |
| --- | ---: | ---: |
| Scroll, one million records | 0.820 | 0.555 |
| Jump, 1,000 records | 2.331 | 2.610 |
| Jump, one million records | 2.370 | 2.588 |
| Expand first visible row | 0.731 | 1.007 |
| Resize viewport | 0.762 | 1.019 |
| Replace drawing state, 100 groups | 0.029 | 0.307 |

Native canvas draw callbacks are measured separately: **1.664 ms p95 native and 1.618 ms Eidos**, with 600 draw callbacks each. Do not add these percentiles to the update percentiles. This 100-group scene is smaller than the 10,000-group stress case in the [native comparison reports](../2026-12-04-followup/).

Updates sometimes finished after the display link's target timestamp despite taking less than 8.33 ms. Eidos had 31 such completions out of 600 small-list jumps, at most 0.306 ms late, and 15 out of 600 million-record jumps, at most 0.265 ms late. Native had one million-record jump completion 0.404 ms late. Other primary cases had none. These are target-completion observations, not counts of missed presentations; a callback may arrive with less than a full refresh period remaining.

## Callback cadence and window composition

In the primary run, all 12 cases had approximately 120.001 observed callbacks per second. Callback interval p95 ranged from 8.340 to 8.367 ms, with no interval above 12.5 ms. The cadence calculation excludes the interval from the last warm-up callback to the first recorded callback. Callback regularity alone says nothing about whether changed pixels were displayed.

The separate instrumented run uses ScreenCaptureKit restricted to the exact current-process harness window. It stores only status and timestamp metadata from 64 by 64 buffers, with no images or audio saved. Complete, unique window-composition timestamps are selected within each case's measurement markers using the Mach timebase.

| Observation | Native | Eidos |
| --- | ---: | ---: |
| Expansion composition timestamps | 600 | 599 |
| Expansion adjacent-timestamp rate | 120.035 Hz | 119.795 Hz |
| Expansion intervals above 12.5 ms | 1 | 1 |
| Longest expansion interval | 12.569 ms | 14.727 ms |
| Other cases' timestamps per case | 600 | 600 |
| Other cases' intervals above 12.5 ms | 0 | 0 |

Across all instrumented cases, adjacent-timestamp rates ranged from 119.795 to 120.035 Hz and composition interval p95 from 9.580 to 10.402 ms. Count divided by measurement duration has boundary effects and is reported separately in the raw summaries. Composition timestamps identify captured window output, not a particular Rust state or physical panel scanout. Capture adds instrumentation overhead, so its update timings are not merged with the primary run.

## Environment and limits

The built-in display advertises 120 Hz at 3456 by 2234 physical pixels, with a 1728 by 1117 logical mode and scale 2. The Apple M5 Max host runs macOS 26.5, on AC power with power mode 0. Builds use Rust 1.96.0, Swift 6.3.3, and the macOS 26.5 SDK. Source and binary hashes, power readings, and load averages are included in the environment records.

Lists use native variable-height wrapped text, font size 14, padding 4, and two overscan rows. Scrolling advances four logical points per callback; jumps alternate quarter and three-quarter positions. Expansion toggles the first visible row; resizing alternates 240 and 360 points within a 360 by 480 viewport. The drawing scene uses an 800 by 600 view box. Native and Eidos use the same visible-window wrapper and workload phases.

This test covers short, scripted workloads on one Mac. It does not measure input-to-photon latency, physical scanout, long-running thermal behavior, or other platforms. The [instrument notes](instrument-notes.json) explain why preliminary Core Animation trace tables were rejected rather than treated as presentation evidence.

## Data and reproduction

- Primary run: [raw comparison](uncaptured/comparison.json), [summary](uncaptured/summary.json), [environment](uncaptured/environment.json), [launch arguments](uncaptured/launch.json).
- Own-window capture: [raw comparison](composition/comparison.json), [summary](composition/summary.json), [environment](composition/environment.json), [launch arguments](composition/launch.json).

Run each command separately on a Mac with a built-in display advertising 120 Hz. Use new output directories and keep the benchmark window visible:

```sh
python3 benchmarks/native/apple/visible.py build/promotion-primary \
  --warmup 120 --samples 600
python3 benchmarks/native/apple/visible.py build/promotion-composition \
  --warmup 120 --samples 600 --capture-composition
```

The capture command records only its own harness window. To recalculate a summary without running the app:

```sh
python3 benchmarks/native/apple/summarize_visible.py \
  benchmarks/results/2026-12-04-promotion/uncaptured/comparison.json \
  /tmp/eidos-visible-summary.json
```
