import Foundation

#if os(macOS)
  import AppKit
#else
  import UIKit
#endif
@_silgen_name("eidos_bench_config") func benchConfig(_ kind: UInt32, _ count: UInt64) -> Int32
@_silgen_name("eidos_bench_action") func benchAction(_ op: UInt32, _ value: Double) -> Int32

func benchmarkHost(_ kind: UInt32, _ count: Int) -> EidosHost {
  precondition(benchConfig(kind, UInt64(count)) == 1)
  let host = EidosHost()
  host.root.frame = CGRect(x: 0, y: 0, width: kind == 0 ? 360 : 800, height: kind == 0 ? 480 : 600)
  host.layout()
  return host
}
func firstVisibleIndex(_ host: EidosHost, _ listID: UInt32) -> Int {
  let origin = host.frames[listID]!.y
  let row = host.frames.values.filter {
    host.parents[$0.id] == Int32(listID) && $0.y + $0.height > origin + 0.1
  }.min { $0.y < $1.y }!
  let textID = host.kinds.keys.first {
    host.kinds[$0] == 2 && host.parents[$0].flatMap { host.parents[UInt32($0)] } == Int32(row.id)
  }!
  #if os(macOS)
    let text = (host.views[textID] as! NSTextField).stringValue
  #else
    let text = (host.views[textID] as! UILabel).text!
  #endif
  return Int(text.split(separator: ":")[0].dropFirst(4))!
}
func runEidosComparison() -> [String: Any] {
  var lists: [[String: Any]] = []
  var drawings: [[String: Any]] = []
  for count in [1000, 100000, 1_000_000] {
    for operation in 0..<4 {
      autoreleasepool {
        let host = benchmarkHost(0, count)
        let listID = host.kinds.first { $0.value == 7 }!.key
        let list = host.views[listID] as! NativeVirtualList
        var maxRows = 0
        var maxControls = 0
        var expansionIndex = 0
        let samples = baselineSamples(
          before: { if operation == 2 { expansionIndex = firstVisibleIndex(host, listID) } },
          after: {
            maxRows = max(maxRows, host.parents.values.filter { $0 == Int32(listID) }.count)
            maxControls = max(maxControls, host.kinds.values.filter { $0 == 2 }.count)
            precondition(
              maxRows < 100 && maxControls == maxRows,
              "Virtual list mounted unbounded or mismatched controls")
          }
        ) { sample in
          switch operation {
          case 0:
            host.check(
              eidos_ui_scroll(
                host.app, listID, list.logicalOffset + 80,
                Float(host.reportedViewports[listID]!.width), 480))
          case 1: precondition(benchAction(1, Double(count) * (sample % 2 == 1 ? 0.25 : 0.75)) == 1)
          case 2: precondition(benchAction(2, Double(expansionIndex)) == 1)
          default: precondition(benchAction(3, sample % 2 == 1 ? 360 : 240) == 1)
          }
          host.flush()
          #if os(macOS)
            host.root.layoutSubtreeIfNeeded()
          #else
            host.root.layoutIfNeeded()
          #endif
        }
        lists.append([
          "records": count, "operation": ["forward", "jump", "expand", "resize"][operation],
          "viewport": [Int(list.bounds.width), 480], "max_mounted_rows": maxRows,
          "max_mounted_controls": maxControls, "max_native_views": maxRows * 3 + 1, "raw": samples,
        ])
      }
    }
  }
  let context = CGContext(
    data: nil, width: 800, height: 600, bitsPerComponent: 8, bytesPerRow: 3200,
    space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
  context.translateBy(x: 0, y: 600)
  context.scaleBy(x: 1, y: -1)
  #if os(macOS)
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = NSGraphicsContext(cgContext: context, flipped: true)
    defer { NSGraphicsContext.restoreGraphicsState() }
  #else
    UIGraphicsPushContext(context)
    defer { UIGraphicsPopContext() }
  #endif
  for count in [100, 1000, 10000] {
    autoreleasepool {
      let host = benchmarkHost(1, count)
      let canvas = host.views[host.kinds.first { $0.value == 8 }!.key] as! NativeCanvas
      let updates = baselineSamples { sample in
        precondition(benchAction(4, Double(sample % 2)) == 1)
        host.flush()
      }
      let raster = baselineSamples { _ in
        canvas.drawing.paint(context, bounds: CGRect(x: 0, y: 0, width: 800, height: 600))
        context.flush()
      }
      let pixels = context.data!.assumingMemoryBound(to: UInt8.self)
      precondition(
        (0..<800 * 600 * 4).contains { pixels[$0] != 255 && pixels[$0] != 0 },
        "Empty drawing bitmap")
      let before = Data(bytes: context.data!, count: 800 * 600 * 4)
      baselinePaint(context, count, 1)
      context.flush()
      let after = Data(bytes: context.data!, count: 800 * 600 * 4)
      let difference =
        zip(before, after).reduce(0.0) { $0 + abs(Double($1.0) - Double($1.1)) }
        / Double(before.count)
      precondition(difference < 0.5, "Native drawing bitmap mismatch: \(difference)")
      precondition(benchAction(5, 1) == 1)
      host.flush()
      precondition(canvas.drawing.commands.isEmpty, "Empty drawing did not clear retained commands")
      precondition(benchAction(5, 0) == 1)
      host.flush()
      precondition(!canvas.drawing.commands.isEmpty, "Drawing restore failed")
      drawings.append([
        "groups": count, "draw_ops": count * 4, "display_list_ops": canvas.drawing.commands.count,
        "bitmap": [800, 600], "bitmap_mean_channel_error": difference, "update_raw": updates,
        "raw": raster,
      ])
    }
  }
  return [
    "implementation": "eidos-apple-native", "unit": "ns", "warmup": 20, "samples": 200,
    "presentation_measured": false, "list": lists, "drawing": drawings,
  ]
}
func runComparisons() {
  #if os(macOS)
    let native: [String: Any] = ["scale": NSScreen.main?.backingScaleFactor ?? 1, "font_scale": 1]
  #else
    let native: [String: Any] = [
      "scale": UIScreen.main.scale,
      "font_category": UIApplication.shared.preferredContentSizeCategory.rawValue,
    ]
  #endif
  let result: [String: Any] = [
    "baseline": runNativeBaseline(), "eidos": runEidosComparison(), "native_environment": native,
  ]
  let data = try! JSONSerialization.data(withJSONObject: result, options: [.sortedKeys])
  let directory = FileManager.default.urls(for: .cachesDirectory, in: .userDomainMask)[0]
  try! FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
  let file = directory.appendingPathComponent("eidos-native-comparison.json")
  try! data.write(to: file)
  print("EIDOS_BENCH_FILE " + file.path)
}
