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
    if let text = view as? NSTextField, !(text is NSSecureTextField) { return text.stringValue }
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
  func checkMiddleEllipsis() {
    let id = UInt32.max
    let full = "東京.long-subdomain.example.test"
    #if os(macOS)
    let field = NativeTextLabel(labelWithString: full)
    field.setAccessibilityLabel("Full site name")
    #else
    let field = UILabel()
    field.text = full
    field.accessibilityLabel = "Full site name"
    #endif
    host.kinds[id] = 2
    host.views[id] = field
    defer {
      host.views.removeValue(forKey: id)
      host.kinds.removeValue(forKey: id)
      host.appearances.removeValue(forKey: id)
    }
    var style = EidosAppearance()
    let tail: UInt32 = 1 << 24
    let middle: UInt32 = tail | (1 << 31)
    for mask in [tail, middle, middle | (1 << 26), tail, 0] {
      style.mask = mask
      host.applyAppearance(id, style)
      let expected: NSLineBreakMode = mask & middle == middle ? .byTruncatingMiddle : .byTruncatingTail
      if mask != 0 { require(field.lineBreakMode == expected) }
      #if os(macOS)
      require(field.maximumNumberOfLines == (mask == 0 ? 0 : 1))
      require(field.stringValue == full && field.accessibilityLabel() == "Full site name")
      #else
      require(field.numberOfLines == (mask == 0 ? 0 : 1))
      require(field.text == full && field.accessibilityLabel == "Full site name")
      #endif
    }
  }
  checkMiddleEllipsis()
  func checkGroupedCode() {
    let otp = host.views.values.compactMap { $0 as? NativeOTP }.first!
    let display = host.views.values.compactMap { $0 as? NativeOTPDisplay }.first!
    require(display.frame.size == otp.frame.size && display.subviews.isEmpty)
    require(display.groups.ends == otp.groups.ends)
    #if os(macOS)
    require(display.accessibilityRole() == .staticText && !display.acceptsFirstResponder)
    require(display.accessibilityLabel() == "Sample to enter")
    require(display.accessibilityValue() as? String == "0042 8761")
    click("Change sample")
    require(display.accessibilityValue() as? String == "6501 7382")
    #else
    require(display.accessibilityTraits.contains(.staticText) && !display.canBecomeFirstResponder)
    require(display.accessibilityLabel == "Sample to enter")
    require(display.accessibilityValue == "0042 8761")
    click("Change sample")
    require(display.accessibilityValue == "6501 7382")
    #endif
    require(otp.groups.count == 8 && !otp.masked)
    for width: CGFloat in [272, 360] {
      let cells = otp.groups.cells(in: CGRect(x: 0, y: 0, width: width, height: 52))
      require(cells.count == 8 && cells.last!.maxX == width)
      for i in 1..<8 {
        let gap = cells[i].minX - cells[i - 1].maxX
        require(i == 4 ? gap > 0 : gap == 0)
      }
    }
    require(otp.groups.normalize(previous: "00123456", edited: "0098763456", caret: 6).0 == "00983456")
    require(otp.groups.normalize(previous: "00123456", edited: "0013456", caret: 3).0 == "0013456")
    require(otp.groups.normalize(previous: "0123", edited: "01x23", caret: 3).0 == "0123")
    var command = EidosCommand()
    command.checked = 1
    command.index = 0b100100
    let masked = NativeOTP(command)
    require(masked.groups.count == 6 && masked.masked)
    #if os(macOS)
    require(masked.field is NSSecureTextField)
    require(otp.field.accessibilityLabel() == "Eight-digit code")
    let heading = host.views.values.first { label($0) == "Grouped code" } as! NSTextField
    let original = heading.stringValue
    heading.stringValue = "1:45"
    host.invalidate()
    let height = heading.cell!.cellSize(forBounds: NSRect(
      x: 0, y: 0, width: heading.frame.width, height: .greatestFiniteMagnitude)).height
    require(height > 0 && height <= heading.frame.height)
    require(heading.frame.height == heading.fittingSize.height)
    heading.stringValue = original
    host.invalidate()
    require(otp.frame.width == 360 && otp.frame.height == 52)
    host.resize(CGSize(width: 312, height: 720))
    require(otp.frame.width == 272 && otp.field.frame.size == otp.bounds.size)
    require(display.frame.size == otp.frame.size)
    host.resize(CGSize(width: 560, height: 720))
    otp.field.stringValue = "00 12-3456x78"
    host.controlTextDidChange(Notification(name: NSControl.textDidChangeNotification, object: otp.field))
    #else
    require(masked.field.isSecureTextEntry)
    require(otp.field.accessibilityLabel == "Eight-digit code" && otp.field.inputAccessoryView != nil)
    otp.field.text = "00 12-3456x78"
    otp.field.sendActions(for: .editingChanged)
    #endif
    require(otp.value == "00123456" && !has("Code submitted"))
    #if os(macOS)
    require(host.control(otp.field, textView: NSTextView(), doCommandBy: #selector(NSResponder.insertNewline(_:))))
    #else
    require(host.textFieldShouldReturn(otp.field))
    #endif
    require(otp.value.isEmpty && has("Code submitted"))
  }
  func sliderBytes(_ min: Double, _ max: Double, _ value: Double, _ step: Double) -> Data {
    var result = Data()
    for bits in [UInt64(1), min.bitPattern, max.bitPattern, value.bitPattern, step.bitPattern] {
      var little = bits.littleEndian; result.append(withUnsafeBytes(of: &little) { Data($0) })
    }
    return result
  }
  await settle()
  checkGroupedCode()
  #if os(macOS)
  let clear = host.views.values.compactMap { $0 as? NSSwitch }.first!
  let code = host.views.values.compactMap { $0 as? NSSecureTextField }.first!
  require(clear.accessibilityLabel() == "Clear after submit" && clear.state == .on)
  require(code.accessibilityLabel() == "Sample code")
  func submitSample() {
    code.stringValue = "12345678"
    host.controlTextDidChange(Notification(name: NSControl.textDidChangeNotification, object: code))
    require(code.accessibilityValue() != code.stringValue)
    require(host.control(code, textView: NSTextView(), doCommandBy: #selector(NSResponder.insertNewline(_:))))
  }
  #else
  let clear = host.views.values.compactMap { $0 as? UISwitch }.first!
  let code = host.views.values.compactMap { $0 as? UITextField }.first!
  require(clear.accessibilityLabel == "Clear after submit" && clear.isOn)
  require(code.accessibilityLabel == "Sample code" && code.isSecureTextEntry && code.returnKeyType == .done)
  func submitSample() {
    code.text = "12345678"
    code.sendActions(for: .editingChanged)
    require(code.accessibilityValue != code.text)
    require(host.textFieldShouldReturn(code))
  }
  #endif
  require(clear.frame.width > 0 && clear.frame.width < 100 && clear.frame.height > 0)
  require(code.frame.height > 0 && has("Submissions: 0"))
  submitSample()
  require(has("Submissions: 1"))
  #if os(macOS)
  require(code.stringValue.isEmpty)
  clear.state = .off
  require(clear.sendAction(clear.action, to: clear.target))
  #else
  require(code.text == "")
  clear.isOn = false
  clear.sendActions(for: .valueChanged)
  #endif
  submitSample()
  require(has("Submissions: 2"))
  #if os(macOS)
  require(!code.stringValue.isEmpty)
  #else
  require(code.text?.isEmpty == false)
  #endif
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
  func progressBytes(_ mode: UInt32, _ fraction: Double = 0) -> Data {
    var bytes = withUnsafeBytes(of: mode.littleEndian) { Data($0) }
    bytes.append(withUnsafeBytes(of: fraction.bitPattern.littleEndian) { Data($0) })
    return bytes
  }
  let separator = EidosNativeRegistry().factory("dev.eidos.separator", 1)
  for axis: UInt8 in [0, 1] {
    let line = separator("", Data([axis, 0, 0, 0]), { _ in }, {})
    let expected = axis == 1 ? CGSize(width: 1, height: 0) : CGSize(width: 0, height: 1)
    require(line.measure(CGSize(width: 100, height: 100)) == expected && !line.requestFocus())
    line.view.frame = CGRect(x: 0, y: 0, width: 10, height: 10)
    #if os(macOS)
    require(!line.view.isAccessibilityElement() && line.view.hitTest(.zero) == nil)
    #else
    require(!line.view.isAccessibilityElement && line.view.hitTest(.zero, with: nil) == nil)
    #endif
    line.dispose()
  }
  let makeRing = EidosNativeRegistry().factory("dev.eidos.progress-ring", 1)
  let circle = makeRing("Loading", progressBytes(4), { _ in }, {})
  let ring = circle.view as! BuiltinProgressRing
  ring.frame = CGRect(x: 0, y: 0, width: 36, height: 36)
  require(!circle.requestFocus())
  #if os(macOS)
  require(ring.hitTest(CGPoint(x: 18, y: 18)) == nil && ring.isAccessibilityElement())
  require(ring.accessibilityValue() == nil)
  circle.update(progressBytes(5))
  require(!ring.isAccessibilityElement())
  circle.update(progressBytes(0, 0.5))
  require(ring.isAccessibilityElement() && (ring.accessibilityValue() as? NSNumber)?.doubleValue == 0.5)
  #else
  require(ring.hitTest(CGPoint(x: 18, y: 18), with: nil) == nil && ring.isAccessibilityElement)
  require(ring.accessibilityValue == nil)
  circle.update(progressBytes(5))
  require(!ring.isAccessibilityElement)
  circle.update(progressBytes(0, 0.5))
  require(ring.isAccessibilityElement && ring.accessibilityValue != nil)
  #endif
  circle.dispose()
  let factory = EidosNativeRegistry().factory("dev.eidos.progress-options", 1)
  let component = factory("Progress", progressBytes(2, 0.625), { _ in }, {})
  let indicator = component.view as! BuiltinProgress
  require(!indicator.spinning)
  #if os(macOS)
  require(!indicator.isAccessibilityElement() && !indicator.isIndeterminate && indicator.doubleValue == 0.625)
  #else
  require(indicator.accessibilityElementsHidden && !indicator.bar.isAccessibilityElement && indicator.bar.progress == 0.625)
  #endif
  component.update(progressBytes(3))
  require(indicator.spinning)
  component.update(progressBytes(4))
  indicator.suspended = true
  indicator.refresh()
  progress.superview!.addSubview(indicator)
  indicator.suspended = false
  indicator.refresh()
  await settle()
  require(!indicator.suspended && !indicator.spinning)
  #if os(macOS)
  require(indicator.isIndeterminate && !indicator.isAccessibilityElement())
  #else
  require(indicator.bar.isHidden && !indicator.spinner.isHidden && !indicator.spinner.isAnimating)
  require(indicator.accessibilityElementsHidden && !indicator.spinner.isAccessibilityElement && !indicator.bar.isAccessibilityElement)
  #endif
  component.update(progressBytes(0, 0.25))
  #if os(macOS)
  require(indicator.isAccessibilityElement() && !indicator.isIndeterminate && indicator.doubleValue == 0.25)
  #else
  require(!indicator.accessibilityElementsHidden && indicator.bar.isAccessibilityElement && indicator.bar.progress == 0.25)
  #endif
  component.update(progressBytes(1))
  require(indicator.spinning)
  #if !os(macOS)
  require(indicator.spinner.isAnimating && indicator.spinner.isAccessibilityElement)
  #endif
  indicator.removeFromSuperview()
  component.dispose()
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
  print("PASS: Controls Lab real Rust callbacks, compact switch, masked field, grouped code, submit, native accessibility, keyboard/semantic bounds, revisions, unmount, progress lifecycle and registry override")
}
