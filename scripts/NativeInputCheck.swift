import Foundation

#if os(macOS)
  import AppKit
#else
  import UIKit
#endif

@MainActor func interactionsNativeInputCheck(_ host: EidosHost) async throws {
  func require(_ condition: Bool, _ name: String) {
    if !condition {
      FileHandle.standardError.write(Data("FAIL InteractionCheck: \(name)\n".utf8))
      preconditionFailure(name)
    }
  }
  func wait(_ predicate: () -> Bool) async throws {
    for _ in 0..<300 {
      if predicate() { return }
      try await Task.sleep(nanoseconds: 10_000_000)
    }
    require(predicate(), "bounded native state wait")
  }
  func text(_ expected: String) -> Bool {
    host.views.values.contains { view in
      #if os(macOS)
        return (view as? NSTextField)?.stringValue == expected
      #else
        return (view as? UILabel)?.text == expected
      #endif
    }
  }
  #if os(macOS)
    let window = NSWindow(
      contentRect: NSRect(x: 0, y: 0, width: 800, height: 700), styleMask: [.titled],
      backing: .buffered, defer: false)
    window.isReleasedWhenClosed = false
    window.contentView = host.root
    host.resize(CGSize(width: 800, height: 700))
    defer {
      window.contentView = nil
      window.close()
    }
  #endif
  host.flush()
  guard let canvas = host.views.values.compactMap({ $0 as? NativeCanvas }).first else {
    require(false, "real Interaction Lab canvas exists")
    return
  }
  require(canvas.bounds.width > 0 && canvas.bounds.height > 0, "native canvas has layout")
  #if os(macOS)
    let point = canvas.convert(CGPoint(x: canvas.bounds.midX, y: canvas.bounds.midY), to: nil)
    guard
      let down = NSEvent.mouseEvent(
        with: .leftMouseDown, location: point, modifierFlags: [],
        timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: window.windowNumber,
        context: nil, eventNumber: 1, clickCount: 1, pressure: 1)
    else {
      require(false, "native NSEvent creation")
      return
    }
    canvas.mouseDown(with: down)
    try await wait { text("Active contacts: 1") }
    canvas.enabled = false
    try await wait { text("Active contacts: 0") }
    canvas.enabled = true
    // Queue stress is supplemental binary input admission, not a trackpad gesture qualification.
    host.applying = true
    for index in 1...300 {
      canvas.input.send(
        NativePointerSample(
          phase: 0, device: 2, contact: UInt64(index), time: ProcessInfo.processInfo.systemUptime,
          point: CGPoint(x: canvas.bounds.midX, y: canvas.bounds.midY)))
      canvas.input.send(
        NativePointerSample(
          phase: 2, device: 2, contact: UInt64(index), time: ProcessInfo.processInfo.systemUptime,
          point: CGPoint(x: canvas.bounds.midX, y: canvas.bounds.midY)))
    }
    host.applying = false
    host.flush()
    try await Task.sleep(nanoseconds: 100_000_000)
    require(text("Active contacts: 0"), "bounded queue never strands admitted contacts")
    require(host.close() == nil, "owned host teardown")
    print(
      "Eidos interactions PASS: native AppKit mouse event, real Rust contact state, disable cancellation; supplemental queue saturation; physical trackpad unverified"
    )
  #else
    // UIKit real touches are exercised by the per-app XCTest route; no fabricated UITouch.
    require(canvas.isMultipleTouchEnabled, "production UIKit canvas admits multiple native touches")
    let recognizers = canvas.gestureRecognizers ?? []
    let owned = recognizers.filter { $0.delegate === canvas.input }
    let diagnostic = recognizers.map {
      "\(type(of: $0)) state=\($0.state.rawValue) enabled=\($0.isEnabled) cancelsTouches=\($0.cancelsTouchesInView) owned=\($0.delegate === canvas.input)"
    }.joined(separator: "; ")
    FileHandle.standardError.write(Data(
      "UIKit recognizers: revision=\(canvas.input.revision) kinds=\(canvas.input.kinds) flags=\(canvas.input.flags); \(diagnostic)\n".utf8))
    require(owned.filter { $0 is UIPanGestureRecognizer }.count == 1,
      "exactly one owned native pan recognizer: \(diagnostic)")
    require(owned.filter { $0 is UIPinchGestureRecognizer }.count == 1,
      "exactly one owned native pinch recognizer: \(diagnostic)")
    require(owned.filter { $0 is UIRotationGestureRecognizer }.count == 1,
      "exactly one owned native rotation recognizer: \(diagnostic)")
    require(owned.filter { $0 is UILongPressGestureRecognizer }.count == 1,
      "exactly one owned native long-press recognizer: \(diagnostic)")
    require(owned.allSatisfy { !$0.cancelsTouchesInView },
      "owned recognizers preserve raw contact delivery")
    require(host.close() == nil, "UIKit coordinator teardown")
    print(
      "Eidos interactions PASS: UIKit native recognizer installation/lifecycle only; real touch recognition requires XCTest"
    )
  #endif
}
