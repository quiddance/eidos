import AppKit
import QuartzCore

@_silgen_name("eidos_bench_config") func benchConfig(_ kind: UInt32, _ count: UInt64) -> Int32

// Only the generated benchmark host reads these fields.
enum ResizeProbe {
  static var reuse = false
  static var measurements = 0
  static var hits = 0
}

@available(macOS 14.0, *)
final class ResizeBenchmark: NSObject, NSApplicationDelegate {
  let output = URL(fileURLWithPath: CommandLine.arguments[1])
  let labels = Int(CommandLine.arguments[2])!
  let samples = Int(CommandLine.arguments[3])!
  let warmup = 40
  let modes = [false, true, true, false]
  let window = NSWindow(
    contentRect: NSRect(x: 0, y: 0, width: 800, height: 600), styleMask: [.titled, .resizable],
    backing: .buffered, defer: false)
  var host: EidosHost!
  var trial = 0
  var tickIndex = 0
  var previous = 0.0
  var trials = [[String: Any]]()
  var rows = [[String: Double]]()
  var reference = [Int: [CGRect]]()
  var ids = [UInt32]()
  var label: NSTextField!

  func applicationDidFinishLaunching(_ notification: Notification) {
    let screen = NSScreen.screens.max { $0.maximumFramesPerSecond < $1.maximumFramesPerSecond }!
    window.setFrameOrigin(
      CGPoint(x: screen.visibleFrame.midX - 400, y: screen.visibleFrame.midY - 300))
    window.title = "Eidos • Multiline resize"
    window.ignoresMouseEvents = true
    window.level = .floating
    window.orderFrontRegardless()
    start()
  }

  func start() {
    ResizeProbe.reuse = modes[trial]
    precondition(benchConfig(2, UInt64(labels)) == 1)
    host = EidosHost()
    window.setContentSize(CGSize(width: 800, height: 600))
    window.contentView = host.root
    host.lifecycle(0)
    host.layout()
    ids = host.views.keys.sorted()
    let fields = ids.compactMap { host.views[$0] as? NSTextField }
    precondition(fields.count == labels)
    label = fields.first!
    rows = []
    rows.reserveCapacity(samples)
    tickIndex = 0
    let link = window.displayLink(target: self, selector: #selector(tick(_:)))
    link.preferredFrameRateRange = CAFrameRateRange(minimum: 120, maximum: 120, preferred: 120)
    link.add(to: .main, forMode: .common)
  }

  @objc func tick(_ link: CADisplayLink) {
    let arrival = CACurrentMediaTime()
    if tickIndex == warmup + samples {
      link.invalidate()
      finish()
      return
    }
    let width = 640 + abs(tickIndex % 80 - 40) * 4
    ResizeProbe.measurements = 0
    ResizeProbe.hits = 0
    let start = CACurrentMediaTime()
    window.setContentSize(CGSize(width: width, height: 600))
    let resized = CACurrentMediaTime()
    host.layout()
    let laidOut = CACurrentMediaTime()
    host.root.layoutSubtreeIfNeeded()
    let end = CACurrentMediaTime()
    if tickIndex >= warmup {
      precondition(window.occlusionState.contains(.visible))
      precondition(label.frame.width == CGFloat(width))
      let frames = ids.map { host.views[$0]!.frame }
      if let expected = reference[width] {
        precondition(expected == frames, "Native frames changed at width \(width)")
      } else {
        precondition(trial == 0)
        reference[width] = frames
      }
      var row: [String: Double] = [
        "width": Double(width), "labelHeight": Double(label.frame.height),
        "measurements": Double(ResizeProbe.measurements), "hits": Double(ResizeProbe.hits),
      ]
      row["windowMs"] = (resized - start) * 1000
      row["hostMs"] = (laidOut - resized) * 1000
      row["appKitMs"] = (end - laidOut) * 1000
      row["totalMs"] = (end - start) * 1000
      row["intervalMs"] = (arrival - previous) * 1000
      row["lateMs"] = max(0, end - link.targetTimestamp) * 1000
      rows.append(row)
    }
    previous = arrival
    tickIndex += 1
  }

  func finish() {
    trials.append(["reuse": modes[trial], "rows": rows])
    window.contentView = nil
    label = nil
    precondition(host.close() == nil)
    host = nil
    trial += 1
    if trial < modes.count {
      DispatchQueue.main.async { self.start() }
      return
    }
    let result: [String: Any] = [
      "labels": labels, "samples": samples, "warmup": warmup, "trials": trials,
      "verifiedWidths": reference.count, "nativeViews": ids.count,
      "maxHz": window.screen!.maximumFramesPerSecond, "scale": window.backingScaleFactor,
      "os": ProcessInfo.processInfo.operatingSystemVersionString,
    ]
    try! JSONSerialization.data(withJSONObject: result).write(to: output, options: .atomic)
    exit(0)
  }
}

if #available(macOS 14.0, *) {
  let app = NSApplication.shared
  let runner = ResizeBenchmark()
  app.delegate = runner
  app.setActivationPolicy(.accessory)
  app.run()
} else {
  fatalError("Window display links require macOS 14 or newer")
}
