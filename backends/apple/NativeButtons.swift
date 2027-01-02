#if os(macOS)
import AppKit
private final class ButtonContent: NSView {
  var updateForeground: (() -> Void)?
  override func viewDidMoveToWindow() {
    super.viewDidMoveToWindow()
    let center = NotificationCenter.default
    for name in [NSWindow.didBecomeKeyNotification, NSWindow.didResignKeyNotification] {
      center.removeObserver(self, name: name, object: nil)
      if let window {
        center.addObserver(self, selector: #selector(refresh), name: name, object: window)
      }
    }
    refresh()
  }
  @objc private func refresh() { updateForeground?() }
  override var isFlipped: Bool { true }
  override func hitTest(_ point: NSPoint) -> NSView? { nil }
  override func accessibilityChildren() -> [Any]? { [] }
}
final class NativeSymbolCell: NSImageCell {
  override func accessibilityValue() -> Any? {
    (controlView as? NativeSymbol)?.spokenValue ?? super.accessibilityValue()
  }
}

class NativeSymbol: NSImageView {
  var isDecorativeTemplate = false
  var projectsTemplate = false {
    didSet { if oldValue != projectsTemplate { needsDisplay = true } }
  }
  override func draw(_ dirtyRect: NSRect) {
    if !projectsTemplate { super.draw(dirtyRect) }
  }
  override class var cellClass: AnyClass? { get { NativeSymbolCell.self } set {} }
  var spokenValue: String?
  override func accessibilityValue() -> Any? { spokenValue ?? super.accessibilityValue() }
  override var acceptsFirstResponder: Bool { false }
}

// Decorative symbols need no spoken value. Keep AppKit's native image-cell drawing.
private final class DecorativeSymbol: NativeSymbol {
  override class var cellClass: AnyClass? { get { NSImageCell.self } set {} }
}

private func hideDecorativeSymbol(_ view: NSImageView) {
  // AppKit may expose the image cell directly in the window's AX children.
  view.setAccessibilityElement(false)
  view.setAccessibilityChildren([])
  view.cell?.setAccessibilityElement(false)
  view.refusesFirstResponder = true
}
#else
import UIKit
typealias NativeSymbol = UIImageView
#endif

func nativeSymbolName(_ name: String) -> String {
  let symbol: String
  switch name {
  case "add": symbol = "plus"
  case "remove": symbol = "minus"
  case "close": symbol = "xmark"
  case "search": symbol = "magnifyingglass"
  case "settings": symbol = "gearshape"
  case "back": symbol = "chevron.backward"
  case "forward": symbol = "chevron.forward"
  case "disclosure-end": symbol = "chevron.forward"
  case "disclosure-down": symbol = "chevron.down"
  case "check": symbol = "checkmark"
  case "delete": symbol = "trash"
  case "more": symbol = "ellipsis"
  case "note": symbol = "note.text"
  case "checklist": symbol = "checklist"
  case "link": symbol = "link"
  default: symbol = "questionmark"
  }
  return symbol
}

func makeSymbol(_ name: String, label: String, registry: EidosNativeRegistry? = nil) -> NativeSymbol {
  let parts = name.split(separator: ":", maxSplits: 1, omittingEmptySubsequences: false)
  let symbol = nativeSymbolName(String(parts[0]))
  let key = parts.count == 2 ? String(parts[1]) : ""
  let template = registry?.templateImages[key]
  if parts[0] == "required", template == nil {
    preconditionFailure("Missing required template image: \(key)")
  }
  #if os(macOS)
    let view = label.isEmpty ? DecorativeSymbol() : NativeSymbol()
    view.image = template ?? NSImage(
      systemSymbolName: symbol, accessibilityDescription: label.isEmpty ? nil : label)
    view.imageScaling = .scaleProportionallyUpOrDown
    if label.isEmpty {
      view.isDecorativeTemplate = template != nil
      hideDecorativeSymbol(view)
    } else {
      view.setAccessibilityElement(true)
      view.setAccessibilityLabel(label)
      view.cell?.setAccessibilityLabel(label)
    }
  #else
    let view = UIImageView(image: template ?? UIImage(systemName: symbol))
    view.contentMode = .scaleAspectFit
    view.isAccessibilityElement = !label.isEmpty
    view.accessibilityLabel = label.isEmpty ? nil : label
    view.tintColor = .label
  #endif
  return view
}

extension NativeButton {
  func installContent(_ label: String) {
    #if os(macOS)
      let container = ButtonContent(frame: bounds)
      container.autoresizingMask = [.width, .height]
      container.setAccessibilityElement(false)
      setAccessibilityElement(true)
      setAccessibilityRole(.button)
      setAccessibilityLabel(label)
      setAccessibilityChildren([])
    #else
      let container = UIView(frame: bounds)
      container.autoresizingMask = [.flexibleWidth, .flexibleHeight]
      container.isUserInteractionEnabled = false
      container.accessibilityElementsHidden = true
      isAccessibilityElement = true
      accessibilityTraits.insert(.button)
      accessibilityLabel = label
    #endif
    addSubview(container)
    decoration = container
  }

  func observedState(inside: Bool, pressed: Bool) {
    guard let observe else { return }
    let bits: UInt8 = isEnabled ? (inside ? 1 : 0) | (pressed ? 2 : 0) : 4
    guard bits != reported else { return }
    reported = bits
    DispatchQueue.main.async { [weak self] in
      guard self != nil else { return }
      observe(bits)
    }
  }
}

extension EidosHost {
  // Track the few text and symbol views that inherit a button's foreground.
  // A reactive change on the button need only update its own decoration.
  func attachDecoration(_ id: UInt32, parent: UInt32) {
    guard let owner = kinds[parent] == 15 ? parent : decorationOwners[parent] else { return }
    decorationOwners[id] = owner
    if kinds[id] == 2 { hideDecorativeText(id) }
    #if os(macOS)
      if let image = views[id] as? NativeImageView {
        image.buttonDecoration = true
        hideDecorativeSymbol(image)
      } else if kinds[id] == 16, let symbol = views[id] as? NSImageView {
        hideDecorativeSymbol(symbol)
      } else {
        views[id]?.setAccessibilityElement(false)
      }
      if let content = (views[owner] as? NativeButton)?.decoration as? ButtonContent,
        content.updateForeground == nil {
        content.updateForeground = { [weak self] in
          guard let self, let labels = self.buttonLabels[owner] else { return }
          for label in labels { self.inheritForeground(label, from: owner) }
        }
      }
    #endif
    if kinds[id] == 2 || kinds[id] == 16 {
      buttonLabels[owner, default: []].insert(id)
      inheritForeground(id, from: owner)
    }
  }

  func inheritForeground(_ id: UInt32, from owner: UInt32) {
    let childMask = appearances[id]?.mask ?? 0
    guard childMask & (2 | (1 << 22)) == 0 else { return }
    #if os(macOS)
      guard childMask & (1 << 29) == 0 else { return }
    #endif
    let mask = appearances[owner]?.mask ?? 0
    let prominent = mask & (1 << 15) != 0 && mask & 53 == 0
    let destructive = mask & (1 << 17) != 0
    #if os(macOS)
      let button = views[owner] as? NativeButton
      // AppKit removes the accent fill when the window loses key status.
      let accented = prominent && button?.isBordered == true && button?.window?.isKeyWindow == true
      let tint: NSColor = button?.contentTintColor ??
        (destructive ? .systemRed : accented ? .alternateSelectedControlTextColor : .controlTextColor)
      (views[id] as? NSTextField)?.textColor = tint
      (views[id] as? NSImageView)?.contentTintColor = tint
      templateLayers?.schedule()
    #else
      let button = views[owner] as? NativeButton
      let tint: UIColor = mask & 2 != 0 ? (button?.titleColor(for: .normal) ?? .label) :
        (destructive ? .systemRed : prominent ? .white : (button?.tintColor ?? .tintColor))
      // A list row uses the system label color on its selection fill.
      // Keep the accent on the glyph and honor an explicit foreground.
      let listLabel = button?.rowSelected != nil && mask & 2 == 0 && !destructive && !prominent
      (views[id] as? UILabel)?.textColor = listLabel ? .label : tint
      (views[id] as? UIImageView)?.tintColor = tint
    #endif
  }
}

extension NativeButton {
  func applyActionRole(_ mask: UInt32) {
    guard actionRole != 0 else { return }
    let symbol: String?
    switch actionRole {
    case 1: symbol = actionChecked ? "checkmark" : nil
    case 3, 4: symbol = "chevron.down"
    case 6: symbol = actionChecked ? "chevron.down" : "chevron.forward"
    case 7: symbol = "chevron.up.chevron.down"
    default: symbol = nil
    }
    let split = (actionRole == 4 || actionRole == 5) && mask & 53 == 0
    #if os(macOS)
      if actionRole == 2 {
        var attributes: [NSAttributedString.Key: Any] = [
          .underlineStyle: NSUnderlineStyle.single.rawValue,
          .foregroundColor: contentTintColor ?? NSColor.linkColor,
        ]
        attributes[.font] = font
        attributedTitle = NSAttributedString(string: title, attributes: attributes)
        return
      }
      image = symbol.flatMap { NSImage(systemSymbolName: $0, accessibilityDescription: nil) }
      imagePosition = actionRole == 4 ? .imageOnly : actionRole == 3 || actionRole == 7 ? .imageTrailing : .imageLeading
      // The chevron supplies its own spoken description unless both peers have a name.
      if actionRole == 3 || actionRole == 4 {
        setAccessibilityLabel(title)
        cell?.setAccessibilityLabel(title)
      }
      if split {
        isBordered = false
        wantsLayer = true
        layer?.backgroundColor = NSColor.controlAccentColor.withAlphaComponent(actionRole == 4 ? 0.26 : 0.16).cgColor
        layer?.cornerRadius = 6
        let left = (actionRole == 5) != (userInterfaceLayoutDirection == .rightToLeft)
        layer?.maskedCorners = left ? [.layerMinXMinYCorner, .layerMinXMaxYCorner] : [.layerMaxXMinYCorner, .layerMaxXMaxYCorner]
      }
    #else
      if actionRole == 2 {
        if mask & 2 == 0 { setTitleColor(.link, for: .normal) }
        return
      }
      var config = split ? UIButton.Configuration.filled() : configuration ?? .plain()
      config.title = actionRole == 4 ? nil : title(for: .normal)
      config.image = symbol.flatMap { UIImage(systemName: $0) }
      config.imagePlacement = actionRole == 3 || actionRole == 7 ? .trailing : .leading
      config.imagePadding = 6
      config.preferredSymbolConfigurationForImage = .init(textStyle: .footnote, scale: .small)
      config.titleLineBreakMode = .byTruncatingTail
      config.contentInsets = NSDirectionalEdgeInsets(top: 4, leading: 12, bottom: 4, trailing: 12)
      if mask & 2 != 0 { config.baseForegroundColor = titleColor(for: .normal) }
      if split {
        config.cornerStyle = .fixed
        config.background.cornerRadius = 0
        if actionRole == 4 { config.baseBackgroundColor = tintColor.withAlphaComponent(0.85) }
        layer.cornerRadius = 10
        layer.masksToBounds = true
        let left = (actionRole == 5) != (effectiveUserInterfaceLayoutDirection == .rightToLeft)
        layer.maskedCorners = left ? [.layerMinXMinYCorner, .layerMinXMaxYCorner] : [.layerMaxXMinYCorner, .layerMaxXMaxYCorner]
      }
      configuration = config
    #endif
  }
}
