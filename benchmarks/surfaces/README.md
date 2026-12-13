# Native surface benchmark

Use this suite to compare two ways of mounting the same Rust view. First the view fills the content area. Then the host places it beside native controls. Each driver skips 20 warmup updates and times the next 120 per case. Keep the app in the foreground and run one target at a time.

| Case | Change per update |
| --- | --- |
| Sparse labels | Update 10 of 1,000 labels |
| Opacity | Interpolate and apply 500 opacity values |
| Resize | Change the width of 60 mounted paragraphs by four logical units, between 640 and 800 |
| Keyed reorder | Rotate the first of 100 rows to the end |
| Nested springs | Advance ten chains of five spring offsets at a fixed 1/120 s simulation step |
| Mount and remove | Alternate between mounting and removing 100 labels |
| Canvas drag | Pass one synthetic move to the Rust pointer ABI and update the drawing |
| Multiline text | Change 20 of 100 paragraphs |

At full width the view measures 800 × 600 logical units. The mobile hosts scale a parent to fit the display. Resize changes the content area inside a fixed window. A seventeenth case lays out the same 60 paragraphs directly with the native toolkit. This reference covers resize only.

## Build and collect

Use the [platform toolchains](../../docs/platforms.md) and run commands from the repository root. Build only the targets you plan to run. Launch each benchmark separately after the build. Store each completed JSON Lines file in the same results directory.

```sh
mkdir -p build/surfaces/results
python3 benchmarks/surfaces/windows.py build/surfaces/windows
python3 benchmarks/surfaces/apple.py ios
python3 benchmarks/surfaces/apple.py ipados
python3 benchmarks/surfaces/android.py
python3 benchmarks/surfaces/linux.py
python3 benchmarks/surfaces/macos.py
```

### Windows ARM64

The cross-build uses the WinUI SDK environment. Place `build/surfaces/windows/SurfaceBench.exe` beside the self-contained WinUI runtime and its language folders. Run in a signed-in desktop session and redirect standard output to `windows.jsonl`. Progress goes to standard error.

### iOS and iPadOS

Install `build/surfaces/ios/Eidos.app` or `build/surfaces/ipados/Eidos.app` on the corresponding simulator. Launch `dev.eidos.surfacebench` and copy `Documents/results.jsonl` from the app data container to `ios.jsonl` or `ipados.jsonl` after all 17 records arrive.

### Android ARM64

Install `build/surfaces/android/Eidos.apk`. Launch `dev.eidos.surfacebench/dev.eidos.AndroidBench`. After the app logs completion, use `adb exec-out run-as dev.eidos.surfacebench cat files/results.jsonl > build/surfaces/results/android.jsonl`.

### Linux

The local build uses GTK 4 development packages. For an ARM64 cross-build, set `EIDOS_LINUX_LLVM` to the directory with Clang and LLD and `EIDOS_LINUX_SYSROOT` to a Debian-style ARM64 sysroot. Set `EIDOS_GLIB_ROOT` if GLib headers and libraries use a separate prefix. Run `SurfaceBench` from `build/surfaces/linux` on the Linux desktop and redirect standard output to `linux.jsonl`.

### macOS

Run `build/surfaces/macos/Eidos.app/Contents/MacOS/Eidos build/surfaces/results/macos.jsonl` on macOS 14 or newer.

## Interpret the results

For a single run, check the 17 JSON Lines records in the platform file. For a combined report, collect Windows, iOS, iPadOS, Android and Linux in the same directory, then run `python3 benchmarks/surfaces/summarize.py build/surfaces/results`. The script also reads `macos.jsonl` when present. The tool writes `summary.json` with nearest-rank p50, p95 and p99 in milliseconds.

The `ns` samples time state or input delivery through synchronous native layout. The `gap` samples measure elapsed time between callbacks. A callback can arrive on time even if the frame appears late on the display. Synthetic dragging excludes hardware delivery and cross-app transfers.

WinUI reports XAML frame durations in `rendered_ns`. Apple hosts report callback completion past the display-link target in `late`. Android records matching frame durations in `frame_ns`. GTK records `presentation_gap_ns` only when GDK provides consecutive completed presentation timestamps. These signals have different meanings and can have different sample counts.
