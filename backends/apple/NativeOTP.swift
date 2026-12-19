import Foundation
#if os(macOS)
import AppKit
private typealias OTPColor = NSColor
private typealias OTPFont = NSFont
#else
import UIKit
private typealias OTPColor = UIColor
private typealias OTPFont = UIFont

private final class OTPTextField: UITextField {
  override func closestPosition(to point: CGPoint) -> UITextPosition? {
    guard let otp = superview as? NativeOTP else { return super.closestPosition(to: point) }
    return position(from: beginningOfDocument, offset: otp.position(point.x))
  }

  override func caretRect(for position: UITextPosition) -> CGRect {
    guard let otp = superview as? NativeOTP else { return super.caretRect(for: position) }
    let cells = otp.groups.cells(in: bounds)
    let offset = self.offset(from: beginningOfDocument, to: position)
    let box = cells[min(max(0, offset), cells.count - 1)]
    return CGRect(x: offset == cells.count ? box.maxX - 2 : box.minX + 2,
      y: box.minY + 4, width: 2, height: max(0, box.height - 8))
  }
}
#endif

struct OTPGroups {
  let ends: UInt32
  var count: Int { 32 - ends.leadingZeroBitCount }
  func endsGroup(_ index: Int) -> Bool { ends & (1 << index) != 0 }

  func cells(in bounds: CGRect) -> [CGRect] {
    let gaps = CGFloat(ends.nonzeroBitCount - 1)
    let gap = min(12, floor(bounds.width / (CGFloat(count) * 3 + gaps)))
    let width = (bounds.width - gaps * gap) / CGFloat(count)
    var x = bounds.minX
    return (0..<count).map { index in
      defer { x += width + (endsGroup(index) ? gap : 0) }
      return CGRect(x: x, y: bounds.minY, width: width, height: bounds.height)
    }
  }

  // The caret follows the insertion. Preserve the untouched suffix even for oversized pastes.
  func normalize(previous: String, edited: String, caret: Int) -> (String, Int) {
    let old = previous as NSString, new = edited as NSString
    let end = min(max(0, caret), new.length)
    var suffix = 0
    while suffix < min(old.length, new.length - end),
      old.character(at: old.length - suffix - 1) == new.character(at: new.length - suffix - 1) {
      suffix += 1
    }
    var start = 0
    while start < min(old.length - suffix, end), old.character(at: start) == new.character(at: start) {
      start += 1
    }
    let inserted = new.substring(with: NSRange(location: start, length: new.length - start - suffix))
    let digits = inserted.utf8.lazy.filter { (48...57).contains($0) }.prefix(max(0, count - start - suffix))
    let replacement = String(decoding: digits, as: UTF8.self)
    if !inserted.isEmpty && replacement.isEmpty { return (previous, start) }
    return (old.substring(to: start) + replacement + old.substring(from: old.length - suffix),
      start + replacement.utf8.count)
  }
}

final class NativeOTP: NativeView, NativeEditingEnabled {
  let groups: OTPGroups
  let masked: Bool
  private(set) var value = ""
  #if os(macOS)
  let field: NSTextField
  private var anchor = 0
  private var responderObservation: NSKeyValueObservation?
  override var isFlipped: Bool { true }
  #else
  let field: UITextField = OTPTextField()
  #endif

  init(_ command: EidosCommand) {
    groups = OTPGroups(ends: UInt32(command.index))
    masked = command.checked != 0
    #if os(macOS)
    field = command.checked != 0 ? NSSecureTextField(frame: .zero) : NativeInput(frame: .zero)
    #endif
    super.init(frame: .zero)
    field.tag = Int(command.id)
    #if os(macOS)
    field.isEditable = true
    field.isBezeled = false
    field.drawsBackground = false
    field.focusRingType = .none
    field.setAccessibilityLabel(string(command.label))
    field.setAccessibilityIdentifier("eidos-\(command.id)")
    // AppKit may place the field editor beside the control. Mask their shared parent.
    let editorContainer = NSView(frame: bounds)
    editorContainer.autoresizingMask = [.width, .height]
    editorContainer.wantsLayer = true
    editorContainer.layer?.mask = CALayer()
    addSubview(editorContainer)
    editorContainer.addSubview(field)
    field.autoresizingMask = [.width, .height]
    #else
    field.isSecureTextEntry = masked
    field.keyboardType = .numberPad
    field.textContentType = .oneTimeCode
    field.accessibilityLabel = string(command.label)
    field.accessibilityIdentifier = "eidos-\(command.id)"
    field.autoresizingMask = [.flexibleWidth, .flexibleHeight]
    field.addTarget(self, action: #selector(redraw), for: [.editingDidBegin, .editingDidEnd])
    addSubview(field)
    field.isAccessibilityElement = true
    field.layer.mask = CALayer()
    isOpaque = false
    #endif
    field.frame = bounds
    setValue(string(command.text))
  }
  required init?(coder: NSCoder) { fatalError("init(coder:) unsupported") }
  func editingEnabled(_ enabled: Bool) {
    guard field.isEnabled != enabled else { return }
    field.isEnabled = enabled
    redraw()
  }
  @objc func redraw() {
    #if os(macOS)
    needsDisplay = true
    #else
    setNeedsDisplay()
    #endif
  }
  func setValue(_ text: String) {
    guard text != value else { return }
    value = text
    #if os(macOS)
    field.stringValue = text
    if let editor = field.currentEditor(), editor.string != text { editor.string = text }
    #else
    field.text = text
    #endif
    redraw()
  }
  private var selection: NSRange? {
    #if os(macOS)
    return field.currentEditor()?.selectedRange
    #else
    guard field.isFirstResponder, let range = field.selectedTextRange else { return nil }
    return NSRange(location: field.offset(from: field.beginningOfDocument, to: range.start),
      length: field.offset(from: range.start, to: range.end))
    #endif
  }
  func edited() -> Bool {
    guard field.isEnabled else { return false }
    #if os(macOS)
    let raw = field.currentEditor()?.string ?? field.stringValue
    #else
    let raw = field.text ?? ""
    #endif
    let (next, caret) = groups.normalize(previous: value, edited: raw,
      caret: selection?.location ?? raw.utf16.count)
    let changed = next != value
    value = next
    if raw != next {
      #if os(macOS)
      field.stringValue = next
      field.currentEditor()?.string = next
      #else
      field.text = next
      #endif
      select(caret, caret)
    }
    redraw()
    return changed
  }
  private func select(_ a: Int, _ b: Int) {
    let start = min(a, b), end = max(a, b)
    #if os(macOS)
    field.currentEditor()?.selectedRange = NSRange(location: start, length: end - start)
    #else
    if let from = field.position(from: field.beginningOfDocument, offset: start),
      let to = field.position(from: field.beginningOfDocument, offset: end) {
      field.selectedTextRange = field.textRange(from: from, to: to)
    }
    #endif
    redraw()
  }
  fileprivate func position(_ x: CGFloat) -> Int {
    min(value.utf8.count, groups.cells(in: bounds).prefix { x > $0.midX }.count)
  }
  override var intrinsicContentSize: CGSize { CGSize(width: 360, height: 52) }
  #if os(macOS)
  override func viewDidMoveToWindow() {
    super.viewDidMoveToWindow()
    responderObservation = window?.observe(\.firstResponder, options: [.new]) { [weak self] _, _ in
      self?.observeSelection()
    }
    observeSelection()
  }
  private func observeSelection() {
    let center = NotificationCenter.default
    center.removeObserver(self, name: NSTextView.didChangeSelectionNotification, object: nil)
    if let editor = field.currentEditor() {
      center.addObserver(self, selector: #selector(redrawSelection(_:)),
        name: NSTextView.didChangeSelectionNotification, object: editor)
    }
    redraw()
  }
  @objc private func redrawSelection(_ notification: Notification) { redraw() }
  override func hitTest(_ point: NSPoint) -> NSView? { super.hitTest(point) == nil ? nil : self }
  override func mouseDown(with event: NSEvent) {
    guard field.isEnabled else { return }
    let old = selection?.location
    if field.currentEditor() == nil { window?.makeFirstResponder(field) }
    let offset = position(convert(event.locationInWindow, from: nil).x)
    anchor = event.modifierFlags.contains(.shift) ? old ?? offset : offset
    if event.clickCount > 1 { select(0, value.utf8.count) } else { select(anchor, offset) }
  }
  override func mouseDragged(with event: NSEvent) {
    select(anchor, position(convert(event.locationInWindow, from: nil).x))
  }
  override func viewDidChangeEffectiveAppearance() { super.viewDidChangeEffectiveAppearance(); redraw() }
  #else
  override func sizeThatFits(_ size: CGSize) -> CGSize { intrinsicContentSize }
  #endif

  override func draw(_ rect: CGRect) {
    groups.draw(in: self, digits: value, masked: masked, selected: selection, enabled: field.isEnabled)
  }
}

// A static code has no field editor, input delegate or clipboard commands.
final class NativeOTPDisplay: NativeView {
  let groups: OTPGroups
  private var value = ""

  init(_ command: EidosCommand) {
    groups = OTPGroups(ends: command.index)
    super.init(frame: .zero)
    #if os(macOS)
    setAccessibilityElement(true)
    setAccessibilityRole(.staticText)
    setAccessibilityLabel(string(command.label))
    #else
    isOpaque = false
    isAccessibilityElement = true
    accessibilityTraits = .staticText
    accessibilityLabel = string(command.label)
    #endif
    setValue(string(command.text))
  }
  required init?(coder: NSCoder) { fatalError("init(coder:) unsupported") }

  func setValue(_ text: String) {
    value = text
    var grouped = ""
    for (i, digit) in text.enumerated() {
      if i > 0 && groups.endsGroup(i - 1) { grouped.append(" ") }
      grouped.append(digit)
    }
    #if os(macOS)
    setAccessibilityValue(grouped)
    needsDisplay = true
    #else
    accessibilityValue = grouped
    setNeedsDisplay()
    #endif
  }

  override var intrinsicContentSize: CGSize { CGSize(width: 360, height: 52) }
  #if os(macOS)
  override var isFlipped: Bool { true }
  override func hitTest(_ point: NSPoint) -> NSView? { nil }
  override func viewDidChangeEffectiveAppearance() { super.viewDidChangeEffectiveAppearance(); needsDisplay = true }
  #else
  override func sizeThatFits(_ size: CGSize) -> CGSize { intrinsicContentSize }
  override func hitTest(_ point: CGPoint, with event: UIEvent?) -> UIView? { nil }
  #endif

  override func draw(_ rect: CGRect) {
    groups.draw(in: self, digits: value, masked: false, selected: nil, enabled: true)
  }
}

private extension OTPGroups {
  func draw(in view: NativeView, digits value: String, masked: Bool, selected: NSRange?, enabled: Bool) {
    guard view.bounds.width > 0, view.bounds.height > 0 else { return }
    #if os(macOS)
    guard let context = NSGraphicsContext.current?.cgContext else { return }
    let accent = OTPColor.controlAccentColor, border = OTPColor.separatorColor
    let ink = OTPColor.labelColor, fill = OTPColor.textBackgroundColor
    #else
    guard let context = UIGraphicsGetCurrentContext() else { return }
    let accent = view.tintColor ?? .systemBlue, border = OTPColor.separator
    let ink = OTPColor.label, fill = OTPColor.secondarySystemBackground
    #endif
    let cells = cells(in: view.bounds)
    let digits = Array(value.utf8)
    context.setAlpha(enabled ? 1 : 0.5)
    var first = 0
    for (last, cell) in cells.enumerated() where endsGroup(last) {
      let frame = cells[first].union(cell).insetBy(dx: 1, dy: 1)
      let radius = min(9, frame.width / 2)
      let path = CGPath(roundedRect: frame, cornerWidth: radius, cornerHeight: radius, transform: nil)
      context.addPath(path)
      context.setFillColor(fill.cgColor)
      context.setStrokeColor(border.cgColor)
      context.setLineWidth(1)
      context.drawPath(using: .fillStroke)
      for i in first...last {
        let box = cells[i]
        if i != first {
          context.setStrokeColor(border.cgColor)
          context.setLineWidth(1)
          context.move(to: CGPoint(x: box.minX, y: frame.minY))
          context.addLine(to: CGPoint(x: box.minX, y: frame.maxY))
          context.strokePath()
        }
        if let selected, selected.length == 0 ? i == min(selected.location, cells.count - 1)
          : NSLocationInRange(i, selected) {
          context.addPath(CGPath(roundedRect: box.insetBy(dx: 2, dy: 2), cornerWidth: 6, cornerHeight: 6, transform: nil))
          context.setFillColor(accent.withAlphaComponent(0.15).cgColor)
          context.setStrokeColor(accent.cgColor)
          context.setLineWidth(2)
          context.drawPath(using: .fillStroke)
        }
        guard i < digits.count else { continue }
        let glyph: NSString = masked ? "•" : String(UnicodeScalar(digits[i])) as NSString
        let font = OTPFont.monospacedDigitSystemFont(ofSize: min(28, box.width * 0.72, box.height * 0.62), weight: .medium)
        let attributes: [NSAttributedString.Key: Any] = [.font: font, .foregroundColor: ink]
        let size = glyph.size(withAttributes: attributes)
        glyph.draw(at: CGPoint(x: box.midX - size.width / 2, y: box.midY - size.height / 2), withAttributes: attributes)
      }
      first = last + 1
    }
  }
}
