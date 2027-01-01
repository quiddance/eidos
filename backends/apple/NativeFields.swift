#if os(macOS)
  import AppKit
  final class NativeBadge: NSTextField {
    var automaticFill = true
    var automaticRadius = true
    convenience init(_ value: String, label: String) {
      self.init(frame: .zero)
      isEditable = false
      isSelectable = false
      isBezeled = false
      drawsBackground = false
      wantsLayer = true
      alignment = .center
      font = .systemFont(ofSize: NSFont.smallSystemFontSize, weight: .semibold)
      stringValue = value
      if !label.isEmpty { setAccessibilityLabel(label) }
      updateFill()
    }
    override func hitTest(_ point: NSPoint) -> NSView? { nil }
    override func viewDidChangeEffectiveAppearance() {
      super.viewDidChangeEffectiveAppearance()
      updateFill()
    }
    func updateFill() {
      if automaticFill {
        effectiveAppearance.performAsCurrentDrawingAppearance {
          layer?.backgroundColor = NSColor.labelColor.withAlphaComponent(0.12).cgColor
        }
      }
      if automaticRadius { layer?.cornerRadius = bounds.height / 2 }
    }
    override func layout() {
      super.layout()
      updateFill()
    }
    override func draw(_ dirtyRect: NSRect) {
      let size = cell?.cellSize ?? .zero
      cell?.draw(
        withFrame: NSRect(
          x: 6, y: (bounds.height - size.height) / 2,
          width: max(0, bounds.width - 12), height: size.height), in: self)
    }
    var badgeSize: CGSize {
      let size = cell?.cellSize ?? .zero
      return CGSize(width: ceil(size.width) + 12, height: ceil(size.height) + 4)
    }
  }

  typealias NativeSegments = NSSegmentedControl
#else
  import UIKit

  extension UITextField {
    // The software number and decimal pads have no Return key.
    func enableNumericSubmit() {
      let toolbar = UIToolbar()
      toolbar.items = [
        UIBarButtonItem(systemItem: .flexibleSpace),
        UIBarButtonItem(barButtonSystemItem: .done, target: self, action: #selector(eidosDone)),
      ]
      toolbar.sizeToFit()
      inputAccessoryView = toolbar
    }

    @objc private func eidosDone() {
      if delegate?.textFieldShouldReturn?(self) == true { resignFirstResponder() }
    }
  }

  final class NativeBadge: UILabel {
    var automaticFill = true
    var automaticRadius = true
    convenience init(_ value: String, label: String) {
      self.init(frame: .zero)
      isUserInteractionEnabled = false
      isOpaque = false
      clipsToBounds = true
      textAlignment = .center
      font = .preferredFont(forTextStyle: .caption1)
      adjustsFontForContentSizeCategory = true
      text = value
      if !label.isEmpty {
        accessibilityLabel = label
        accessibilityValue = value
      }
      updateFill()
    }
    func updateFill() {
      if automaticFill { backgroundColor = .secondarySystemFill }
      if automaticRadius { layer.cornerRadius = bounds.height / 2 }
    }
    override func layoutSubviews() {
      super.layoutSubviews()
      if automaticRadius { layer.cornerRadius = bounds.height / 2 }
    }
    var badgeSize: CGSize {
      let size = intrinsicContentSize
      return CGSize(width: ceil(size.width) + 14, height: ceil(size.height) + 6)
    }
  }

  final class NativeSegments: UISegmentedControl {
    private var hitInset: CGFloat = 0
    func place(in slot: CGRect) {
      let height = intrinsicContentSize.height
      hitInset = height > 0 ? max(0, (slot.height - height) / 2) : 0
      frame = slot.insetBy(dx: 0, dy: hitInset)
    }
    override func point(inside point: CGPoint, with event: UIEvent?) -> Bool {
      bounds.insetBy(dx: 0, dy: -hitInset).contains(point)
    }
  }
#endif

final class SegmentBinding: NSObject {
  let view = NativeSegments(frame: .zero)
  var model: NativeChoiceState?
  var emit: (Data) -> Void = { _ in }

  init(label: String) {
    super.init()
    #if os(macOS)
      view.setAccessibilityLabel(label)
      view.trackingMode = .selectOne
      view.target = self
      view.action = #selector(select)
    #else
      view.accessibilityLabel = label
      view.addTarget(self, action: #selector(select), for: .valueChanged)
    #endif
  }

  @objc private func select() {
    guard let model, view.isEnabled else { return }
    #if os(macOS)
      let index = view.selectedSegment
    #else
      let index = view.selectedSegmentIndex
    #endif
    if model.items.indices.contains(index) { emit(model.event(index)) }
  }

  func update(_ properties: Data) {
    let next = NativeChoiceState(properties)
    if model?.revision != next.revision {
      #if os(macOS)
        view.segmentCount = next.items.count
        for (index, item) in next.items.enumerated() {
          view.setLabel(item.1, forSegment: index)
        }
      #else
        view.removeAllSegments()
        for (index, item) in next.items.enumerated() {
          view.insertSegment(withTitle: item.1, at: index, animated: false)
        }
      #endif
    }
    model = next
    #if os(macOS)
      view.selectedSegment = next.selected ?? -1
    #else
      view.selectedSegmentIndex = next.selected ?? UISegmentedControl.noSegment
    #endif
  }

  func measure(_ size: CGSize) -> CGSize {
    let fit = view.intrinsicContentSize
    #if os(macOS)
      return CGSize(width: min(size.width, max(0, fit.width)), height: max(24, fit.height))
    #else
      return CGSize(width: min(size.width, max(0, fit.width)), height: max(44, fit.height))
    #endif
  }

  func dispose() {
    emit = { _ in }
    #if os(macOS)
      view.target = nil
      view.action = nil
    #else
      view.removeTarget(self, action: nil, for: .allEvents)
    #endif
  }
}

struct NativeHelp {
  var tip = ""
  var message = ""
  var buttonHint = ""
  // An explicitly empty hint suppresses automatic tooltip help.
  private var detailHint: String?
  #if !os(macOS)
    var interaction: UIToolTipInteraction?
  #endif
  mutating func apply(_ command: EidosCommand, to view: NativeView) {
    let target = (view as? NativeOTP)?.field ?? view
    if command.op == 53 {
      detailHint = string(command.label)
      let value = string(command.text)
      #if os(macOS)
        // Keep the editable control value and button state independent of speech.
        if let button = target as? NativeButton {
          button.spokenValue = value.isEmpty ? nil : value
        } else if let label = target as? NativeTextLabel {
          label.spokenValue = value.isEmpty ? nil : value
        } else if let image = target as? NativeSymbol {
          image.spokenValue = value.isEmpty ? nil : value
        }
      #else
        target.accessibilityValue = value.isEmpty ? nil : value
      #endif
    } else if command.op == 52 {
      guard target is NativeButton else { return }
      buttonHint = string(command.text)
    } else if command.op == 33 {
      tip = string(command.text)
      #if os(macOS)
        target.toolTip = tip.isEmpty ? nil : tip
      #else
        if let interaction { target.removeInteraction(interaction) }
        interaction = tip.isEmpty ? nil : UIToolTipInteraction(defaultToolTip: tip)
        if let interaction { target.addInteraction(interaction) }
      #endif
    } else {
      message = string(command.text)
      var label = string(command.label)
      #if os(macOS)
        target.setAccessibilityRequired(command.index == 1)
      #else
        if command.index == 1 { label += ", " + String(localized: "Required") }
      #endif
      if command.checked != 0 { label += ", " + String(localized: "Invalid") }
      #if os(macOS)
        target.setAccessibilityLabel(label)
      #else
        target.accessibilityLabel = label
      #endif
    }
    let hint = detailHint ?? (buttonHint.isEmpty
      ? [message, tip].filter { !$0.isEmpty }.joined(separator: ". ") : buttonHint)
    #if os(macOS)
      let help = hint.isEmpty && detailHint == nil ? nil : hint
      target.setAccessibilityHelp(help)
      if target is NativeButton || detailHint != nil {
        (target as? NSControl)?.cell?.setAccessibilityHelp(help)
      }
    #else
      target.accessibilityHint = hint.isEmpty ? nil : hint
    #endif
  }
}

// Plain inputs keep the platform editor and use the same inset for its
// placeholder, idle text and selection. Other fields retain native geometry.
#if os(macOS)
  final class NativeInputCell: NSTextFieldCell {
    var plainInsets: CGSize?
    private static let metrics = NSLayoutManager()
    private weak var selectionEditor: NSTextView?
    private var savedForeground: Any?
    private var inheritSelectionForeground = false

    func setInheritedSelection(_ enabled: Bool, for field: NativeInput) {
      inheritSelectionForeground = enabled
      if let editor = field.currentEditor() as? NSTextView {
        updateSelection(editor)
      } else {
        // A shared editor may already belong to another control.
        selectionEditor = nil
        savedForeground = nil
      }
    }

    private func updateSelection(_ editor: NSTextView) {
      guard inheritSelectionForeground else {
        restoreSelection(editor)
        return
      }
      guard let foreground = editor.selectedTextAttributes[.foregroundColor] else { return }
      selectionEditor = editor
      savedForeground = foreground
      editor.selectedTextAttributes[.foregroundColor] = nil
    }

    private func restoreSelection(_ editor: NSText) {
      guard let active = selectionEditor, active === editor else { return }
      if active.selectedTextAttributes[.foregroundColor] == nil, let savedForeground {
        active.selectedTextAttributes[.foregroundColor] = savedForeground
      }
      selectionEditor = nil
      savedForeground = nil
    }

    override func endEditing(_ editor: NSText) {
      restoreSelection(editor)
      super.endEditing(editor)
    }

    override func drawingRect(forBounds bounds: NSRect) -> NSRect {
      guard let inset = plainInsets else { return super.drawingRect(forBounds: bounds) }
      var rect = bounds.insetBy(dx: min(inset.width, bounds.width / 2),
                                dy: min(inset.height, bounds.height / 2))
      if let font {
        let height = Self.metrics.defaultLineHeight(for: font)
        rect = rect.insetBy(dx: 0, dy: max(0, (rect.height - height) / 2))
      }
      return rect
    }

    override func edit(withFrame rect: NSRect, in view: NSView, editor: NSText,
                       delegate: Any?, event: NSEvent?) {
      let frame = plainInsets == nil ? rect : drawingRect(forBounds: rect)
      super.edit(withFrame: frame, in: view, editor: editor, delegate: delegate, event: event)
      if let editor = editor as? NSTextView, (view as? NativeInput)?.currentEditor() === editor {
        updateSelection(editor)
      }
    }

    override func select(withFrame rect: NSRect, in view: NSView, editor: NSText,
                         delegate: Any?, start: Int, length: Int) {
      let frame = plainInsets == nil ? rect : drawingRect(forBounds: rect)
      super.select(withFrame: frame, in: view, editor: editor, delegate: delegate,
                   start: start, length: length)
      if let editor = editor as? NSTextView, (view as? NativeInput)?.currentEditor() === editor {
        updateSelection(editor)
      }
    }
  }
#else
  final class NativeInput: UITextField {
    var placeholderLabel = ""
    var hasExplicitPlaceholder = false
    private(set) var plainInsets: CGSize?
    func makePlain(_ insets: CGSize) {
      plainInsets = insets
      borderStyle = .none
      invalidateIntrinsicContentSize()
      setNeedsLayout()
    }

    override func textRect(forBounds bounds: CGRect) -> CGRect {
      guard let inset = plainInsets else { return super.textRect(forBounds: bounds) }
      return bounds.insetBy(dx: min(inset.width, bounds.width / 2),
                            dy: min(inset.height, bounds.height / 2))
    }
    override func editingRect(forBounds bounds: CGRect) -> CGRect {
      plainInsets == nil ? super.editingRect(forBounds: bounds) : textRect(forBounds: bounds)
    }
    override func placeholderRect(forBounds bounds: CGRect) -> CGRect {
      plainInsets == nil ? super.placeholderRect(forBounds: bounds) : textRect(forBounds: bounds)
    }
    override func sizeThatFits(_ size: CGSize) -> CGSize {
      var fit = super.sizeThatFits(size)
      if let inset = plainInsets {
        fit.width += 2 * inset.width
        fit.height += 2 * inset.height
      }
      return fit
    }
  }
#endif
