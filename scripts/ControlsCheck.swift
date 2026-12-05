import Foundation
#if os(macOS)
import AppKit
#else
import UIKit
#endif

@MainActor func controlsCheck(_ host: EidosHost) async {
  func require(_ value: @autoclosure () -> Bool, line: UInt = #line) {
    if !value() {
      FileHandle.standardError.write(Data("FAIL: ControlsCheck.swift:\(line)\n".utf8))
      preconditionFailure("Controls contract assertion")
    }
  }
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
  func has(_ value: String) -> Bool { host.views.values.contains { label($0) == value } }
  func click(_ title: String) {
    let view = host.views.values.first { label($0) == title }!
    #if os(macOS)
    (view as! NSButton).performClick(nil)
    #else
    if let toggle = view as? NativeToggle { toggle.control.isOn.toggle(); toggle.control.sendActions(for: .valueChanged) }
    else { (view as! UIButton).sendActions(for: .touchUpInside) }
    #endif
  }
  func settle() async { try? await Task.sleep(nanoseconds: 40_000_000) }
  func sliderBytes(_ min: Double, _ max: Double, _ value: Double, _ step: Double) -> Data {
    var result = Data()
    for bits in [UInt64(1), min.bitPattern, max.bitPattern, value.bitPattern, step.bitPattern] {
      var little = bits.littleEndian; result.append(withUnsafeBytes(of: &little) { Data($0) })
    }
    return result
  }
  await settle()
  let slider = host.components.values.compactMap { $0.view as? BuiltinSlider }.first!
  let choice = host.components.values.compactMap { $0.view as? BuiltinChoice }.first!
  let progress = host.components.values.compactMap { $0.view as? BuiltinProgress }.first!
  require(slider.model.value == 0 && choice.model?.selected == 1)
  #if !os(macOS)
  let nativeBar = UIProgressView(progressViewStyle: .default)
  nativeBar.progress = 0.25
  let nativeSpinner = UIActivityIndicatorView(style: .medium)
  require(!progress.isAccessibilityElement && progress.bar.isAccessibilityElement && !progress.spinner.isAccessibilityElement)
  if progress.bar.accessibilityLabel != "Operation progress" || progress.bar.accessibilityValue == nil {
    FileHandle.standardError.write(Data("Progress AX label=\(String(describing: progress.bar.accessibilityLabel)) value=\(String(describing: progress.bar.accessibilityValue))\n".utf8))
  }
  require(progress.bar.accessibilityLabel == "Operation progress" && progress.bar.accessibilityValue == (nativeBar.accessibilityValue ?? NumberFormatter.localizedString(from: NSNumber(value: 0.25), number: .percent)))
  require(progress.bar.accessibilityTraits == nativeBar.accessibilityTraits)
  require(!progress.bar.isUserInteractionEnabled && !progress.spinner.isUserInteractionEnabled)
  #endif
  #if os(macOS)
  let key = NSEvent.keyEvent(with: .keyDown, location: .zero, modifierFlags: [], timestamp: 0, windowNumber: 0, context: nil, characters: "", charactersIgnoringModifiers: "", isARepeat: false, keyCode: 124)!
  slider.keyDown(with: key)
  require((slider.accessibilityValue() as? Double) == 0.25)
  #else
  slider.accessibilityIncrement()
  require(slider.accessibilityValue == "0.25, -1.0 to 1.0" && choice.accessibilityValue == "Balanced")
  #endif
  await settle(); require(has("Adjustment: 0.250 (-1.0 to 1.0)"))
  click("Set adjustment to maximum"); await settle(); require(slider.model.value == 1)
  #if os(macOS)
  slider.keyDown(with: key)
  #else
  slider.accessibilityIncrement()
  #endif
  await settle(); require(slider.model.value == 1)
  let oldRevision = slider.model.revision
  click("Change range and step"); await settle(); require(slider.model.revision != oldRevision)
  let choiceRevision = choice.model!.revision
  click("Reverse choices"); await settle(); require(choice.model!.revision != choiceRevision)
  click("Remove selected choice"); await settle(); require(choice.model!.selected == nil && has("Selected key: none"))
  click("Enable controls"); await settle(); require(!slider.isEnabled && !choice.isEnabled)
  slider.edit(2); await settle(); require(slider.model.value == 0)
  click("Indeterminate progress"); await settle(); require(progress.spinning)
  #if !os(macOS)
  require(progress.spinner.isAccessibilityElement && !progress.bar.isAccessibilityElement)
  require(progress.spinner.accessibilityLabel == "Operation progress" && progress.spinner.accessibilityValue == "In progress")
  require(progress.spinner.accessibilityTraits == nativeSpinner.accessibilityTraits)
  #endif
  #if !os(macOS)
  require(progress.window != nil && progress.spinner.isAnimating)
  #endif
  host.lifecycle(UInt32(EIDOS_BACKGROUND)); await settle(); require(progress.suspended)
  #if !os(macOS)
  require(!progress.spinner.isAnimating)
  #endif
  host.lifecycle(UInt32(EIDOS_FOREGROUND)); await settle(); require(!progress.suspended)
  #if !os(macOS)
  require(progress.spinner.isAnimating)
  #endif
  click("Mount controls"); await settle(); require(!host.components.values.contains { $0.view === slider })
  let owned = BuiltinSlider(label: "Owned semantic test")
  var events = [Data](); owned.emit = { events.append($0) }
  owned.update(sliderBytes(-1, 1, 0.35, 0.1)); require(events.isEmpty && owned.model.value == 0.35)
  owned.edit(.nan); owned.edit(.infinity); require(events.isEmpty)
  owned.update(sliderBytes(1e300, 1e300.nextUp, 1e300, 0))
  #if os(macOS)
  _ = owned.accessibilityPerformIncrement()
  #else
  owned.accessibilityIncrement()
  #endif
  require(owned.model.value == 1e300.nextUp && events.count == 1)
  var distinctKeys = Data()
  func word(_ value: UInt32) { var little = value.littleEndian; distinctKeys.append(withUnsafeBytes(of: &little) { Data($0) }) }
  var revision = UInt64(1).littleEndian
  distinctKeys.append(withUnsafeBytes(of: &revision) { Data($0) }); word(2); word(UInt32.max)
  for key in ["\u{00E9}", "e\u{0301}"] {
    let bytes = Data(key.utf8); word(UInt32(bytes.count)); word(0); distinctKeys.append(bytes)
  }
  let distinct = NativeChoiceState(distinctKeys)
  require(distinct.items.count == 2 && Data(distinct.items[0].0.utf8) != Data(distinct.items[1].0.utf8))
  let registry = EidosNativeRegistry()
  var overridden = false
  registry.register("dev.eidos.slider", version: 1) { _, _, _, _ in
    overridden = true
    return EidosNativeComponent(view: NativeView(frame: .zero), update: { _ in }, measure: { _ in .zero }, dispose: {})
  }
  _ = registry.factory("dev.eidos.slider", 1)("", Data(), { _ in }, {})
  require(overridden)
  require(host.close() == nil && progress.disposed)
  await settle()
  #if !os(macOS)
  require(!progress.spinner.isAnimating)
  #endif
  print("PASS: Controls Lab real Rust callbacks, native accessibility, keyboard/semantic bounds, revisions, unmount, progress lifecycle and registry override")
}
