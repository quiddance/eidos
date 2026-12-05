import Foundation
#if os(macOS)
import AppKit
#else
import UIKit
private final class OwnedInputResponder: UIView {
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

@MainActor func focusCheck(_ host: EidosHost) async throws {
  func settle() async throws { try await Task.sleep(nanoseconds: 40_000_000) }
  func label(_ view: NativeView) -> String {
    #if os(macOS)
    if let text = view as? NSTextField { return text.stringValue }
    if let button = view as? NSButton { return button.title }
    #else
    if let text = view as? UILabel { return text.text ?? "" }
    if let button = view as? UIButton { return button.title(for: .normal) ?? "" }
    if let toggle = view as? NativeToggle { return toggle.label.text ?? "" }
    #endif
    return ""
  }
  func has(_ owner: EidosHost, _ text: String) -> Bool { owner.views.values.contains { label($0) == text } }
  func diagnostics(_ name: String, _ observedHost: EidosHost? = nil) {
    let currentHost = observedHost ?? host
    let statuses = currentHost.views.values.map(label).filter { $0.contains("focused:") || $0.contains("Action clicks:") }.sorted()
    #if os(macOS)
    let native = String(describing: currentHost.root.window?.firstResponder)
    let state = "active=\(NSApp.isActive) key=\(currentHost.root.window?.isKeyWindow == true) attached=\(currentHost.root.window != nil) responder=\(native)"
    #else
    func input(_ view: UIView) -> UIView? {
      if view.isFirstResponder { return view }
      for child in view.subviews { if let found = input(child) { return found } }
      return nil
    }
    let native = input(currentHost.root).map { String(describing: type(of: $0)) } ?? "none"
    let navigation = String(describing: UIFocusSystem.focusSystem(for: currentHost.root)?.focusedItem)
    let state = "application=\(UIApplication.shared.applicationState.rawValue) scene=\(String(describing: currentHost.root.window?.windowScene?.activationState)) key=\(currentHost.root.window?.isKeyWindow == true) attached=\(currentHost.root.window != nil) responder=\(native) navigation=\(navigation)"
    #endif
    FileHandle.standardError.write(Data("FOCUS \(name): \(state); \(statuses.joined(separator: " | "))\n".utf8))
  }
  func require(_ condition: Bool, _ name: String, _ observedHost: EidosHost? = nil) {
    if !condition { diagnostics("FAIL " + name, observedHost); preconditionFailure(name) }
    FileHandle.standardError.write(Data("FOCUS PASS \(name)\n".utf8))
  }
  func ready() -> Bool {
    #if os(macOS)
    return NSApp.isActive && host.root.window?.isKeyWindow == true
    #else
    guard let window = host.root.window, window.isKeyWindow else { return false }
    if let scene = window.windowScene { return scene.activationState == .foregroundActive }
    return UIApplication.shared.applicationState == .active
    #endif
  }
  func click(_ owner: EidosHost, _ title: String) {
    guard let view = owner.views.values.first(where: { label($0) == title }) else { diagnostics("FAIL missing \(title)", owner); preconditionFailure("Missing \(title)") }
    #if os(macOS)
    (view as! NSButton).performClick(nil)
    #else
    if let toggle = view as? NativeToggle { toggle.control.isOn.toggle(); toggle.control.sendActions(for: .valueChanged) }
    else { (view as! UIButton).sendActions(for: .touchUpInside) }
    #endif
  }
  let manualActivation = CommandLine.arguments.contains("--wait-for-activation")
  let waitSeconds: Double = manualActivation ? 300 : 2
  let deadline = ProcessInfo.processInfo.systemUptime + waitSeconds
  if manualActivation { diagnostics("WAITING for normal activation (up to 300 seconds)") }
  while !ready() && ProcessInfo.processInfo.systemUptime < deadline {
    let remaining = max(0, deadline - ProcessInfo.processInfo.systemUptime)
    try await Task.sleep(nanoseconds: UInt64(min(0.05, remaining) * 1_000_000_000))
  }
  guard ready() else {
    diagnostics("BLOCKED normal activation not ready")
    throw NSError(domain: "EidosFocusFixture", code: 2, userInfo: [NSLocalizedDescriptionKey: "Normal activation refused or not ready within \(Int(waitSeconds)) seconds"])
  }
  diagnostics("READY")
  try await settle()
  click(host, "Focus name"); try await settle()
  require(has(host, "Name focused: true"), "real Rust name request")
  click(host, "Focus notes"); try await settle()
  require(has(host, "Notes focused: true") && has(host, "Name focused: false"), "shared editor transition")
  let nameID = host.kinds.filter { $0.value == 4 }.keys.sorted().first!
  #if os(macOS)
  let nativeName = host.views[nameID] as! NSControl
  #else
  let nativeName = host.views[nameID] as! UIControl
  #endif
  nativeName.isEnabled = false
  click(host, "Focus name"); try await settle()
  require(has(host, "Name focused: false") && has(host, "Notes focused: true"), "native disabled control refused")
  nativeName.isEnabled = true
  click(host, "Enable name field"); click(host, "Focus name"); try await settle()
  require(has(host, "Name focused: false") && has(host, "Notes focused: true"), "disabled request refused")
  click(host, "Enable name field")
  click(host, "Focus name"); click(host, "Focus notes"); try await settle()
  require(has(host, "Notes focused: true") && has(host, "Name focused: false"), "last request wins")
  click(host, "Focus conditional"); click(host, "Remove conditional target"); try await settle()
  require(!has(host, "Conditional focused: true") && !has(host, "Conditional focused: false"), "unmounted pending request")
  func nativeFocused(_ view: NativeView) -> Bool {
    #if os(macOS)
    if view.window?.firstResponder === view { return true }
    if let control = view as? NSControl, let editor = control.currentEditor() { return view.window?.firstResponder === editor }
    return false
    #else
    return view.isFirstResponder || view.isFocused || view.subviews.contains(where: nativeFocused)
    #endif
  }
  click(host, "Focus level"); try await settle()
  let slider = host.components.values.first { $0.view is BuiltinSlider }!.view
  require(has(host, "Level focused: \(nativeFocused(slider))"), "slider native ownership matches Rust")
  click(host, "Focus mode"); try await settle()
  let choice = host.components.values.first { $0.view is BuiltinChoice }!.view
  require(has(host, "Mode focused: \(nativeFocused(choice))"), "choice native ownership matches Rust")
  require(has(host, "Action clicks: 0"), "focus never invokes action")
  #if os(macOS)
  let window = host.root.window!
  #else
  let parent = host.root.superview!
  let frame = host.root.frame
  #endif
  click(host, "Focus name")
  require(host.close() == nil, "queued request then close")
  try await settle()

  // A real Rust extension element whose native editor is inside a compound view.
  let registry = EidosNativeRegistry()
  weak var closingHost: EidosHost?
  var closeOnRequest = false
  var closeCallbacks = 0
  registry.register("dev.eidos.choice", version: 1) { _, _, _, _ in
    #if os(macOS)
    let wrapper = NSView(); let editor = NSTextField(string: "Owned compound editor")
    #else
    let wrapper = UIView(); let editor = OwnedInputResponder()
    #endif
    wrapper.addSubview(editor); editor.frame = CGRect(x: 0, y: 0, width: 200, height: 30)
    let component = EidosNativeComponent(view: wrapper, update: { _ in }, measure: { _ in CGSize(width: 200, height: 30) }, requestFocus: {
      if closeOnRequest { closeCallbacks += 1; _ = closingHost?.close(); return false }
      return requestNativeFocus(editor)
    }, dispose: {})
    #if !os(macOS)
    editor.component = component
    component.iosInputFocusChanged(true)
    precondition(component.iosInputFocused, "custom state retained before host observation")
    component.iosInputFocusChanged(false)
    #endif
    return component
  }
  let embedded = EidosHost(application: eidos_app_create()!, registry: registry)
  closingHost = embedded
  #if os(macOS)
  window.contentView = embedded.root
  #else
  embedded.root.frame = frame; parent.addSubview(embedded.root)
  #endif
  embedded.layout(); try await settle()
  click(embedded, "Focus mode"); try await settle()
  require(has(embedded, "Mode focused: true"), "compound extension editor owner", embedded)
  click(embedded, "Focus notes"); try await settle()
  require(has(embedded, "Mode focused: false") && has(embedded, "Notes focused: true"), "compound editor loss", embedded)
  closeOnRequest = true
  click(embedded, "Focus mode")
  try await settle()
  require(embedded.closed && closeCallbacks == 1, "custom focus hook closes host without post-close bridge use", embedded)
  try await settle()
  print("PASS: native focus requests, observation, disabled, removal, compound extensions and close")
}
