import Foundation
#if os(macOS)
  import AppKit
  private typealias FixtureButton = NSButton
#else
  import UIKit
  private typealias FixtureButton = UIButton
#endif

@MainActor func checkCatalog(_ host: EidosHost) async {
  func label(_ view: NativeView) -> String {
    #if os(macOS)
      if let field = view as? NSTextField { return field.stringValue }
      if let button = view as? NSButton { return button.title }
    #else
      if let field = view as? UILabel { return field.text ?? "" }
      if let button = view as? UIButton { return button.currentTitle ?? "" }
    #endif
    return ""
  }
  func name(_ view: NativeView) -> String {
    #if os(macOS)
      return view.accessibilityLabel() ?? ""
    #else
      return view.accessibilityLabel ?? ""
    #endif
  }
  func has(_ text: String) -> Bool { host.views.values.contains { label($0) == text } }
  func button(_ text: String) -> FixtureButton? {
    host.views.values.compactMap { $0 as? FixtureButton }.first {
      label($0) == text || name($0) == text
    }
  }
  func press(_ button: FixtureButton) {
    #if os(macOS)
      _ = button.sendAction(button.action, to: button.target)
    #else
      button.sendActions(for: .touchUpInside)
    #endif
  }
  func require(_ ok: Bool, _ message: String) throws {
    if !ok { throw NSError(domain: "Catalog", code: 1, userInfo: [NSLocalizedDescriptionKey: message]) }
  }
  func wait(_ message: String, _ ready: () -> Bool) async throws {
    for _ in 0..<100 {
      if ready() { return }
      try await Task.sleep(nanoseconds: 20_000_000)
    }
    try require(false, message)
  }
  func tap(_ title: String) throws {
    guard let control = button(title) else { return try require(false, "Missing \(title)") }
    press(control)
  }
  enum Mark { case off, on, mixed }
  func marked(_ title: String, _ expected: Mark) -> Bool {
    guard let control = button(title) else { return false }
    #if os(macOS)
      switch expected {
      case .off: return control.state == .off
      case .on: return control.state == .on
      case .mixed: return control.state == .mixed && control.allowsMixedState
      }
    #else
      guard control.configuration?.image != nil else { return false }
      return control.accessibilityTraits.contains(.selected) == (expected == .on)
        && (control.accessibilityValue == "Mixed") == (expected == .mixed)
    #endif
  }
  func password(masked: Bool) -> Bool {
    #if os(macOS)
      let fields = host.views.values.compactMap { $0 as? NSTextField }.filter { $0.isEditable }
      return fields.count == 1 && (fields[0] is NSSecureTextField) == masked
        && fields[0].stringValue == "sample"
    #else
      let fields = host.views.values.compactMap { $0 as? UITextField }
      return fields.count == 1 && fields[0].isSecureTextEntry == masked && fields[0].text == "sample"
    #endif
  }
  let result: String
  do {
    let all = "Select all channels"
    try await wait("Initial selection") {
      marked("Standard", .on) && marked("Express", .off) && marked(all, .mixed)
        && marked("Email", .on) && marked("SMS", .off)
    }
    try tap("Express")
    try await wait("Radio selection") { marked("Standard", .off) && marked("Express", .on) }
    try tap(all)
    try await wait("Select all") { marked(all, .on) && marked("Email", .on) && marked("SMS", .on) }
    try tap(all)
    try await wait("Clear all") { marked(all, .off) && marked("Email", .off) && marked("SMS", .off) }
    try tap("SMS")
    try await wait("Mixed selection") { marked(all, .mixed) && marked("SMS", .on) }
    try require(password(masked: true), "Initial password mask")
    try tap("Show password")
    try await wait("Reveal") { password(masked: false) && button("Hide password") != nil }
    try tap("Hide password")
    try await wait("Mask again") { password(masked: true) }
    try tap("Pin")
    try await wait("Toggle on") { has("Pinned true visited false") }
    try tap("Help")
    try await wait("Follow link") { has("Pinned true visited true") }
    try tap("Pin")
    try await wait("Toggle off") { has("Pinned false visited true") }
    try require(has("Offline") && has("No network") && has("Waiting"), "Error message")
    try tap("Retry")
    try await wait("Retry action") { has("Retry sent") }
    result = "PASS: native catalog"
  } catch {
    result = "FAIL: \(error.localizedDescription)"
  }
  #if os(macOS)
    print(result)
  #else
    let status = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
    try! result.write(to: status.appendingPathComponent("result"), atomically: true, encoding: .utf8)
  #endif
  exit(result.hasPrefix("PASS") ? 0 : 1)
}
