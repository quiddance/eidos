import Foundation

#if os(macOS)
  import AppKit
#else
  import UIKit
#endif
func featureCheck(_ host: EidosHost) {
  func validateRows() {
    guard let listID = host.kinds.first(where: { $0.value == 7 })?.key else { return }
    let rows = host.frames.values.filter { host.parents[$0.id] == Int32(listID) }.sorted {
      $0.y < $1.y
    }
    var bottom: Float = -.greatestFiniteMagnitude
    for row in rows {
      precondition(row.y >= bottom - 1, "Adjacent virtual rows overlap: \(row.id)")
      bottom = row.y + row.height
      let native = host.views[row.id]!
      precondition(
        abs(native.bounds.height - CGFloat(row.height)) < 1, "Native row height differs from layout"
      )
      for child in host.frames.values.filter({ host.parents[$0.id] == Int32(row.id) }) {
        let view = host.views[child.id]!
        precondition(
          view.frame.minY >= (-1) && view.frame.maxY <= native.bounds.height + 1,
          "Native child exceeds measured row: \(child.id)")
        #if os(macOS)
          let required =
            (view as? NSTextField)?.cell?.cellSize(
              forBounds: CGRect(
                x: 0, y: 0, width: view.bounds.width, height: .greatestFiniteMagnitude))
            ?? view.fittingSize
        #else
          let required = view.sizeThatFits(
            CGSize(width: view.bounds.width, height: .greatestFiniteMagnitude))
        #endif
        precondition(
          required.height <= view.bounds.height + 1,
          "Native intrinsic height exceeds allocated frame: \(child.id)")
      }
    }
  }
  validateRows()

  for (id, kind) in host.kinds where [3, 4, 5].contains(kind) {
    var parent = host.parents[id] ?? -1
    var insideScroll = false
    while parent >= 0 {
      if [6, 7].contains(host.kinds[UInt32(parent)] ?? 0) {
        insideScroll = true
        break
      }
      parent = host.parents[UInt32(parent)] ?? -1
    }
    if !insideScroll, let frame = host.frames[id] {
      precondition(
        frame.y >= (-1) && frame.y + frame.height <= Float(host.root.bounds.height) + 1,
        "Native control exceeds vertical viewport: \(id), \(frame.y), \(frame.height), root \(host.root.bounds.height)"
      )
    }
  }

  #if os(macOS)
    if let bitmap = host.root.bitmapImageRepForCachingDisplay(in: host.root.bounds) {
      host.root.cacheDisplay(in: host.root.bounds, to: bitmap)
      let url = URL(
        fileURLWithPath: "/private/tmp/" + string(eidos_ui_identifier(host.app)) + ".png")
      try! bitmap.representation(using: .png, properties: [:])!.write(to: url)
      print("FEATURE_IMAGE \(url.path)")
    }
  #else
    host.root.layoutIfNeeded()
    let image = UIGraphicsImageRenderer(bounds: host.root.bounds).image {
      (host.root.superview?.backgroundColor ?? UIColor.systemBackground).setFill()
      $0.fill(host.root.bounds)
      precondition(
        host.root.drawHierarchy(in: host.root.bounds, afterScreenUpdates: true),
        "Native view capture failed")
    }
    let url = FileManager.default.urls(for: .cachesDirectory, in: .userDomainMask)[0]
      .appendingPathComponent("eidos-feature.png")
    try! image.pngData()!.write(to: url)
    print("FEATURE_IMAGE \(url.path)")
  #endif

  func texts() -> [String] {
    host.views.values.compactMap {
      #if os(macOS)
        ($0 as? NSTextField)?.stringValue
      #else
        ($0 as? UILabel)?.text
      #endif
    }
  }
  func click(_ title: String) {
    #if os(macOS)
      let button = host.views.values.compactMap { $0 as? NSButton }.first { $0.title == title }!
      button.performClick(nil)
    #else
      let button = host.views.values.compactMap { $0 as? UIButton }.first {
        $0.title(for: .normal) == title
      }!
      button.sendActions(for: .touchUpInside)
    #endif
  }
  func toggle(_ title: String) {
    #if os(macOS)
      let button = host.views.values.compactMap { $0 as? NSButton }.first { $0.title == title }!
      button.performClick(nil)
    #else
      let toggle = host.views.values.compactMap { $0 as? NativeToggle }.first {
        $0.label.text == title
      }!
      toggle.control.isOn.toggle()
      toggle.control.sendActions(for: .valueChanged)
    #endif
  }
  func input(_ label: String, _ value: String) {
    #if os(macOS)
      let field = host.views.values.compactMap { $0 as? NativeInput }.first {
        $0.accessibilityLabel() == label
      }!
      field.setAccessibilityValue(value)
    #else
      let field = host.views.values.compactMap { $0 as? UITextField }.first {
        $0.accessibilityLabel == label
      }!
      field.text = value
      field.sendActions(for: .editingChanged)
    #endif
  }
  func settle() {
    host.layout()
    RunLoop.current.run(until: Date(timeIntervalSinceNow: 0.03))
    host.layout()
    validateRows()
  }
  if let pair = host.kinds.first(where: { $0.value == 7 }) {
    let list = host.views[pair.key] as! NativeVirtualList
    precondition(list.bounds.height > 50 && list.bounds.width > 100)
    let initial = host.views.count
    precondition(initial < 200)
    input("Record count: 1000, 100000 or 1000000", "1000000")
    click("Apply count")
    input("Jump to visible index", "999999")
    click("Jump")
    settle()
    precondition(
      texts().contains { $0.hasPrefix("Row 999999:") }, "Million-record jump did not reach last row"
    )
    precondition(host.views.count < 200)
    input("Row text", "Live row text 🦀 wraps at the native viewport. ")
    settle()
    precondition(texts().contains { $0.hasPrefix("Row 999999: Live row text 🦀") })
    click("First")
    settle()
    precondition(texts().contains { $0.hasPrefix("Row 0: Live row text 🦀") })
    click("Last")
    settle()
    precondition(texts().contains { $0.hasPrefix("Row 999999: Live row text 🦀") })
    input("Row text", "Variable height native row. ")
    settle()
    input("Jump to visible index", "100")
    click("Jump")
    settle()
    let oldWidth = list.bounds.width
    toggle("Narrow viewport (240 points)")
    settle()
    precondition(abs(list.bounds.width - 240) < 1 && oldWidth >= 240)
    let savedHeight = host.root.frame.height
    let oldListHeight = list.bounds.height
    host.root.frame.size.height = max(400, savedHeight - 100)
    host.layout()
    precondition(
      list.bounds.height < oldListHeight, "Scrolled virtual viewport did not shrink vertically")
    precondition(host.views.count < 200)
    host.root.frame.size.height = savedHeight
    host.layout()
    let before = host.frames.values.filter { host.parents[$0.id] == Int32(pair.key) }.map(\.height)
      .max()!
    click("Expand / collapse record")
    settle()
    let after = host.frames.values.filter { host.parents[$0.id] == Int32(pair.key) }.map(\.height)
      .max()!
    precondition(after > before, "Native measured expansion did not grow row")
    toggle("Reverse records")
    settle()
    input("Jump to visible index", "0")
    click("Jump")
    settle()
    precondition(
      texts().contains { $0.hasPrefix("Row 999999:") }, "Reverse keyed source lost record")
    toggle("Even records only")
    settle()
    input("Jump to visible index", "0")
    click("Jump")
    settle()
    precondition(texts().contains { $0.hasPrefix("Row 999998:") }, "Filtered keyed source failed")
    let offset = list.logicalOffset
    #if os(macOS)
      list.contentView.scroll(
        to: CGPoint(x: 0, y: min(100, list.rows.bounds.height - list.contentView.bounds.height)))
    #else
      list.setContentOffset(CGPoint(x: 0, y: list.contentOffset.y + 80), animated: false)
    #endif
    settle()
    precondition(list.logicalOffset > offset, "Native scroll did not reach typed viewport bridge")
    print(
      "PASS: native variable rows million/reverse/filter/resize/expand/scroll; nodes=\(host.views.count)"
    )
  } else {
    let pair = host.kinds.first { $0.value == 8 }!
    let canvas = host.views[pair.key] as! NativeCanvas
    precondition(canvas.bounds.width > 100 && canvas.bounds.height > 50)
    click("Next data point")
    precondition(texts().contains { $0.hasPrefix("Month 5: revenue") })
    let scale = min(canvas.bounds.width / 800, canvas.bounds.height / 600)
    let point = CGPoint(
      x: (canvas.bounds.width - 800 * scale) / 2 + 110 * scale,
      y: (canvas.bounds.height - 600 * scale) / 2 + 200 * scale)
    canvas.pointer?(0, 1, point, 1, 0)
    canvas.pointer?(2, 1, point, 0, 0)
    precondition(
      texts().contains { $0.hasPrefix("Month 2: revenue") }, "Pointer viewBox conversion failed")
    toggle("Interactive chart")
    input("Drawing groups: 100, 1000 or 10000", "10000")
    click("Apply drawing load")
    precondition(canvas.drawing.commands.count > 70000)
    click("Shift retained scene")
    let context = CGContext(
      data: nil, width: 800, height: 600, bitsPerComponent: 8, bytesPerRow: 3200,
      space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
    context.translateBy(x: 0, y: 600)
    context.scaleBy(x: 1, y: -1)
    #if os(macOS)
      NSGraphicsContext.saveGraphicsState()
      NSGraphicsContext.current = NSGraphicsContext(cgContext: context, flipped: true)
      canvas.drawing.paint(context, bounds: CGRect(x: 0, y: 0, width: 800, height: 600))
      NSGraphicsContext.restoreGraphicsState()
    #else
      UIGraphicsPushContext(context)
      canvas.drawing.paint(context, bounds: CGRect(x: 0, y: 0, width: 800, height: 600))
      UIGraphicsPopContext()
    #endif
    let bytes = context.data!.assumingMemoryBound(to: UInt8.self)
    precondition((0..<800 * 600 * 4).contains { bytes[$0] > 0 && bytes[$0] < 255 })
    print("PASS: native drawing accessible actions/pointer/viewBox/10000groups/raster")
  }
  for (id, view) in host.views where [3, 4, 5].contains(host.kinds[id] ?? 0) {
    let frame = host.frames[id]!
    if host.parents[id].flatMap({ host.kinds[UInt32($0)] }) != 7 {
      precondition(
        frame.x >= (-1) && frame.x + frame.width <= Float(host.root.bounds.width) + 1,
        "Native control exceeds viewport")
    }
    _ = view
  }
}
