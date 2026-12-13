import AppKit
import QuartzCore

private let warmup = 20
private let samples = 120

// The standalone AppKit reference measures each wrapping field once per width.
private final class NativeList: NSScrollView {
  private let document = FlippedView()
  let labels = (0..<60).map { index in
    let label = NSTextField(labelWithString: String(format: "Report %03d / revision 000000. The latest measurements cover layout, input handling and changes to visible rows. Each label wraps across multiple lines as the window narrows. The next sample tracks changes across all visible items.\nDetails for this entry include the sample period, the current value and the previous reading.", index))
    label.lineBreakMode = .byWordWrapping
    label.maximumNumberOfLines = 0
    return label
  }

  override init(frame: NSRect) {
    super.init(frame: frame)
    hasVerticalScroller = true
    drawsBackground = false
    documentView = document
    for label in labels { document.addSubview(label) }
  }
  required init?(coder: NSCoder) { fatalError() }

  func arrange(_ width: CGFloat) {
    frame.size.width = width
    var y: CGFloat = 0
    let bounds = NSRect(x: 0, y: 0, width: width, height: .greatestFiniteMagnitude)
    for label in labels {
      let height = label.cell!.cellSize(forBounds: bounds).height
      label.frame = NSRect(x: 0, y: y, width: width, height: height)
      y += height
    }
    document.frame.size = NSSize(width: width, height: y)
  }
}

@available(macOS 14.0, *)
@MainActor private final class SurfaceRunner: NSObject, NSApplicationDelegate {
  private let window = NSWindow(
    contentRect: NSRect(x: 0, y: 0, width: 1080, height: 720),
    styleMask: [.titled], backing: .buffered, defer: false)
  private let container = FlippedView()
  private let query = NSSearchField(frame: NSRect(x: 20, y: 60, width: 200, height: 28))
  private let button = NSButton(title: "Show all", target: nil, action: nil)
  private var host: EidosHost?
  private var list: NativeList?
  private var rowIDs = [UInt32: ObjectIdentifier]()
  private var link: CADisplayLink!
  private var output: FileHandle!
  private var run = 0
  private var frame = 0
  private var previous: UInt64 = 0
  private var ns = [UInt64](), gap = [UInt64](), late = [UInt64]()
  private var native: Bool { run == 16 }
  private var embedded: Bool { run >= 8 && !native }
  private var kind: Int { native ? 2 : run % 8 }
  private var origin: CGPoint { embedded ? CGPoint(x: 250, y: 60) : .zero }

  func applicationDidFinishLaunching(_ notification: Notification) {
    let path = URL(fileURLWithPath: CommandLine.arguments[1])
    try! Data().write(to: path, options: .atomic)
    output = try! FileHandle(forWritingTo: path)
    ns.reserveCapacity(samples)
    gap.reserveCapacity(samples)
    late.reserveCapacity(samples)
    query.stringValue = "Shared project"
    button.frame = NSRect(x: 20, y: 110, width: 140, height: 32)
    window.title = "Eidos surface benchmark"
    window.ignoresMouseEvents = true
    window.level = .floating
    window.center()
    window.contentView!.addSubview(container)
    window.orderFrontRegardless()
    prepare()
    link = window.displayLink(target: self, selector: #selector(tick(_:)))
    link.preferredFrameRateRange = CAFrameRateRange(minimum: 120, maximum: 120, preferred: 120)
    link.add(to: .main, forMode: .common)
    DispatchQueue.global().asyncAfter(deadline: .now() + 240) { exit(124) }
  }

  private func prepare() {
    frame = 0
    ns.removeAll(keepingCapacity: true)
    gap.removeAll(keepingCapacity: true)
    late.removeAll(keepingCapacity: true)
    container.frame = embedded ? window.contentView!.bounds : NSRect(x: 140, y: 60, width: 800, height: 600)
    if embedded && query.superview == nil {
      container.addSubview(query)
      container.addSubview(button)
    }
    let rect = CGRect(origin: origin, size: CGSize(width: 800, height: 600))
    if native {
      query.removeFromSuperview()
      button.removeFromSuperview()
      let scroll = NativeList(frame: rect)
      container.addSubview(scroll)
      scroll.arrange(800)
      list = scroll
    } else {
      let surface = EidosHost(application: perf_create(UInt32(kind))!, registry: EidosNativeRegistry())
      host = surface
      surface.root.frame = rect
      container.addSubview(surface.root)
      surface.lifecycle(UInt32(EIDOS_LAUNCH))
      surface.flush()
      if kind == 3 { rowIDs = surface.views.mapValues(ObjectIdentifier.init) }
      precondition(surface.views.count == [1002, 502, 63, 204, 61, 2, 2, 103][kind])
    }
    container.layoutSubtreeIfNeeded()
  }

  @objc private func tick(_ link: CADisplayLink) {
    let arrival = DispatchTime.now().uptimeNanoseconds
    let spacing = arrival - previous
    previous = arrival
    let width: CGFloat = kind == 2 ? CGFloat(640 + abs(frame % 80 - 40) * 4) : 800
    let start = DispatchTime.now().uptimeNanoseconds
    if let host {
      if kind == 2 {
        host.root.frame.size.width = width
      } else if kind == 6 {
        precondition(perf_drag(host.app, frame == 0 ? 0 : 1, UInt32(frame)) == 1)
      } else {
        _ = perf_tick(UInt32(frame))
      }
      host.flush()
    } else {
      list!.arrange(width)
    }
    container.layoutSubtreeIfNeeded()
    let end = DispatchTime.now().uptimeNanoseconds
    // Deadline slack is based on callback completion. It cannot establish physical scanout.
    let lateness = max(0, CACurrentMediaTime() - link.targetTimestamp)
    if frame >= warmup {
      ns.append(end - start)
      gap.append(spacing)
      late.append(UInt64(lateness * 1e9))
    }
    verify(width)
    frame += 1
    if frame == warmup + samples { finish() }
  }

  private func verify(_ width: CGFloat) {
    if frame >= warmup { precondition(window.occlusionState.contains(.visible)) }
    if embedded {
      precondition(query.superview === container && button.superview === container)
      precondition(query.stringValue == "Shared project" && button.title == "Show all")
      precondition(query.frame.maxX < origin.x && button.frame.maxX < origin.x)
    }
    if let host {
      precondition(host.root.window != nil && host.root.frame.origin == origin)
      precondition(host.root.bounds.size == CGSize(width: width, height: 600))
      switch kind {
      case 0:
        if frame == 0 { precondition((host.views[2] as? NSTextField)?.stringValue == "001") }
      case 1:
        precondition(abs(host.views[2]!.alphaValue - CGFloat(0.2 + 0.75 * (1 - abs(Double(frame) / 120 - 1)))) < 0.001)
      case 2:
        precondition(host.views[3]?.frame.width == width)
      case 3:
        precondition(rowIDs == host.views.mapValues(ObjectIdentifier.init))
      case 4:
        if frame == warmup { precondition(host.views[2]!.frame.minX > 0) }
      case 5:
        precondition(host.views.count == (frame.isMultiple(of: 2) ? 104 : 2))
      case 6:
        let canvas = host.views[1] as! NativeCanvas
        let x = CGFloat(160 + 135 * sin(Float(frame) * 0.055)) - 12
        precondition(abs(canvas.drawing.commands[1].args[0] - x) < 0.01)
      case 7:
        if frame == 0 { precondition((host.views[3] as? NSTextField)?.stringValue.contains("revision 000001") == true) }
      default: break
      }
    } else {
      precondition(list!.labels.last!.frame.width == width && list!.documentView!.frame.height > 600)
    }
  }

  private func finish() {
    let record: [String: Any] = [
      "kind": kind, "embedded": embedded, "native": native,
      "ns": ns, "gap": gap, "late": late,
      "requestedHz": 120, "maxHz": window.screen!.maximumFramesPerSecond,
      "scale": window.backingScaleFactor, "warmup": warmup
    ]
    var data = try! JSONSerialization.data(withJSONObject: record)
    data.append(10)
    try! output.write(contentsOf: data)
    if let host {
      if kind == 6 { precondition(perf_drag(host.app, 2, UInt32(frame)) == 1) }
      precondition(host.close() == nil)
      self.host = nil
    }
    run += 1
    if run < 17 { prepare() }
    else {
      link.invalidate()
      try! output.close()
      window.orderOut(nil)
      exit(0)
    }
  }
}

if #available(macOS 14.0, *) {
  precondition(CommandLine.arguments.count == 2, "Expected a JSONL output path")
  MainActor.assumeIsolated {
    let application = NSApplication.shared
    let delegate = SurfaceRunner()
    application.delegate = delegate
    application.setActivationPolicy(.accessory)
    withExtendedLifetime(delegate) { application.run() }
  }
} else {
  fatalError("Window display links require macOS 14 or newer")
}
