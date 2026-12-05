import Foundation
#if os(macOS)
import AppKit
private final class OwnedShortcutTarget: NSView { override var acceptsFirstResponder: Bool { true } }
#else
import UIKit
private final class OwnedShortcutTarget: UIView {
  weak var component: EidosNativeComponent?
  override var canBecomeFirstResponder: Bool { true }
  override func becomeFirstResponder() -> Bool {
    let accepted = super.becomeFirstResponder()
    if accepted { component?.iosInputFocusChanged(true) }
    return accepted
  }
  override func resignFirstResponder() -> Bool {
    let accepted = super.resignFirstResponder()
    if accepted { component?.iosInputFocusChanged(false) }
    return accepted
  }
}
#endif

@MainActor func shortcutsCheck(_ host: EidosHost) async throws {
  func settle() async throws { try await Task.sleep(nanoseconds: 50_000_000) }
  func label(_ view: NativeView) -> String {
    #if os(macOS)
    if let field = view as? NSTextField { return field.stringValue }
    if let button = view as? NSButton { return button.title }
    #else
    if let field = view as? UILabel { return field.text ?? "" }
    if let button = view as? UIButton { return button.title(for: .normal) ?? "" }
    if let toggle = view as? NativeToggle { return toggle.label.text ?? "" }
    #endif
    return ""
  }
  func has(_ value: String) -> Bool { host.views.values.contains { label($0) == value } }
  func require(_ condition: Bool, _ name: String) {
    FileHandle.standardError.write(Data("SHORTCUT \(condition ? "PASS" : "FAIL") \(name): \(host.views.values.map(label).filter { $0.contains("actions:") }.sorted())\n".utf8))
    precondition(condition, name)
  }
  func click(_ title: String) {
    let view = host.views.values.first { label($0) == title }!
    #if os(macOS)
    (view as! NSButton).performClick(nil)
    #else
    if let toggle = view as? NativeToggle { toggle.control.isOn.toggle(); toggle.control.sendActions(for: .valueChanged) }
    else { (view as! UIButton).sendActions(for: .touchUpInside) }
    #endif
  }
  func ready() -> Bool {
    #if os(macOS)
    return NSApp.isActive && host.root.window?.isKeyWindow == true
    #else
    guard let window = host.root.window, window.isKeyWindow else { return false }
    return window.windowScene.map { $0.activationState == .foregroundActive } ?? (UIApplication.shared.applicationState == .active)
    #endif
  }
  let timeout: Double = CommandLine.arguments.contains("--wait-for-activation") ? 300 : 2
  let deadline = ProcessInfo.processInfo.systemUptime + timeout
  while !ready() && ProcessInfo.processInfo.systemUptime < deadline { try await settle() }
  guard ready() else {
    FileHandle.standardError.write(Data("SHORTCUT BLOCKED normal active/key readiness\n".utf8))
    throw NSError(domain: "EidosShortcutFixture", code: 2)
  }
  #if !os(macOS)
  var responder: UIResponder? = host.root
  while responder != nil && !(responder is UIViewController) { responder = responder?.next }
  let controller = responder as! UIViewController
  #endif
  func send(_ input: String, shift: Bool = false, extra: Bool = false, repeatKey: Bool = false) -> Bool {
    #if os(macOS)
    var flags: NSEvent.ModifierFlags = input == "escape" ? [] : [.command]
    if shift { flags.insert(.shift) }; if extra { flags.insert(.option) }
    let event = NSEvent.keyEvent(with: .keyDown, location: .zero, modifierFlags: flags, timestamp: 0,
      windowNumber: host.root.window!.windowNumber, context: nil, characters: input == "escape" ? "\u{1b}" : input,
      charactersIgnoringModifiers: input == "escape" ? "\u{1b}" : input, isARepeat: repeatKey,
      keyCode: input == "escape" ? 53 : input == "," ? 43 : input == "l" ? 37 : 40)!
    if input == "escape" { host.root.window!.sendEvent(event); return true }
    return host.root.window!.performKeyEquivalent(with: event)
    #else
    var flags: UIKeyModifierFlags = input == "escape" ? [] : [.command]
    if shift { flags.insert(.shift) }; if extra { flags.insert(.alternate) }
    let key = input == "escape" ? UIKeyCommand.inputEscape : input
    guard let command = controller.keyCommands?.first(where: { $0.input == key && $0.modifierFlags == flags && $0.propertyList != nil }),
      let action = command.action, let target = controller.target(forAction: action, withSender: command) as? UIResponder,
      target.canPerformAction(action, withSender: command) else { return false }
    // Resolve through the actual first-responder chain, not a direct fixture selector call.
    return UIApplication.shared.sendAction(action, to: nil, from: command, for: nil)
    #endif
  }
  click("Focus root editor"); try await settle()
  _ = send("k"); try await settle(); require(has("Root actions: 0"), "editing preserved by default")
  click("Allow shortcut in text input")
  require(send("k"), "native route accepts opt-in chord"); try await settle(); require(has("Root actions: 1"), "real Rust root action")
  #if !os(macOS)
  let valid = controller.keyCommands!.first { $0.input == "k" && $0.propertyList != nil }!
  let altered = UIKeyCommand(title: "Owned altered chord", image: nil, action: valid.action!, input: "x", modifierFlags: valid.modifierFlags,
    propertyList: valid.propertyList, alternates: [], discoverabilityTitle: nil, attributes: [], state: .off)
  require(!host.canPerformShortcut(altered), "altered command input rejected with same registration payload")
  host.performShortcut(altered); try await settle(); require(has("Root actions: 1"), "altered command cannot invoke action")
  #endif
  require(send(","), "native punctuation route"); try await settle(); require(has("Comma actions: 1"), "punctuation action")
  _ = send("k", extra: true); try await settle(); require(has("Root actions: 1"), "extra modifier rejected")
  #if os(macOS)
  let editor = host.root.window!.firstResponder as! NSTextView
  editor.setMarkedText("owned", selectedRange: NSRange(location: 0, length: 5), replacementRange: NSRange(location: NSNotFound, length: 0))
  #else
  let editor = host.views.values.compactMap { $0 as? UITextField }.first { $0.isFirstResponder }!
  editor.setMarkedText("owned", selectedRange: NSRange(location: 0, length: 5))
  #endif
  _ = send("k"); try await settle(); require(has("Root actions: 1"), "public marked-text composition blocks action")
  editor.unmarkText()
  require(send("k"), "queued original revision"); click("Use L instead of K")
  try await settle(); require(has("Root actions: 1"), "reactive rebind cancels queued old revision")
  _ = send("k"); try await settle(); require(has("Root actions: 1"), "old chord removed")
  require(send("l", repeatKey: true), "native repeat accepted"); try await settle(); require(has("Root actions: 2"), "new chord action")
  click("Enable root shortcut"); _ = send("l"); try await settle(); require(has("Root actions: 2"), "disabled registration")
  click("Enable root shortcut"); click("Focus nested editor"); try await settle()
  require(send("k"), "nested scope route"); try await settle(); require(has("Nested actions: 1") && has("Root actions: 2"), "nearest scope wins")
  require(send("escape"), "native Escape route"); try await settle(); require(!has("Nested actions: 1"), "Escape removes scope")
  click("Focus root editor"); try await settle()
  var accepted = 0
  for _ in 0..<65 { if send("l") { accepted += 1 } }
  require(accepted == 64, "bounded native invocation queue")
  try await settle(); require(has("Root actions: 66"), "bounded callbacks delivered")

  // Inject a native-only extension view into the real host to exercise conservative
  // custom responder classification and teardown; application shortcut state is real Rust.
  weak var owner = host
  var keyboard: EidosKeyboardState = .unknown
  var closeOnQuery = false
  let target = OwnedShortcutTarget(frame: CGRect(x: 0, y: 0, width: 120, height: 30))
  host.registry.register("fixture.shortcuts", version: 1) { _, _, _, _ in
    let component = EidosNativeComponent(view: target, update: { _ in }, measure: { _ in CGSize(width: 120, height: 30) },
      keyboardState: { if closeOnQuery { _ = owner?.close() }; return keyboard }, dispose: {})
    #if !os(macOS)
    target.component = component
    #endif
    return component
  }
  let name = Data("fixture.shortcuts".utf8)
  name.withUnsafeBytes { bytes in
    var command = EidosCommand(); command.op = 0; command.id = 900001; command.parent = 0; command.kind = 9
    command.native_extension = EidosExtension(name: EidosBytes(data: bytes.baseAddress!.assumingMemoryBound(to: UInt8.self), len: bytes.count), version: 1, properties: EidosBytes(data: nil, len: 0))
    host.create(command)
  }
  #if os(macOS)
  require(host.root.window!.makeFirstResponder(target), "owned custom responder focus")
  #else
  require(target.becomeFirstResponder(), "owned custom responder focus")
  #endif
  try await settle()
  require(!send("l"), "unknown custom responder suppressed")
  keyboard = .composing; require(!send("l"), "custom composition suppressed")
  keyboard = .navigation; require(send("l"), "custom navigation accepted")
  closeOnQuery = true
  _ = send("l")
  require(host.closed, "keyboard-state query closes host safely")
  try await settle()
  print("PASS: native shortcut routing, reactive scope, composition and teardown")
}
