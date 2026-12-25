import Foundation
import QuartzCore

// Link the native Folio renderer only in this optional benchmark. Keep the
// canvas library independent of application code and browser profiles.
@main @MainActor
struct FolioSurfaceBench {
  static func board(_ count: Int) throws -> Data {
    let columns = count == 1000 ? 40 : 100
    var rectangles = [[String: Any]]()
    var connectors = [[String: Any]]()
    var notes = [String: String]()
    var marks = [String: String]()
    for i in 0..<count {
      let id = i + 1
      rectangles.append([
        "id": id, "origin": [i % columns * 180 + 12, i / columns * 120 + 12], "size": [140, 96],
      ])
      notes[String(id)] = "Item \(id)"
      switch i % 4 {
      case 1: marks[String(id)] = "rectangle"
      case 2: marks[String(id)] = "diamond"
      case 3: marks[String(id)] = "ellipse"
      default: break
      }
      if i.isMultiple(of: 2) {
        connectors.append([
          "id": count + id,
          "start": ["rect": id, "side": "right"],
          "end": ["rect": id + 1, "side": "left"],
        ])
      }
    }
    return try JSONSerialization.data(withJSONObject: [
      "version": 3, "notes": notes, "marks": marks,
      "drawing": ["version": 1, "rectangles": rectangles, "connectors": connectors],
    ])
  }

  static func main() throws {
    guard CommandLine.arguments.count == 2,
      let count = Int(CommandLine.arguments[1]), [1000, 10000].contains(count)
    else { fatalError("Pass 1000 or 10000") }
    let data = try autoreleasepool { try board(count) }
    guard let document = data.withUnsafeBytes({
      aven_folio_open($0.bindMemory(to: UInt8.self).baseAddress, $0.count)
    }) else { fatalError("Cannot open fixture") }
    defer { aven_folio_close(document) }
    let layer = CALayer()
    let surface = CanvasSurface(detach: aven_folio_detach)
    defer { surface.close() }

    func input(_ event: FolioEvent, _ x: Double, _ y: Double, _ factor: Double = 0) {
      precondition(aven_folio_event(document, event, x, y, factor, nil, 0) != 0)
    }

    func page() -> Data {
      var count = 0
      guard let bytes = aven_folio_live_page(document, &count) else { fatalError("Missing page") }
      return Data(bytes: bytes, count: count)
    }

    // No readback or window. An occluded drawable can skip presentation.
    func draw(_ width: Double, _ scale: Double) {
      let bounds = CGRect(x: 0, y: 0, width: width, height: 640)
      guard let frame = surface.prepare(in: layer, bounds: bounds, scale: scale, attach: aven_folio_attach)
      else { fatalError("Cannot attach Metal layer") }
      precondition(frame.width == UInt16(width * scale) && frame.height == UInt16(640 * scale))
      input(FolioSize, width, 640)
      precondition(aven_folio_draw(document, frame.renderer, frame.width, frame.height, frame.scale))
    }

    func run(_ name: String, _ work: (Int) -> Void) {
      for i in 0..<10 { autoreleasepool { work(i) } }
      var times = [UInt64]()
      for i in 0..<60 {
        let start = DispatchTime.now().uptimeNanoseconds
        autoreleasepool { work(i) }
        times.append(DispatchTime.now().uptimeNanoseconds - start)
      }
      let sorted = times.sorted()
      print("\(name) median_ns=\(sorted[29]) p95_ns=\(sorted[56])")
      print("ns", times.map(String.init).joined(separator: ","))
    }

    draw(960, 1)
    let original = page()
    // Batch dispatch so the clock can resolve even a cheap camera update.
    run("1000-pan-events") { _ in
      for _ in 0..<500 {
        input(FolioPan, -4, 0)
        input(FolioPan, 4, 0)
      }
    }
    run("pan-1x") { i in
      input(FolioPan, i % 2 == 0 ? -4 : 4, 0)
      draw(960, 1)
    }
    run("resize-2x") { i in draw(960 + Double(i % 10) * 8, 2) }
    input(FolioBegin, 70, 50)
    run("drag-2x") { i in
      input(FolioMove, 70 + Double(i), 50)
      draw(960, 2)
    }
    precondition(page() != original, "Missing drag preview")
    input(FolioCancel, 0, 0)
    precondition(page() == original, "Cancelled drag changed the board")
    input(FolioClearSelection, 0, 0)
    input(FolioZoom, 0, 0, 0.25)
    run("quarter-zoom-1x") { i in
      input(FolioPan, i % 2 == 0 ? -4 : 4, 0)
      draw(960, 1)
    }
    input(FolioZoom, 0, 0, 4)
    surface.close()
    draw(960, 1)
    var origin = [0.0, 0.0]
    precondition(aven_folio_world(document, &origin) && origin == [0, 0])
  }
}
