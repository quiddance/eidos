#if os(macOS)
import AppKit
import ApplicationServices
import Foundation

struct PickerCheckError: Error, CustomStringConvertible {
  let description: String
  init(_ description: String) { self.description = description }
}
@MainActor func filePickerCheck(_ host: EidosHost) async throws {
  func labels() -> [String] {
    host.views.values.compactMap { view in
      if let text = view as? NSTextField { return text.stringValue }
      if let button = view as? NSButton { return button.title }
      return nil
    }
  }
  func click(_ title: String) throws {
    guard let button = host.views.values.compactMap({ $0 as? NSButton }).first(where: { $0.title == title }) else {
      throw PickerCheckError("Missing owned button")
    }
    button.performClick(nil)
  }
  func waitStatus(_ expected: String) async throws {
    for _ in 0..<100 {
      if labels().contains(where: { $0.contains(expected) }) { return }
      try await Task.sleep(nanoseconds: 30_000_000)
    }
    throw PickerCheckError("Rust callback did not report \(expected)")
  }
  func panel() async throws -> NSSavePanel {
    for _ in 0..<100 {
      if let panel = host.root.window?.attachedSheet as? NSSavePanel { return panel }
      try await Task.sleep(nanoseconds: 30_000_000)
    }
    throw PickerCheckError("Owned sheet is not exposed as NSSavePanel")
  }
  func waitDismissed() async throws {
    for _ in 0..<100 {
      if host.root.window?.attachedSheet == nil { return }
      try await Task.sleep(nanoseconds: 30_000_000)
    }
    throw PickerCheckError("Owned picker did not dismiss")
  }
  func attribute(_ element: AXUIElement, _ name: CFString) -> CFTypeRef? {
    AXUIElementSetMessagingTimeout(element, 0.25)
    var value: CFTypeRef?
    return AXUIElementCopyAttributeValue(element, name, &value) == .success ? value : nil
  }
  func focusedSheetField() -> AXUIElement? {
    let app = AXUIElementCreateApplication(getpid())
    guard let windows = attribute(app, kAXWindowsAttribute as CFString) as? [AXUIElement] else { return nil }
    var visited = 0
    func walk(_ element: AXUIElement, _ depth: Int, _ inSheet: Bool) -> AXUIElement? {
      visited += 1
      guard depth < 18, visited < 1200 else { return nil }
      let role = attribute(element, kAXRoleAttribute as CFString) as? String
      let inside = inSheet || role == kAXSheetRole
      if inside, role == kAXTextFieldRole,
        (attribute(element, kAXFocusedAttribute as CFString) as? Bool) == true { return element }
      for key in [kAXChildrenAttribute] {
        for child in (attribute(element, key as CFString) as? [AXUIElement]) ?? [] {
          if let found = walk(child, depth + 1, inside) { return found }
        }
      }
      return nil
    }
    for window in windows {
      if let result = walk(window, 0, false) { return result }
    }
    return nil
  }
  func key(_ panel: NSSavePanel, _ characters: String, _ code: UInt16, _ flags: NSEvent.ModifierFlags) throws {
    guard let event = NSEvent.keyEvent(with: .keyDown, location: .zero, modifierFlags: flags,
      timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: panel.windowNumber,
      context: nil, characters: characters, charactersIgnoringModifiers: characters,
      isARepeat: false, keyCode: code) else { throw PickerCheckError("Could not construct owned-panel key event") }
    panel.sendEvent(event)
  }
  func choose(_ panel: NSSavePanel, _ path: String, _ expected: URL) async throws {
    try key(panel, "G", 5, [.command, .shift])
    try await Task.sleep(nanoseconds: 200_000_000)
    guard let field = focusedSheetField() else { throw PickerCheckError("Per-app accessibility exposes no focused picker path field") }
    guard AXUIElementSetAttributeValue(field, kAXValueAttribute as CFString, path as CFString) == .success else {
      throw PickerCheckError("Per-app accessibility cannot set the owned picker path")
    }
    try key(panel, "\r", 36, [])
    for _ in 0..<100 {
      if panel.url?.standardizedFileURL == expected.standardizedFileURL {
        panel.ok(nil)
        return
      }
      try await Task.sleep(nanoseconds: 30_000_000)
    }
    throw PickerCheckError("Picker did not expose the exact owned target; acceptance skipped")
  }
  func checkClose() async throws {
    try click("Open file")
    _ = try await panel()
    guard let window = host.root.window else { throw PickerCheckError("Owned window vanished") }
    host.close()
    for _ in 0..<100 {
      if window.attachedSheet == nil {
        print("PICKER_STAGE close-with-active-picker PASS"); fflush(stdout)
        return
      }
      try await Task.sleep(nanoseconds: 30_000_000)
    }
    throw PickerCheckError("Closing the host did not dismiss its picker")
  }
  let environment = ProcessInfo.processInfo.environment
  guard let inputPath = environment["EIDOS_PICKER_INPUT"],
    let exportDirectory = environment["EIDOS_PICKER_EXPORT_DIRECTORY"],
    let exportName = environment["EIDOS_PICKER_EXPORT_NAME"] else { throw PickerCheckError("Missing owned fixture paths") }
  let input = URL(fileURLWithPath: inputPath)
  let output = URL(fileURLWithPath: exportDirectory).appendingPathComponent(exportName)
  let readableBefore = (try? Data(contentsOf: input)) != nil
  try click("Open file")
  let cancelled = try await panel()
  cancelled.cancel(nil)
  try await waitStatus("Cancelled")
  try await waitDismissed()
  print("PICKER_STAGE cancellation PASS"); fflush(stdout)
  if environment["EIDOS_PICKER_CLOSE_ONLY"] == "1" {
    try await checkClose()
    return
  }
  guard AXIsProcessTrusted() else {
    try await checkClose()
    throw PickerCheckError("Accessibility API is not trusted for this fixture process; positive selection skipped")
  }
  try click("Open file")
  let open = try await panel()
  do { try await choose(open, inputPath, input) }
  catch { open.cancel(nil); try await waitDismissed(); try await checkClose(); throw error }
  try await waitStatus("Opened 4096 bytes.")
  try await waitDismissed()
  guard let field = host.views.values.compactMap({ $0 as? NSTextField }).first(where: { $0.accessibilityLabel() == "Export filename" }) else {
    throw PickerCheckError("Missing export filename input")
  }
  field.stringValue = exportName
  host.controlTextDidChange(Notification(name: NSControl.textDidChangeNotification, object: field))
  try click("Export file")
  let save = try await panel()
  do { try await choose(save, exportDirectory, output) }
  catch { save.cancel(nil); try await waitDismissed(); try await checkClose(); throw error }
  try await waitStatus("File exported.")
  try await waitDismissed()
  print("PICKER_STAGE actual open/export PASS; preselection path readable: \(readableBefore)")
  print(readableBefore ? "PICKER_GRANT unverified: path already readable" : "PICKER_GRANT outside-container read succeeded only after native selection")
  fflush(stdout)
  try await checkClose()
}
#endif
