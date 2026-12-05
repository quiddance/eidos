import Foundation
#if os(macOS)
  import AppKit
#else
  import UIKit
#endif

// Run inside the generated application's own UI-test host.
@MainActor func systemServicesAdapterCheck(_ host: EidosHost) async {
  precondition(SystemServices.validKey("prefs.theme-1"))
  for key in ["", "../key", "a/b", "é", String(repeating: "a", count: 129)] {
    precondition(!SystemServices.validKey(key))
  }
  precondition(SystemServices.validURL("https://example.invalid/path") != nil)
  for url in ["", "relative/path", "https://example.invalid/\n", String(repeating: "a", count: 8193)] {
    precondition(SystemServices.validURL(url) == nil)
  }
  let key = "eidos.test." + UUID().uuidString
  let preferences = UserDefaults.standard
  precondition(preferences.object(forKey: key) == nil)
  defer { preferences.removeObject(forKey: key) }
  let adapter = SystemServices(host: host)
  func write(_ id: UInt32) {
    let first = Data(key.utf8), second = Data("must-not-persist".utf8)
    first.withUnsafeBytes { a in
      second.withUnsafeBytes { b in
        var request = EidosCommand()
        request.op = 9
        request.id = id
        request.kind = 5
        request.text = EidosBytes(data: a.bindMemory(to: UInt8.self).baseAddress, len: a.count)
        request.label = EidosBytes(data: b.bindMemory(to: UInt8.self).baseAddress, len: b.count)
        adapter.command(request)
      }
    }
  }
  write(UInt32.max)
  var cancel = EidosCommand()
  cancel.op = 10
  cancel.id = UInt32.max
  adapter.command(cancel)
  write(UInt32.max - 1)
  adapter.close()
  try? await Task.sleep(nanoseconds: 100_000_000)
  precondition(preferences.object(forKey: key) == nil, "Cancelled service wrote preferences")
  print("PASS: system service validation and cancellation")
  fflush(stdout)
}

@MainActor func systemServicesIntegrationCheck(_ original: EidosHost) async {
  await systemServicesAdapterCheck(original)
  var host = original
  func label(_ view: NativeView) -> String {
    #if os(macOS)
      if let field = view as? NSTextField { return field.stringValue }
      if let button = view as? NSButton { return button.title }
    #else
      if let field = view as? UILabel { return field.text ?? "" }
      if let button = view as? UIButton { return button.title(for: .normal) ?? "" }
    #endif
    return ""
  }
  func has(_ text: String) -> Bool { host.views.values.contains { label($0).contains(text) } }
  func click(_ title: String) {
    guard let control = host.views.values.first(where: { label($0) == title }) else {
      fatalError("Missing service button: \(title)")
    }
    #if os(macOS)
      (control as! NSButton).performClick(nil)
    #else
      (control as! UIButton).sendActions(for: .touchUpInside)
    #endif
  }
  func edit(_ title: String, _ value: String) {
    #if os(macOS)
      let input = host.views.values.compactMap { $0 as? NSTextField }.first { $0.accessibilityLabel() == title }!
      input.stringValue = value
      host.controlTextDidChange(Notification(name: NSControl.textDidChangeNotification, object: input))
    #else
      let input = host.views.values.compactMap { $0 as? UITextField }.first { $0.accessibilityLabel == title }!
      input.text = value
      input.sendActions(for: .editingChanged)
    #endif
  }
  func wait(_ expected: String) async {
    for _ in 0..<100 {
      if has(expected) { return }
      try? await Task.sleep(nanoseconds: 20_000_000)
    }
    preconditionFailure("Missing service outcome: \(expected)")
  }
  let key = "eidos.integration." + UUID().uuidString
  defer {
    UserDefaults.standard.removeObject(forKey: key)
    if host !== original { host.close() }
  }
  click("Check capabilities")
  // The request runs first; its reply must wait if a nested native loop has a batch open.
  DispatchQueue.main.async { host.pumping = true; host.applying = true }
  try? await Task.sleep(nanoseconds: 100_000_000)
  precondition(has("Waiting for the system…"), "Service reply entered an applying batch")
  host.applying = false
  host.pumping = false
  host.services.resume()
  await wait("WritePreference: true")
  edit("Preference key", key)
  edit("Preference value", "owned-π-value")
  click("Save preference")
  await wait("Preference saved.")
  original.close()
  host = EidosHost()
  edit("Preference key", key)
  click("Load preference")
  await wait("Preference loaded.")
  #if os(macOS)
    precondition(host.views.values.compactMap { $0 as? NSTextField }.contains { $0.stringValue == "owned-π-value" })
  #else
    precondition(host.views.values.compactMap { $0 as? UITextField }.contains { $0.text == "owned-π-value" })
  #endif
  UserDefaults.standard.set("invalid\0value", forKey: key)
  UserDefaults.standard.synchronize()
  click("Load preference")
  await wait("Failed:")
  click("Remove preference")
  await wait("Preference removed.")
  click("Load preference")
  await wait("Preference is absent.")
  edit("Preference key", "invalid/key")
  click("Save preference")
  await wait("InvalidInput:")
  click("Read then unmount demo")
  await wait("Demo unmounted; its queued read and callback were cancelled.")
  try? await Task.sleep(nanoseconds: 100_000_000)
  precondition(!has("Read completed."))
  print("PASS: Eidos system services integration")
  exit(0)
}
