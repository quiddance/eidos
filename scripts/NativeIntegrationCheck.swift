import Foundation

#if os(macOS)
  import AppKit
#else
  import UIKit
#endif

@MainActor func integrationCheck(_ host: EidosHost) async {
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
  func has(_ text: String) -> Bool { host.views.values.contains { label($0) == text } }
  func click(_ title: String) {
    guard let view = host.views.values.first(where: { label($0) == title }) else {
      fatalError("Missing \(title)")
    }
    #if os(macOS)
      (view as! NSButton).performClick(nil)
    #else
      (view as! UIButton).sendActions(for: .touchUpInside)
    #endif
  }
  func toggle(_ title: String) {
    guard let view = host.views.values.first(where: { label($0) == title }) else {
      fatalError("Missing \(title)")
    }
    #if os(macOS)
      (view as! NSButton).performClick(nil)
    #else
      let control = (view as! NativeToggle).control
      control.isOn.toggle()
      control.sendActions(for: .valueChanged)
    #endif
  }
  func settle() async { try? await Task.sleep(nanoseconds: 50_000_000) }
  await settle()
  if string(eidos_ui_identifier(host.app)) == "dev.eidos.nativestudio" {
    precondition(host.components.count == 1)
    precondition(has("Value: 25.0"))
    let original = host.components.values.first!.view
    click("Set value to 75")
    #if os(macOS)
      let slider = original as! NSSlider
      precondition(slider.doubleValue == 75)
      slider.doubleValue = 42
      slider.sendAction(slider.action, to: slider.target)
    #else
      let slider = original as! UISlider
      precondition(slider.value == 75)
      slider.value = 42
      slider.sendActions(for: .valueChanged)
    #endif
    await settle()
    precondition(has("Value: 42.0") && has("Native events: 1"))
    toggle("Enable native range")
    #if os(macOS)
      precondition(!slider.isEnabled)
    #else
      precondition(!slider.isUserInteractionEnabled)
    #endif
    toggle("Mount native range")
    precondition(host.components.isEmpty)
    toggle("Mount native range")
    precondition(host.components.count == 1 && host.components.values.first!.view !== original)
    toggle("Enable native range")
    host.lifecycle(UInt32(EIDOS_BACKGROUND))
    precondition(has("Lifecycle: Background"))
  } else {
    click("Load catalog")
    for _ in 0..<20 {
      if host.views.values.contains(where: { label($0).contains("/1000 records") }) { break }
      await settle()
    }
    precondition(
      host.views.values.contains(where: { label($0).contains("/1000 records") }),
      "Worker progress missing")
    click("Cancel request")
    await settle()
    precondition(has("Request cancelled. Existing records retained."))
    click("Load catalog")
    toggle("Mount catalog")
    await settle()
    precondition(!has("Load catalog"))
    toggle("Mount catalog")
    click("Load catalog")
    for _ in 0..<30 {
      if has("Loaded 1000 records.") { break }
      await settle()
    }
    precondition(has("Loaded 1000 records."), "Worker dispatch did not update native UI")
    click("Load catalog")
  }
  host.close()
  host.invalidate()
  await settle()
  precondition(host.closed && host.views.isEmpty)
  print("PASS: native integration lifecycle, extension and async dispatch")
  exit(0)
}
