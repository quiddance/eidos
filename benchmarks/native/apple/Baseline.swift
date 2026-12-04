// Independent native controls, sparse height index, and direct CoreGraphics scene.
// This file intentionally has no Eidos dependency.
import Foundation

#if os(macOS)
  import AppKit
  private final class BaselineBox: NSView { override var isFlipped: Bool { true } }
  typealias BaselineView = NSView
#else
  import UIKit
  typealias BaselineView = UIView
#endif
final class BaselineHeights {
  let count: Int
  var tree: [Int: Double] = [:], measured: [Int: Double] = [:]
  init(_ count: Int) { self.count = count }
  func prefix(_ count: Int) -> Double {
    var n = count
    var value = Double(count) * 48
    while n > 0 {
      value += tree[n] ?? 0
      n -= n & -n
    }
    return value
  }
  func index(_ offset: Double) -> Int {
    var index = 0
    var sum: Double = 0
    var bit = 1
    while bit <= count / 2 { bit <<= 1 }
    while bit > 0 {
      let next = index + bit
      if next <= count {
        let value = Double(bit) * 48 + (tree[next] ?? 0)
        if sum + value <= offset {
          index = next
          sum += value
        }
      }
      bit >>= 1
    }
    return min(index, count - 1)
  }
  func set(_ index: Int, _ height: Double) -> Bool {
    let delta = height - (measured[index] ?? 48)
    measured[index] = height
    if abs(delta) < 0.01 { return false }
    var i = index + 1
    while i <= count {
      tree[i, default: 0] += delta
      i += i & -i
    }
    return true
  }
  func reset() {
    tree.removeAll()
    measured.removeAll()
  }
}
func baselineCaption(_ index: Int, _ expanded: Bool) -> String {
  "Row \(index): "
    + String(repeating: "Variable height native row. ", count: index % 4 + 1 + (expanded ? 8 : 0))
}
final class BaselineList {
  let root: BaselineView
  let heights: BaselineHeights
  var rows: [Int: BaselineView] = [:]
  var offset: Double = 0, width: CGFloat = 360, maxMounted = 0
  var expanded: Int = -1, expandedValue = false, dirty = Set<Int>()
  init(_ count: Int) {
    heights = BaselineHeights(count)
    #if os(macOS)
      root = BaselineBox(frame: CGRect(x: 0, y: 0, width: 360, height: 480))
    #else
      root = UIView(frame: CGRect(x: 0, y: 0, width: 360, height: 480))
      root.clipsToBounds = true
    #endif
  }
  func label(_ row: BaselineView) -> BaselineView { row.subviews[0].subviews[0] }
  func text(_ row: BaselineView, _ value: String) {
    #if os(macOS)
      (label(row) as! NSTextField).stringValue = value
    #else
      (label(row) as! UILabel).text = value
    #endif
  }
  func create(_ index: Int) -> BaselineView {
    #if os(macOS)
      let row = BaselineBox()
      let field = NSTextField(
        labelWithString: baselineCaption(index, index == expanded && expandedValue))
      field.font = .systemFont(ofSize: 14)
      field.lineBreakMode = .byWordWrapping
      field.maximumNumberOfLines = 0
    #else
      let row = UIView()
      let field = UILabel()
      field.text = baselineCaption(index, index == expanded && expandedValue)
      field.font = UIFontMetrics(forTextStyle: .body).scaledFont(for: .systemFont(ofSize: 14))
      field.numberOfLines = 0
    #endif
    #if os(macOS)
      let padded = BaselineBox()
    #else
      let padded = UIView()
    #endif
    padded.addSubview(field)
    row.addSubview(padded)
    root.addSubview(row)
    return row
  }
  func measure(_ row: BaselineView) -> Double {
    #if os(macOS)
      let size = (label(row) as! NSTextField).cell!.cellSize(
        forBounds: CGRect(x: 0, y: 0, width: width - 8, height: .greatestFiniteMagnitude))
    #else
      let size = (label(row) as! UILabel).sizeThatFits(
        CGSize(width: width - 8, height: .greatestFiniteMagnitude))
    #endif
    return Double(size.height) + 8
  }
  func layout() {
    offset = min(max(0, offset), max(0, heights.prefix(heights.count) - 480))
    let anchor = heights.index(offset)
    let inside = offset - heights.prefix(anchor)
    for _ in 0..<16 {
      let first = max(0, heights.index(offset) - 2)
      let last = min(heights.count, heights.index(offset + 480) + 3)
      for index in Array(rows.keys) where index < first || index >= last {
        rows.removeValue(forKey: index)!.removeFromSuperview()
      }
      var changed = false
      for i in first..<last {
        if rows[i] == nil { rows[i] = create(i) }
        if heights.measured[i] == nil || dirty.remove(i) != nil {
          changed = heights.set(i, measure(rows[i]!)) || changed
        }
      }
      maxMounted = max(maxMounted, rows.count)
      offset = heights.prefix(anchor) + inside
      if !changed { break }
    }
    root.frame.size = CGSize(width: width, height: 480)
    for (i, row) in rows {
      let height = CGFloat(heights.measured[i] ?? 48)
      row.frame = CGRect(x: 0, y: heights.prefix(i) - offset, width: width, height: height)
      row.subviews[0].frame = row.bounds
      label(row).frame = CGRect(x: 4, y: 4, width: width - 8, height: height - 8)
    }
    #if os(macOS)
      root.layoutSubtreeIfNeeded()
    #else
      root.layoutIfNeeded()
    #endif
  }
  func step(_ operation: Int, _ sample: Int) {
    switch operation {
    case 0: offset += 80
    case 1: offset = heights.prefix(Int(Double(heights.count) * (sample % 2 == 1 ? 0.25 : 0.75)))
    case 2:
      let index = heights.index(offset)
      if expanded != index {
        expanded = index
        expandedValue = false
      }
      expandedValue.toggle()
      if let row = rows[index] { text(row, baselineCaption(index, expandedValue)) }
      dirty.insert(index)
    default:
      let anchor = heights.index(offset)
      let inside = offset - heights.prefix(anchor)
      width = sample % 2 == 1 ? 360 : 240
      heights.reset()
      offset = heights.prefix(anchor) + inside
    }
    layout()
  }
}
func baselinePaint(_ context: CGContext, _ groups: Int, _ phase: Int) {
  context.saveGState()
  defer { context.restoreGState() }
  context.setFillColor(CGColor(gray: 1, alpha: 1))
  context.fill(CGRect(x: 0, y: 0, width: 800, height: 600))
  context.clip(to: CGRect(x: 0, y: 0, width: 800, height: 600))
  context.translateBy(x: CGFloat(phase % 2), y: 0)
  #if os(macOS)
    let attributes: [NSAttributedString.Key: Any] = [
      .font: NSFont.systemFont(ofSize: 14), .foregroundColor: NSColor.black,
    ]
  #else
    let attributes: [NSAttributedString.Key: Any] = [
      .font: UIFont.systemFont(ofSize: 14), .foregroundColor: UIColor.black,
    ]
  #endif
  for i in 0..<groups {
    let x = CGFloat(i % 20) * 40
    let y = CGFloat(i / 20 % 15) * 40
    context.setFillColor(CGColor(red: 38 / 255, green: 89 / 255, blue: 179 / 255, alpha: 166 / 255))
    context.fill(CGRect(x: x, y: y, width: 30, height: 20))
    context.setFillColor(CGColor(red: 204 / 255, green: 51 / 255, blue: 26 / 255, alpha: 179 / 255))
    context.fillEllipse(in: CGRect(x: x + 10, y: y + 9, width: 20, height: 12))
    context.beginPath()
    context.move(to: CGPoint(x: x, y: y + 30))
    context.addCurve(
      to: CGPoint(x: x + 30, y: y + 10), control1: CGPoint(x: x + 10, y: y),
      control2: CGPoint(x: x + 20, y: y + 40))
    context.setLineWidth(2)
    context.setStrokeColor(CGColor(red: 26 / 255, green: 153 / 255, blue: 51 / 255, alpha: 1))
    context.strokePath()
    ("Row" as NSString).draw(at: CGPoint(x: x, y: y + 22), withAttributes: attributes)
  }
}
func baselineSamples(before: () -> Void = {}, after: () -> Void = {}, _ action: (Int) -> Void)
  -> [UInt64]
{
  var samples: [UInt64] = []
  samples.reserveCapacity(200)
  for i in 0..<220 {
    before()
    let start = DispatchTime.now().uptimeNanoseconds
    // Include operation cleanup instead of retaining native transients for the entire suite.
    autoreleasepool { action(i) }
    let elapsed = DispatchTime.now().uptimeNanoseconds - start
    after()
    if i >= 20 { samples.append(elapsed) }
  }
  return samples
}
func runNativeBaseline() -> [String: Any] {
  var lists: [[String: Any]] = []
  var drawing: [[String: Any]] = []
  for count in [1000, 100000, 1_000_000] {
    for operation in 0..<4 {
      autoreleasepool {
        let list = BaselineList(count)
        list.layout()
        let samples = baselineSamples { list.step(operation, $0) }
        lists.append([
          "records": count, "operation": ["forward", "jump", "expand", "resize"][operation],
          "viewport": [Int(list.width), 480], "max_mounted_rows": list.maxMounted,
          "max_mounted_controls": list.maxMounted, "max_native_views": list.maxMounted * 3 + 1,
          "raw": samples,
        ])
      }
    }
  }
  let context = CGContext(
    data: nil, width: 800, height: 600, bitsPerComponent: 8, bytesPerRow: 800 * 4,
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
      drawing.append([
        "groups": count, "draw_ops": count * 4, "bitmap": [800, 600],
        "raw": baselineSamples {
          baselinePaint(context, count, $0)
          context.flush()
        },
      ])
    }
  }
  return [
    "implementation": "handwritten-apple-native", "unit": "ns", "warmup": 20, "samples": 200,
    "presentation_measured": false, "list": lists, "drawing": drawing,
  ]
}
