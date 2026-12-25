# Folio on a detached Metal layer

[Driver](../../surfaces/Folio.swift) · [Raw samples](macos.jsonl)

The [Eidos canvas](../../../docs/native-canvas.md) hosted the Aven Canvas
editor on an Apple M5 Max with 128 GiB of memory running macOS 26.5.
Each board ran in a fresh process. The smaller board had 1,000 labeled
objects and 500 connectors. The larger had 10,000 objects and 5,000
connectors. Both mixed notes, rectangles, diamonds and ellipses. The
camera shows a subset of each board. Zooming out to 25% puts more objects
in the viewport. This workload excludes media downloads and decoding.

## Time on the main thread

The timer includes layer preparation, the size event, the draw call and the
autorelease pool drain. Pan and drag samples also include the input call.
Each row shows the lower median and nearest-rank p95 in milliseconds across 60 samples after 10 warmups.

| Operation | 1,000 median | 1,000 p95 | 10,000 median | 10,000 p95 |
| --- | ---: | ---: | ---: | ---: |
| Pan at 1× | 8.30 | 9.27 | 8.19 | 9.21 |
| Resize at 2× | 8.40 | 9.09 | 8.27 | 9.14 |
| Drag a note at 2× | 8.39 | 9.34 | 8.64 | 9.09 |
| Pan at 25% zoom on 1× | 8.16 | 9.32 | 8.28 | 9.23 |

The slowest sample took 11.21 ms on the smaller board and 10.31 ms on
the larger one. An earlier run had a 100.04 ms pan on the smaller board.
The cause is unknown. These short runs can miss occasional stalls.

The viewport starts at 960 × 640 points. Resize cycles between 960 and
1,032 points wide. Dragging changes the live preview. Cancel restores the
original serialized page. The separate input-only case batches 1,000 pan
events per sample without drawing. Its median batch took 2.71 µs and
2.58 µs respectively.

A draw may wait for a drawable or skip an occluded surface. These timings
end when the host call returns. Measuring frame presentation or input to
photon latency requires a visible window and a display trace.

## Memory

`/usr/bin/time -l` measured the entire process including fixture construction,
GPU setup, rendering and reopening. Each sample group in the JSON repeats the
same process peaks. These are single runs. Allocation order and driver caches
can affect the peaks. A single run per board cannot establish a scaling trend.

| Objects | Maximum resident size | Peak footprint |
| --- | ---: | ---: |
| 1,000 | 49.9 MiB | 411.5 MiB |
| 10,000 | 77.9 MiB | 426.2 MiB |

## Run the checks

Run from Eidos on macOS with Xcode selected. The following tests use
detached views and a private GPU device. The controls check links the
layout example for the host entry points and calls the registered controls
directly. It checks drag payloads across a resize, cancellation, accessibility
adjustment actions and color values.

~~~sh
set -eu
export CARGO_TARGET_DIR="$PWD/target"
cargo test --locked --manifest-path crates/eidos-canvas/Cargo.toml -- --include-ignored --test-threads=1
swift test --package-path crates/eidos-canvas/apple --scratch-path "$PWD/build/canvas-tests"
cargo test --locked -p eidos --lib
cargo build --locked -p eidos --example layout_order
xcrun swiftc -import-objc-header include/eidos_ui.h \
  $(find backends/apple -name '*.swift' ! -name main.swift) \
  scripts/CanvasControlsCheck.swift "$CARGO_TARGET_DIR/debug/examples/liblayout_order.a" \
  -o "$CARGO_TARGET_DIR/check-canvas-controls"
"$CARGO_TARGET_DIR/check-canvas-controls"
~~~

For the optional benchmark, place Eidos in `eidos` beside `aven-canvas` and
`aven`. Only the Folio header comes from the browser. The measurements used
Rust 1.96.0, Swift 6.3.3, Aven Canvas 6021e78 and Aven c82c31e on 25 December
2026. The input fixture is synthetic. Keep Swift preconditions enabled.

~~~sh
set -eu
export CARGO_TARGET_DIR="$PWD/target"
cargo build --locked --release --manifest-path ../aven-canvas/native/Cargo.toml
xcrun swiftc -O -parse-as-library \
  -import-objc-header ../aven/platforms/macos/Sources/CAvenFolio/Folio.h \
  crates/eidos-canvas/apple/Sources/EidosCanvas/CanvasSurface.swift \
  benchmarks/surfaces/Folio.swift "$CARGO_TARGET_DIR/release/libcanvas_render_native.a" \
  -framework Metal -framework QuartzCore -framework CoreGraphics -framework CoreText \
  -framework Foundation -o "$CARGO_TARGET_DIR/folio-bench"
for size in 1000 10000; do
  /usr/bin/time -l "$CARGO_TARGET_DIR/folio-bench" "$size"
done
~~~

## Visual and recovery checks

The Aven Canvas tests exercise glyph placement and caret alignment on
rotated notes, text and shapes at different zoom and backing scales.
The three 1280 × 768 RGBA frames from the Aven Web trail fixture
(3418bd8, `folio-api/tests/viewer.mjs`) matched the Eidos 961a983 baseline
byte for byte at 50%, 100% and 150% zoom. Use the comparison instructions
in Aven Web's `folio-api/README.md` to generate the same fixture.

The Swift surface tests cycle through 250 scale and size changes and retry
a failed attachment. The GPU test destroys its own wgpu device, checks that
operations fail after notification, then creates a replacement and uploads
the same image. The resulting pixels match the first draw. A physical GPU
reset, monitor hot-plug and in-app recovery still need separate tests.

## Other hosts

- **Windows** needs a live HWND run on DX12 and Vulkan with per-monitor DPI
  changes, device removal and native control input.
- **Linux** needs Wayland and X11 runs on Vulkan, including fractional scale,
  surface replacement and native control input.

Both hosts still need native step track and color gradient adapters. The
macOS results give no runtime measurements for either host.
