import AppKit
import QuartzCore
import os

private let pacingLog = OSLog(subsystem: "dev.eidos.visible-pacing", category: .pointsOfInterest)
@available(macOS 14.0, *)
private weak var activePacing: VisiblePacing?

func pacingDrawBegin() -> CFTimeInterval {
  os_signpost(.begin, log: pacingLog, name: "NativeDraw")
  return CACurrentMediaTime()
}
func pacingDrawEnd(_ start: CFTimeInterval) {
  let end = CACurrentMediaTime()
  if #available(macOS 14.0, *) { activePacing?.recordDraw(start, end) }
  os_signpost(.end, log: pacingLog, name: "NativeDraw")
}
private func pacingArgument(_ name: String, _ fallback: String) -> String {
  let args = ProcessInfo.processInfo.arguments
  guard let index = args.firstIndex(of: name), index + 1 < args.count else { return fallback }
  return args[index + 1]
}
private final class PacingContainer: NSView { override var isFlipped: Bool { true } }
private final class VisibleBaselineCanvas: NSView {
  var phase = 0
  override var isFlipped: Bool { true }
  override func draw(_ dirtyRect: NSRect) {
    let start = pacingDrawBegin()
    defer { pacingDrawEnd(start) }
    baselinePaint(NSGraphicsContext.current!.cgContext, 100, phase)
  }
}

@available(macOS 14.0, *)
final class VisiblePacing: NSObject, NSApplicationDelegate {
  let window = NSWindow(
    contentRect: .zero, styleMask: [.titled, .closable], backing: .buffered, defer: false)
  let warmup = Int(pacingArgument("--warmup", "120"))!
  let samples = Int(pacingArgument("--samples", "600"))!
  let operations = ["scroll", "jump-small", "jump-million", "expand", "resize", "drawing"]
  var link: CADisplayLink?
  var composition: WindowComposition?
  var host: EidosHost?
  var baseline: BaselineList?
  private var canvas: VisibleBaselineCanvas?
  var listID: UInt32 = 0
  var caseIndex = -1
  var frame = 0
  var previousArrival: Double?
  var records: [[String: Any]] = []
  var draws: [[String: Any]] = []
  var cases: [[String: Any]] = []
  var screenID: CGDirectDisplayID = 0
  var screenMetadata: [String: Any] = [:]
  var eidos: Bool {
    caseIndex % 2 == (ProcessInfo.processInfo.arguments.contains("--reverse") ? 0 : 1)
  }
  var operation: String { operations[caseIndex / 2] }

  func applicationDidFinishLaunching(_ notification: Notification) {
    precondition(warmup >= 0 && samples > 1)
    guard
      let screen = NSScreen.screens.first(where: {
        CGDisplayIsBuiltin(
          ($0.deviceDescription[NSDeviceDescriptionKey("NSScreenNumber")] as! NSNumber).uint32Value)
          != 0
      })
    else { fatalError("A built-in display is required") }
    screenID =
      (screen.deviceDescription[NSDeviceDescriptionKey("NSScreenNumber")] as! NSNumber).uint32Value
    let mode = CGDisplayCopyDisplayMode(screenID)!
    screenMetadata = [
      "display_id": screenID, "built_in": true, "name": screen.localizedName,
      "maximum_frames_per_second": screen.maximumFramesPerSecond,
      "minimum_refresh_interval_seconds": screen.minimumRefreshInterval,
      "maximum_refresh_interval_seconds": screen.maximumRefreshInterval,
      "display_update_granularity_seconds": screen.displayUpdateGranularity,
      "mode_refresh_rate": mode.refreshRate,
      "mode_pixels": [mode.pixelWidth, mode.pixelHeight],
      "mode_logical_size": [mode.width, mode.height], "scale": screen.backingScaleFactor,
    ]
    precondition(screen.maximumFramesPerSecond >= 120, "Built-in screen does not advertise 120 Hz")
    activePacing = self
    window.level = .floating
    window.setFrameOrigin(screen.visibleFrame.origin)
    nextCase()
    NSApp.activate(ignoringOtherApps: true)
  }

  private func writeResult(_ captured: [String: Any]?) {
    var result: [String: Any] = [
      "schema_version": 1, "completed": true, "presentation_measured": false,
      "window_level": "floating for this bounded test only",
      "measurement_scope":
        "Visible window display-link callback cadence, elapsed update/apply/layout and native canvas draw callbacks. Neither callback nor draw proves presentation.",
      "requested_frame_rate": 120, "warmup": warmup, "samples": samples,
      "scroll_delta_logical_points": 4, "screen": screenMetadata, "cases": cases,
    ]
    if let captured = captured { result["composition_capture"] = captured }
    let output = URL(
      fileURLWithPath: pacingArgument("--output", "/private/tmp/eidos-visible-pacing.json"))
    try! JSONSerialization.data(withJSONObject: result, options: [.prettyPrinted, .sortedKeys])
      .write(to: output)
    NSApp.terminate(nil)
  }

  func nextCase() {
    link?.invalidate()
    link = nil
    host = nil
    baseline = nil
    canvas = nil
    window.contentView = nil
    caseIndex += 1
    if caseIndex == operations.count * 2 {
      if let composition = composition {
        Task { @MainActor in self.writeResult(await composition.stop()) }
      } else {
        writeResult(nil)
      }
      return
    }
    frame = 0
    previousArrival = nil
    records = []
    draws = []
    records.reserveCapacity(samples)
    draws.reserveCapacity(samples)
    let count = operation == "jump-small" ? 1000 : 1_000_000
    let size =
      operation == "drawing" ? CGSize(width: 800, height: 600) : CGSize(width: 360, height: 480)
    window.setContentSize(size)
    let container = PacingContainer(frame: CGRect(origin: .zero, size: size))
    window.contentView = container
    let content: NSView
    if eidos {
      host = benchmarkHost(operation == "drawing" ? 1 : 0, operation == "drawing" ? 100 : count)
      content = host!.root
      host!.layout()
      if operation != "drawing" { listID = host!.kinds.first { $0.value == 7 }!.key }
    } else if operation == "drawing" {
      canvas = VisibleBaselineCanvas(frame: CGRect(origin: .zero, size: size))
      content = canvas!
    } else {
      baseline = BaselineList(count)
      content = baseline!.root
      baseline!.layout()
    }
    content.autoresizingMask = []
    container.addSubview(content)
    let screen = NSScreen.screens.first {
      ($0.deviceDescription[NSDeviceDescriptionKey("NSScreenNumber")] as! NSNumber).uint32Value
        == screenID
    }!
    window.setFrameOrigin(
      CGPoint(
        x: screen.visibleFrame.midX - window.frame.width / 2,
        y: screen.visibleFrame.midY - window.frame.height / 2))
    window.title = "Eidos visible pacing: \(eidos ? "Eidos" : "native") \(operation)"
    window.makeKeyAndOrderFront(nil)
    if caseIndex == 0 && ProcessInfo.processInfo.arguments.contains("--capture-composition") {
      Task { @MainActor in
        do {
          composition = try await WindowComposition.start(window: window)
          startDisplayLink()
        } catch { requireVisible(false, "Own-window composition capture failed: \(error)") }
      }
    } else {
      startDisplayLink()
    }
  }

  private func startDisplayLink() {
    composition?.mark("case_begin \(eidos ? "eidos" : "native") \(operation)")
    os_signpost(
      .begin, log: pacingLog, name: "Workload", "%{public}@ %{public}@", eidos ? "eidos" : "native",
      operation)
    link = window.displayLink(target: self, selector: #selector(tick(_:)))
    link!.preferredFrameRateRange = CAFrameRateRange(minimum: 120, maximum: 120, preferred: 120)
    link!.add(to: .main, forMode: .common)
  }

  func recordDraw(_ start: Double, _ end: Double) {
    if frame > warmup && frame <= warmup + samples {
      draws.append([
        "latest_update_index": frame - warmup - 1, "start_seconds": start,
        "duration_ns": (end - start) * 1e9,
      ])
    }
  }

  private func requireVisible(_ condition: Bool, _ message: String) {
    if !condition {
      let detail =
        "Visible pacing failed: \(eidos ? "eidos" : "native") \(operation) frame=\(frame): \(message)\n"
      FileHandle.standardError.write(Data(detail.utf8))
      let partial: [String: Any] = [
        "completed": false, "presentation_measured": false, "failure": detail,
        "screen": screenMetadata, "completed_cases": cases,
        "current_case": [
          "implementation": eidos ? "eidos" : "native", "operation": operation,
          "frame": frame, "window_frame": NSStringFromRect(window.frame),
          "occlusion_state": window.occlusionState.rawValue,
          "callbacks": records, "canvas_draw_callbacks": draws,
        ],
      ]
      let path = pacingArgument("--output", "/private/tmp/eidos-visible-pacing.json")
      if let data = try? JSONSerialization.data(
        withJSONObject: partial, options: [.prettyPrinted, .sortedKeys])
      {
        try? data.write(to: URL(fileURLWithPath: path))
      }
      exit(2)
    }
  }

  @objc func tick(_ displayLink: CADisplayLink) {
    let arrival = CACurrentMediaTime()
    if operation == "resize" && frame > 0 {
      let width =
        host.map { ($0.views[listID] as! NativeVirtualList).contentView.bounds.width }
        ?? baseline!.root.bounds.width
      let expected: CGFloat = (frame - 1) % 2 == 0 ? 240 : 360
      requireVisible(
        abs(width - expected) < 1,
        "Previous viewport width \(width), expected \(expected)")
    }
    if frame >= warmup + samples {
      composition?.mark("measurement_end \(eidos ? "eidos" : "native") \(operation)")
      os_signpost(.end, log: pacingLog, name: "Measurement")
      os_signpost(.end, log: pacingLog, name: "Workload")
      cases.append([
        "implementation": eidos ? "eidos" : "native", "operation": operation,
        "records": operation == "drawing" ? 0 : operation == "jump-small" ? 1000 : 1_000_000,
        "drawing_groups": operation == "drawing" ? 100 : 0,
        "window_frame": NSStringFromRect(window.frame),
        "callbacks": records, "canvas_draw_callbacks": draws,
      ])
      displayLink.invalidate()
      DispatchQueue.main.async { self.nextCase() }
      return
    }
    let actualScreen =
      (window.screen!.deviceDescription[NSDeviceDescriptionKey("NSScreenNumber")] as! NSNumber)
      .uint32Value
    requireVisible(
      actualScreen == screenID && window.occlusionState.contains(.visible),
      "screen=\(actualScreen), expected=\(screenID), visible=\(window.isVisible), occlusion=\(window.occlusionState.rawValue)"
    )
    let expandedIndex = eidos && operation == "expand" ? firstVisibleIndex(host!, listID) : 0
    if frame == warmup {
      composition?.mark("measurement_begin \(eidos ? "eidos" : "native") \(operation)")
      os_signpost(
        .begin, log: pacingLog, name: "Measurement", "%{public}@ %{public}@",
        eidos ? "eidos" : "native", operation)
    }
    os_signpost(.begin, log: pacingLog, name: "FrameWork", "frame=%d", frame)
    let start = CACurrentMediaTime()
    autoreleasepool {
      if let host = host {
        switch operation {
        case "scroll":
          let list = host.views[listID] as! NativeVirtualList
          host.check(
            eidos_ui_scroll(
              host.app, listID, list.logicalOffset + 4,
              Float(list.contentView.bounds.width), 480))
        case "jump-small", "jump-million":
          precondition(
            benchAction(
              1,
              Double(operation == "jump-small" ? 1000 : 1_000_000) * (frame % 2 == 0 ? 0.75 : 0.25))
              == 1)
        case "expand": precondition(benchAction(2, Double(expandedIndex)) == 1)
        case "resize": precondition(benchAction(3, frame % 2 == 0 ? 240 : 360) == 1)
        default: precondition(benchAction(4, Double(frame % 2)) == 1)
        }
        host.flush()
        host.root.layoutSubtreeIfNeeded()
      } else if let baseline = baseline {
        if operation == "scroll" {
          baseline.offset += 4
          baseline.layout()
        } else {
          baseline.step(operation.hasPrefix("jump") ? 1 : operation == "expand" ? 2 : 3, frame)
        }
      } else {
        canvas!.phase = frame % 2
        canvas!.needsDisplay = true
      }
    }
    let end = CACurrentMediaTime()
    os_signpost(.end, log: pacingLog, name: "FrameWork", "frame=%d", frame)
    var viewportWidth: CGFloat = 800
    if operation != "drawing" {
      viewportWidth =
        host.map { ($0.views[listID] as! NativeVirtualList).contentView.bounds.width }
        ?? baseline!.root.bounds.width
      let expected: CGFloat = operation == "resize" && frame % 2 == 0 ? 240 : 360
      requireVisible(
        abs(viewportWidth - expected) < 1,
        "Current viewport width \(viewportWidth), expected \(expected)")
    }
    if frame >= warmup {
      let interval: Any
      if frame == warmup {
        interval = NSNull()
      } else {
        interval = previousArrival.map { (arrival - $0) * 1e9 as Any } ?? NSNull()
      }
      records.append([
        "frame_index": frame - warmup, "arrival_seconds": arrival,
        "arrival_interval_ns": interval,
        "display_link_timestamp_seconds": displayLink.timestamp,
        "target_timestamp_seconds": displayLink.targetTimestamp,
        "display_link_duration_ns": displayLink.duration * 1e9,
        "update_layout_ns": (end - start) * 1e9,
        "completion_after_target_ns": max(0, end - displayLink.targetTimestamp) * 1e9,
        "global_screen_last_display_update_seconds": window.screen!.lastDisplayUpdateTimestamp,
        "window_visible": true, "window_screen_id": actualScreen,
        "viewport_width": viewportWidth,
      ])
    }
    previousArrival = arrival
    frame += 1
  }
}
