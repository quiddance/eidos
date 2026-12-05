import Foundation
#if os(macOS)
import AppKit
#else
import UIKit
#endif

protocol NativeEditingEnabled: AnyObject { func editingEnabled(_ enabled: Bool) }

struct NativePickerModel {
  let revision: UInt64
  let values: [UInt32]
  init(_ data: Data, kind: String) {
    var reader = NativeControlReader(data)
    revision = reader.u64()
    precondition(revision > 0)
    let count = kind == "date" ? 9 : kind == "time" ? 3 : 1
    var fields: [UInt32] = []
    for _ in 0..<count { fields.append(reader.u32()) }
    reader.end(); values = fields
    if kind == "date" {
      for i in stride(from: 0, to: 9, by: 3) {
        precondition((1601...9999).contains(fields[i]))
        let components = DateComponents(year: Int(fields[i]), month: Int(fields[i+1]), day: Int(fields[i+2]))
        guard let value = Self.calendar.date(from: components) else { preconditionFailure("Invalid civil date") }
        let result = Self.calendar.dateComponents([.year, .month, .day], from: value)
        precondition(result.year == components.year && result.month == components.month && result.day == components.day)
      }
      precondition(date(3) <= date(0) && date(0) <= date(6))
    } else if kind == "time" { precondition(fields.allSatisfy { $0 < 1440 } && fields[1] <= fields[0] && fields[0] <= fields[2]) }
    else { precondition(fields[0] & 255 == 255) }
  }
  static var calendar: Calendar { var value = Calendar(identifier: .gregorian); value.timeZone = TimeZone(secondsFromGMT: 0)!; return value }
  func date(_ index: Int) -> Date { Self.calendar.date(from: DateComponents(year: Int(values[index]), month: Int(values[index+1]), day: Int(values[index+2])))! }
  func time(_ index: Int) -> Date { Self.calendar.date(from: DateComponents(year: 2001, month: 1, day: 1, hour: Int(values[index] / 60), minute: Int(values[index] % 60)))! }
}

#if os(macOS)
final class NativeDatePicker: NSDatePicker {
  let kind: String
  var model: NativePickerModel?
  var emit: ((Data) -> Void)?
  init(kind: String, label: String) {
    self.kind = kind; super.init(frame: .zero)
    datePickerElements = kind == "date" ? .yearMonthDay : .hourMinute
    datePickerStyle = .textFieldAndStepper
    calendar = NativePickerModel.calendar; timeZone = TimeZone(secondsFromGMT: 0)
    setAccessibilityLabel(label); target = self; action = #selector(changed)
  }
  required init?(coder: NSCoder) { fatalError("init(coder:) unsupported") }
  func update(_ bytes: Data) {
    let next = NativePickerModel(bytes, kind: kind)
    guard model?.revision != next.revision else { return }; model = next
    minDate = kind == "date" ? next.date(3) : next.time(1)
    maxDate = kind == "date" ? next.date(6) : next.time(2)
    dateValue = kind == "date" ? next.date(0) : next.time(0)
  }
  @objc func changed() {
    guard isEnabled, let model else { return }
    let lower = kind == "date" ? model.date(3) : model.time(1)
    let upper = kind == "date" ? model.date(6) : model.time(2)
    let selected = min(upper, max(lower, dateValue))
    if selected != dateValue { dateValue = selected }
    emit?(pickerEvent(model, kind, selected))
  }
}
final class NativeColorPicker: NSColorWell {
  var revision: UInt64 = 0
  var emit: ((Data) -> Void)?
  init(label: String) { super.init(frame: .zero); setAccessibilityLabel(label); target = self; action = #selector(changed) }
  required init?(coder: NSCoder) { fatalError("init(coder:) unsupported") }
  func update(_ bytes: Data) {
    let next = NativePickerModel(bytes, kind: "color")
    guard next.revision != revision else { return }; deactivate(); revision = next.revision
    let value = next.values[0]
    color = NSColor(srgbRed: CGFloat(value >> 24) / 255, green: CGFloat((value >> 16) & 255) / 255, blue: CGFloat((value >> 8) & 255) / 255, alpha: 1)
  }
  @objc func changed() {
    guard isEnabled, let converted = color.usingColorSpace(.sRGB) else { return }
    if converted.alphaComponent != 1 { color = converted.withAlphaComponent(1) }
    var event = Data(); editingAppend(revision, to: &event)
    editingAppend(pickerRGBA(converted.redComponent, converted.greenComponent, converted.blueComponent), to: &event); emit?(event)
  }
  override var isEnabled: Bool { didSet { if !isEnabled { deactivate() } } }
}
#else
final class NativeDatePicker: UIDatePicker {
  let kind: String
  var model: NativePickerModel?
  var emit: ((Data) -> Void)?
  init(kind: String, label: String) {
    self.kind = kind; super.init(frame: .zero)
    datePickerMode = kind == "date" ? .date : .time
    preferredDatePickerStyle = .wheels
    calendar = NativePickerModel.calendar; timeZone = TimeZone(secondsFromGMT: 0)
    accessibilityLabel = label; addTarget(self, action: #selector(changed), for: .valueChanged)
  }
  required init?(coder: NSCoder) { fatalError("init(coder:) unsupported") }
  func update(_ bytes: Data) {
    let next = NativePickerModel(bytes, kind: kind)
    guard model?.revision != next.revision else { return }; model = next
    minimumDate = kind == "date" ? next.date(3) : next.time(1)
    maximumDate = kind == "date" ? next.date(6) : next.time(2)
    setDate(kind == "date" ? next.date(0) : next.time(0), animated: false)
  }
  @objc func changed() {
    guard isEnabled, let model else { return }
    let lower = kind == "date" ? model.date(3) : model.time(1)
    let upper = kind == "date" ? model.date(6) : model.time(2)
    let selected = min(upper, max(lower, date))
    if selected != date { setDate(selected, animated: false) }
    emit?(pickerEvent(model, kind, selected))
  }
}
final class NativeColorPicker: UIButton, UIColorPickerViewControllerDelegate, UIAdaptivePresentationControllerDelegate {
  var revision: UInt64 = 0
  var emit: ((Data) -> Void)?
  var selectedColor = UIColor.black
  private var picker: UIColorPickerViewController?
  private var lease: PresentationLease?
  init(label: String) { super.init(frame: .zero); setTitle(label, for: .normal); accessibilityLabel = label; setTitleColor(.systemBlue, for: .normal); addTarget(self, action: #selector(open), for: .touchUpInside) }
  required init?(coder: NSCoder) { fatalError("init(coder:) unsupported") }
  func update(_ bytes: Data) {
    let next = NativePickerModel(bytes, kind: "color")
    guard next.revision != revision else { return }
    close(); revision = next.revision
    let value = next.values[0]
    selectedColor = UIColor(red: CGFloat(value >> 24) / 255, green: CGFloat((value >> 16) & 255) / 255, blue: CGFloat((value >> 8) & 255) / 255, alpha: 1)
    accessibilityValue = String(format: "#%06X", value >> 8)
  }
  @objc private func open() {
    guard isEnabled, window?.isKeyWindow == true, picker == nil else { return }
    var responder: UIResponder? = self
    while responder != nil && !(responder is UIViewController) { responder = responder?.next }
    guard let owner = responder as? UIViewController, owner.presentedViewController == nil, let acquired = PresentationLease.acquire(owner) else { return }
    lease = acquired
    let picker = UIColorPickerViewController(); picker.selectedColor = selectedColor; picker.supportsAlpha = false; picker.delegate = self
    self.picker = picker; owner.present(picker, animated: true); picker.presentationController?.delegate = self
  }
  func colorPickerViewControllerDidSelectColor(_ controller: UIColorPickerViewController) {
    guard picker === controller, isEnabled else { return }
    var r: CGFloat = 0, g: CGFloat = 0, b: CGFloat = 0, a: CGFloat = 0
    guard controller.selectedColor.getRed(&r, green: &g, blue: &b, alpha: &a) else { return }
    selectedColor = controller.selectedColor.withAlphaComponent(1)
    accessibilityValue = String(format: "#%06X", pickerRGBA(r,g,b) >> 8)
    var event = Data(); editingAppend(revision, to: &event); editingAppend(pickerRGBA(r,g,b), to: &event); emit?(event)
  }
  func colorPickerViewControllerDidFinish(_ controller: UIColorPickerViewController) { if picker === controller { close() } }
  func presentationControllerDidDismiss(_ presentationController: UIPresentationController) { picker = nil; lease?.release(); lease = nil }
  func close() {
    let held = lease; lease = nil
    guard let controller = picker else { held?.release(); return }; picker = nil; controller.delegate = nil
    controller.dismiss(animated: false) { held?.release() }
  }
  override var isEnabled: Bool { didSet { if !isEnabled { close() } } }
  override func didMoveToWindow() { super.didMoveToWindow(); if window == nil { close() } }
}
#endif

private func pickerRGBA(_ red: CGFloat, _ green: CGFloat, _ blue: CGFloat) -> UInt32 {
  func byte(_ value: CGFloat) -> UInt32 { UInt32((min(1,max(0,value)) * 255).rounded()) }
  return byte(red) << 24 | byte(green) << 16 | byte(blue) << 8 | 255
}
private func pickerEvent(_ model: NativePickerModel, _ kind: String, _ date: Date) -> Data {
  let fields = NativePickerModel.calendar.dateComponents([.year,.month,.day,.hour,.minute], from: date)
  var result = Data(); editingAppend(model.revision, to: &result)
  if kind == "date" { editingAppend(UInt32(fields.year!), to: &result); editingAppend(UInt32(fields.month!), to: &result); editingAppend(UInt32(fields.day!), to: &result) }
  else { editingAppend(UInt32(fields.hour! * 60 + fields.minute!), to: &result) }
  return result
}
func builtinPickerFactory(_ name: String, _ version: UInt32) -> EidosNativeRegistry.Factory? {
  guard version == 1 else { return nil }
  if name == "dev.eidos.date-picker" || name == "dev.eidos.time-picker" {
    let kind = name == "dev.eidos.date-picker" ? "date" : "time"
    return { label, bytes, emit, _ in
      let view = NativeDatePicker(kind: kind, label: label); view.emit = emit; view.update(bytes)
      return EidosNativeComponent(view: view, update: view.update, measure: { size in view.sizeThatFitsPicker(size) }, dispose: { view.emit = nil })
    }
  }
  if name == "dev.eidos.color-picker" {
    return { label, bytes, emit, _ in
      let view = NativeColorPicker(label: label); view.emit = emit; view.update(bytes)
      return EidosNativeComponent(view: view, update: view.update, measure: { _ in CGSize(width: 120, height: 32) }, dispose: {
        view.emit = nil
        #if os(macOS)
        view.deactivate()
        #else
        view.close()
        #endif
      })
    }
  }
  return nil
}
extension NativeDatePicker {
  func sizeThatFitsPicker(_ size: CGSize) -> CGSize {
    #if os(macOS)
    return fittingSize
    #else
    return sizeThatFits(size)
    #endif
  }
}
