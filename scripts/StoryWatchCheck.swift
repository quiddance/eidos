import AppKit

private final class RowTrackingEvent: NSEvent {
  var area: NSTrackingArea?
  override var trackingArea: NSTrackingArea? { area }
}

@MainActor func storyCheck(_ delegate: AppDelegate) async {
  let directory = URL(fileURLWithPath: ProcessInfo.processInfo.environment["EIDOS_STORY_DIR"]!)
  let window = delegate.window!
  let source = directory.appendingPathComponent("fixture/src/lib.rs")
  func expect(_ condition: Bool, _ name: String) {
    if !condition { print("FAIL: \(name)"); exit(1) }
  }
  func has(_ text: String) -> Bool {
    delegate.host.views.values.contains { ($0 as? NSTextField)?.stringValue == text }
  }
  func click(_ name: String) {
    let button = delegate.host.views.values.compactMap { $0 as? NSButton }.first { $0.title == name }
    expect(button != nil, "missing \(name)")
    button!.performClick(nil)
    delegate.host.layout()
  }
  func checkRow(_ name: String) {
    let root = delegate.host.root
    let button = delegate.host.views.values.compactMap { $0 as? NSButton }.first { $0.title == name }!
    let frame = button.convert(button.bounds, to: root.superview)
    expect(frame.width >= 192 && frame.height >= 32, "sidebar button shrank to its label")
    let event = RowTrackingEvent()
    event.area = button.trackingAreas.first {
      ($0.owner as? NSButton) === button && $0.options.contains(.mouseEnteredAndExited)
    }
    expect(event.area != nil, "missing hover tracking")
    let idle = button.layer?.backgroundColor
    button.mouseEntered(with: event)
    expect(button.layer?.backgroundColor != idle, "missing hover fill")
    button.mouseExited(with: event)
    expect(button.layer?.backgroundColor == idle, "stale hover fill")
    for x in [frame.minX + 6, frame.midX, frame.maxX - 6] {
      let point = NSPoint(x: x, y: frame.midY)
      expect(root.hitTest(point) === button, "row has a dead spot")
      let down = NSEvent.mouseEvent(
        with: .leftMouseDown, location: root.superview!.convert(point, to: nil),
        modifierFlags: [], timestamp: ProcessInfo.processInfo.systemUptime,
        windowNumber: window.windowNumber, context: nil, eventNumber: 1, clickCount: 1, pressure: 1)!
      let hit = button.cell!.hitTest(for: down, in: button.bounds, of: button)
      expect(hit.contains(.trackableArea), "button cell only tracks the title")
    }
  }
  func waitFor(_ text: String) async {
    for _ in 0..<250 {
      if has(text) { return }
      try? await Task.sleep(nanoseconds: 80_000_000)
    }
    expect(false, "missing \(text)")
  }
  func install(_ name: String) {
    try! Data(contentsOf: directory.appendingPathComponent(name)).write(to: source, options: .atomic)
  }
  let previous = { [weak host = delegate.host] in host }
  expect(window.appearance?.name == .aqua, "Day appearance")
  checkRow("Counter")
  click("Counter")
  checkRow("Counter")
  click("Busy")
  click("Increment")
  expect(has("Preview 7 · 10"), "initial tokens")
  try! Data(#"{"pad":{"$type":"number","$value":14}}"#.utf8)
    .write(to: directory.appendingPathComponent("tokens.json"), options: .atomic)
  await waitFor("Preview 7 · 14")
  expect(previous() === delegate.host, "token change remounted the preview")
  click("Night")
  expect(window.appearance?.name == .darkAqua, "Night appearance")
  click("Tokens")
  expect(has("pad") && !has("radius/card"), "inspector included unused tokens")
  try! Data("compile_error!(\"expected fixture failure\");".utf8).write(to: source, options: .atomic)
  try? await Task.sleep(nanoseconds: 1_500_000_000)
  expect(previous() === delegate.host && has("Preview 7 · 24"), "lost good preview on compile error")
  install("inserted")
  await waitFor("Inputs   /   Counter")
  expect(window.appearance?.name == .darkAqua, "theme lost on reload")
  expect(has("Preview 7 · 24") && has("pad"), "selection by name lost after inserting a group and variant")
  click("Guide")
  expect(has("Count button presses.") && has("Rust example"), "missing component guide")
  click("Design tokens")
  click("Corner radius")
  expect(has("radius/card") && !has("pad"), "token category filter")
  install("moved")
  await waitFor("radius/tile")
  expect(has("Design tokens   /   Corner radius") && !has("pad"), "lost token library navigation")
  click("Components")
  await waitFor("Changed 7 · 24")
  expect(delegate.window === window && previous() == nil, "window replaced or prior surface retained")
  expect(has("Moved   /   Renamed") && has("Count button presses."), "navigation or guide lost")
  click("Tokens")
  expect(has("pad"), "token inspector unavailable after reload")
  click("Increment")
  expect(has("Changed 8 · 24"), "new action did not run")
  install("removed")
  await waitFor("Added   /   Sibling")
  expect(delegate.window === window && has("Preview 0 · 24"), "removed component fallback")
  print("PASS: same window, token updates, failed build, moved component, variant, edits, theme, inspector and removal")
  NSApp.terminate(nil)
}
