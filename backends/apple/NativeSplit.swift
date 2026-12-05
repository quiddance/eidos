import Foundation
#if os(macOS)
import AppKit
#else
import UIKit
#endif

struct NativeSplitModel {
  let revision: UInt64
  let axis: UInt32
  let collapsed: UInt32
  let position: Double
  let first: Double
  let second: Double
  init(_ data: Data) {
    var reader = NativeControlReader(data)
    revision = reader.u64(); axis = reader.u32(); collapsed = reader.u32()
    position = reader.number(); first = reader.number(); second = reader.number(); reader.end()
    precondition(revision > 0 && axis <= 1 && collapsed <= 2 && position.isFinite && (0...1).contains(position) && first.isFinite && second.isFinite && first >= 0 && second >= 0)
  }
}

#if os(macOS)
final class NativeSplitDivider: NSView, NativeEditingEnabled {
  var model: NativeSplitModel?
  var emit: ((Data) -> Void)?
  var enabled = true
  private var origin: CGFloat?
  private var start: CGFloat = 0
  private var resignObserver: NSObjectProtocol?
  override var acceptsFirstResponder: Bool { enabled }
  override var isFlipped: Bool { true }
  init(label: String) { super.init(frame: .zero); setAccessibilityElement(true); setAccessibilityRole(.splitter); setAccessibilityLabel(label) }
  required init?(coder: NSCoder) { fatalError("init(coder:) unsupported") }
  func update(_ bytes: Data) { let next = NativeSplitModel(bytes); if model?.revision != next.revision { origin = nil }; model = next; needsDisplay = true; window?.invalidateCursorRects(for: self) }
  func editingEnabled(_ value: Bool) { enabled = value; if !value { origin = nil }; setAccessibilityEnabled(value) }
  override func resetCursorRects() { if enabled { addCursorRect(bounds, cursor: model?.axis == 0 ? .resizeLeftRight : .resizeUpDown) } }
  override func draw(_ dirtyRect: NSRect) { NSColor.separatorColor.setFill(); bounds.fill() }
  override func mouseDown(with event: NSEvent) {
    guard enabled, let model, let parent = superview else { return }
    window?.makeFirstResponder(self)
    let point = parent.convert(event.locationInWindow, from: nil)
    start = model.axis == 0 ? point.x : point.y; origin = model.axis == 0 ? frame.minX : frame.minY
  }
  override func mouseDragged(with event: NSEvent) {
    guard enabled, window?.isKeyWindow == true, let model, let parent = superview, let origin else { return }
    let point = parent.convert(event.locationInWindow, from: nil)
    editOrigin(Double(origin + (model.axis == 0 ? point.x : point.y) - start))
  }
  override func mouseUp(with event: NSEvent) { origin = nil }
  override func viewDidMoveToWindow() {
    super.viewDidMoveToWindow(); origin = nil
    if let resignObserver { NotificationCenter.default.removeObserver(resignObserver) }
    resignObserver = nil
    if let window { resignObserver = NotificationCenter.default.addObserver(forName: NSWindow.didResignKeyNotification, object: window, queue: .main) { [weak self] _ in self?.origin = nil } }
  }
  deinit { if let resignObserver { NotificationCenter.default.removeObserver(resignObserver) } }
  override func cancelOperation(_ sender: Any?) { origin = nil }
  override func keyDown(with event: NSEvent) {
    guard enabled, let model else { return }
    switch event.keyCode {
    case 123, 126: edit(model.position - 0.05)
    case 124, 125: edit(model.position + 0.05)
    case 115: edit(0)
    case 119: edit(1)
    default: super.keyDown(with: event)
    }
  }
  override func accessibilityValue() -> Any? { model?.position }
  override func accessibilityMinValue() -> Any? { 0.0 }
  override func accessibilityMaxValue() -> Any? { 1.0 }
  override func accessibilityPerformIncrement() -> Bool { guard enabled, let model else { return false }; edit(model.position + 0.05); return true }
  override func accessibilityPerformDecrement() -> Bool { guard enabled, let model else { return false }; edit(model.position - 0.05); return true }
}
#else
final class NativeSplitDivider: UIView, NativeEditingEnabled {
  var model: NativeSplitModel?
  var emit: ((Data) -> Void)?
  var enabled = true
  private var origin: CGFloat?
  private lazy var pan = UIPanGestureRecognizer(target: self, action: #selector(dragged(_:)))
  init(label: String) {
    super.init(frame: .zero); backgroundColor = .separator; isAccessibilityElement = true
    accessibilityLabel = label; accessibilityTraits = [.adjustable]; addGestureRecognizer(pan)
  }
  required init?(coder: NSCoder) { fatalError("init(coder:) unsupported") }
  override var canBecomeFirstResponder: Bool { enabled }
  func update(_ bytes: Data) {
    let next = NativeSplitModel(bytes)
    if model?.revision != next.revision { origin = nil }
    model = next; accessibilityValue = String(format: "%.0f percent", next.position * 100)
  }
  func editingEnabled(_ value: Bool) { enabled = value; pan.isEnabled = value; if !value { origin = nil }; accessibilityTraits = value ? [.adjustable] : [.adjustable,.notEnabled] }
  override func point(inside point: CGPoint, with event: UIEvent?) -> Bool {
    if bounds.contains(point) { return true }
    guard bounds.insetBy(dx: model?.axis == 0 ? -8 : 0, dy: model?.axis == 1 ? -8 : 0).contains(point), let parent = superview else { return false }
    for sibling in parent.subviews where sibling !== self {
      var hit = sibling.hitTest(convert(point, to: sibling), with: event)
      while let view = hit {
        if view is UIControl || view is UITextInput { return false }
        if view === sibling { break }; hit = view.superview
      }
    }
    return true
  }
  @objc private func dragged(_ recognizer: UIPanGestureRecognizer) {
    guard enabled, let model, let parent = superview else { return }
    if recognizer.state == .began { origin = model.axis == 0 ? frame.minX : frame.minY }
    if recognizer.state == .began || recognizer.state == .changed, let origin {
      let delta = recognizer.translation(in: parent)
      editOrigin(Double(origin + (model.axis == 0 ? delta.x : delta.y)))
    }
    if [.ended,.cancelled,.failed].contains(recognizer.state) { origin = nil }
  }
  override func didMoveToWindow() { super.didMoveToWindow(); if window == nil { origin = nil } }
  override func accessibilityIncrement() { if enabled, let model { edit(model.position + 0.05) } }
  override func accessibilityDecrement() { if enabled, let model { edit(model.position - 0.05) } }
  override var keyCommands: [UIKeyCommand]? {
    [UIKeyCommand.inputLeftArrow, UIKeyCommand.inputRightArrow, UIKeyCommand.inputUpArrow, UIKeyCommand.inputDownArrow, UIKeyCommand.inputHome, UIKeyCommand.inputEnd].map { UIKeyCommand(input: $0, modifierFlags: [], action: #selector(key(_:))) }
  }
  @objc private func key(_ command: UIKeyCommand) {
    guard enabled, let model else { return }
    switch command.input {
    case UIKeyCommand.inputHome: edit(0)
    case UIKeyCommand.inputEnd: edit(1)
    case UIKeyCommand.inputLeftArrow, UIKeyCommand.inputUpArrow: edit(model.position - 0.05)
    default: edit(model.position + 0.05)
    }
  }
}
#endif
extension NativeSplitDivider {
  func editOrigin(_ origin: Double) {
    guard let model, let parent = superview else { return }
    let available = Double(model.axis == 0 ? parent.bounds.width : parent.bounds.height) - 8 - model.first - model.second
    guard available > 0 else { return }
    edit((origin - model.first) / available)
  }
  func edit(_ position: Double) {
    guard enabled, let model, position.isFinite, window != nil else { return }
    var data = Data(); editingAppend(model.revision, to: &data)
    editingAppend(min(1,max(0,position)).bitPattern, to: &data); emit?(data)
  }
}
func builtinSplitFactory(_ name: String, _ version: UInt32) -> EidosNativeRegistry.Factory? {
  guard name == "dev.eidos.split-divider", version == 1 else { return nil }
  return { label, bytes, emit, _ in
    let view = NativeSplitDivider(label: label); view.emit = emit; view.update(bytes)
    return EidosNativeComponent(view: view, update: view.update, measure: { _ in CGSize(width: 8, height: 8) }, keyboardState: { .navigation }, dispose: { view.editingEnabled(false); view.emit = nil })
  }
}
