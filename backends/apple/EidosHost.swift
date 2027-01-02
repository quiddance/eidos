import Foundation

#if os(macOS)
  import AppKit
  final class NativeButtonCell: NSButtonCell {
    override func accessibilityValue() -> Any? {
      (controlView as? NativeButton)?.spokenValue ?? super.accessibilityValue()
    }
    override var isHighlighted: Bool {
      didSet { (controlView as? NativeButton)?.refreshState(pressed: isHighlighted) }
    }
    // AppKit can change the highlight during native tracking without going
    // through the public isHighlighted setter (including drag-out and reentry).
    override func highlight(_ flag: Bool, withFrame frame: NSRect, in view: NSView) {
      super.highlight(flag, withFrame: frame, in: view)
      if let button = view as? NativeButton, button.hasFeedback {
        button.refreshState(pressed: flag)
      }
    }
    // AppKit normally tracks only the title and image of a borderless button.
    override func hitTest(for event: NSEvent, in frame: NSRect, of view: NSView) -> NSCell.HitResult {
      guard !isBordered, isEnabled else { return super.hitTest(for: event, in: frame, of: view) }
      let point = view.convert(event.locationInWindow, from: nil)
      if let button = view as? NativeButton, button.hasFeedback && !button.containsFeedbackPoint(point) {
        return []
      }
      return frame.contains(point) ? [.contentArea, .trackableArea] : []
    }
    override func drawTitle(_ title: NSAttributedString, withFrame frame: NSRect, in view: NSView) -> NSRect {
      guard let button = view as? NativeButton, (button.leading || button.trailing), button.image == nil else {
        return super.drawTitle(title, withFrame: frame, in: view)
      }
      var rect = frame
      let inset = min(12, view.bounds.width / 2)
      rect.origin.x = view.bounds.minX + inset
      rect.size.width = view.bounds.width - 2 * inset
      return super.drawTitle(title, withFrame: rect, in: view)
    }
  }
  final class NativeButton: NSButton {
    var spokenValue: String?
    override func accessibilityValue() -> Any? { spokenValue ?? super.accessibilityValue() }
    var arrows: NativeArrows?
    private var grid: FlippedView? {
      guard let parent = superview as? FlippedView, parent.gridColumns > 0 else { return nil }
      return parent
    }
    override var acceptsFirstResponder: Bool {
      arrows == nil && grid == nil ? super.acceptsFirstResponder : isEnabled
    }
    override var canBecomeKeyView: Bool {
      guard let grid else { return super.canBecomeKeyView }
      return grid.tabStop === self
    }
    override func keyDown(with event: NSEvent) {
      if arrows?.handle(event) == true || grid?.moveFocus(from: self, event: event) == true { return }
      super.keyDown(with: event)
    }
    override class var cellClass: AnyClass? { get { NativeButtonCell.self } set {} }
    var leading = false
    var trailing = false
    private var area: NSTrackingArea?
    private var resting: CGColor?
    private var hover: CGColor?
    private var inside = false
    private var feedback: (hover: NSColor, pressed: NSColor, duration: TimeInterval)?
    var hasFeedback: Bool { feedback != nil }
    private var trackingPress = false
    private let fillAnimation = "eidos.buttonHover"
    var iconTile = false
    var accentOpacity: CGFloat = 0
    var actionRole: UInt32 = 0
    var actionChecked = false
    var rowSelected: Bool?
    var decoration: NativeView?
    var preserveDisabledContent = false
    var reported: UInt8?
    var observe: ((UInt8) -> Void)? { didSet { updateTracking() } }
    var middleClick: (() -> Void)?
    private var trackingMiddle = false
    override var isEnabled: Bool {
      didSet {
        if !isEnabled { trackingMiddle = false }
        updateFill()
      }
    }
    override func viewDidHide() {
      trackingMiddle = false
      super.viewDidHide()
    }
    override func viewWillMove(toWindow newWindow: NSWindow?) {
      trackingMiddle = false
      super.viewWillMove(toWindow: newWindow)
    }
    private func acceptsMiddleEvent(_ event: NSEvent) -> Bool {
      guard isEnabled, !isHiddenOrHasHiddenAncestor, let window, event.window === window else { return false }
      let point = convert(event.locationInWindow, from: nil)
      return visibleRect.contains(point) && (!hasFeedback || containsFeedbackPoint(point))
    }
    override func otherMouseDown(with event: NSEvent) {
      guard event.buttonNumber == 2, middleClick != nil else {
        super.otherMouseDown(with: event)
        return
      }
      trackingMiddle = acceptsMiddleEvent(event)
    }
    override func otherMouseUp(with event: NSEvent) {
      guard event.buttonNumber == 2, let middleClick else {
        super.otherMouseUp(with: event)
        return
      }
      let armed = trackingMiddle
      trackingMiddle = false
      if armed && acceptsMiddleEvent(event) { middleClick() }
    }
    func setFeedback(hover: NSColor?, pressed: NSColor?, duration: TimeInterval) {
      let wasCustom = hasFeedback
      if let hover, let pressed {
        wantsLayer = true
        feedback = (hover, pressed, duration)
      } else {
        feedback = nil
        layer?.removeAnimation(forKey: fillAnimation)
        layer?.backgroundColor = resting
      }
      if wasCustom != hasFeedback, let area {
        removeTrackingArea(area)
        self.area = nil
        if feedback == nil && self.hover == nil && observe == nil { inside = false }
      }
      updateTracking()
    }
    override func viewDidChangeEffectiveAppearance() {
      super.viewDidChangeEffectiveAppearance()
      if accentOpacity > 0 || (iconTile && rowSelected == true) {
        effectiveAppearance.performAsCurrentDrawingAppearance {
          if iconTile && rowSelected == true { layer?.borderColor = NSColor.controlAccentColor.cgColor }
          if accentOpacity > 0 {
            resting = NSColor.controlAccentColor.withAlphaComponent(accentOpacity).cgColor
            layer?.backgroundColor = resting
          }
        }
      }
      if feedback != nil || accentOpacity > 0 { updateFill() }
    }
    func containsFeedbackPoint(_ point: NSPoint) -> Bool {
      guard bounds.contains(point) else { return false }
      let radius = min(layer?.cornerRadius ?? 0, bounds.width / 2, bounds.height / 2)
      let dx = max(0, abs(point.x - bounds.midX) - (bounds.width / 2 - radius))
      let dy = max(0, abs(point.y - bounds.midY) - (bounds.height / 2 - radius))
      return dx * dx + dy * dy <= radius * radius
    }
    override func hitTest(_ point: NSPoint) -> NSView? {
      if feedback != nil && !containsFeedbackPoint(convert(point, from: superview)) { return nil }
      return super.hitTest(point)
    }
    func refreshState(pressed: Bool, animate: Bool = false) {
      decoration?.alphaValue = isEnabled ? (pressed && feedback == nil ? 0.7 : 1) : (preserveDisabledContent ? 1 : 0.5)
      if let feedback, let layer {
        let fill: NSColor? = !isEnabled ? nil : pressed ? feedback.pressed :
          inside && !trackingPress ? feedback.hover : nil
        let old = layer.presentation()?.backgroundColor ?? layer.backgroundColor
        effectiveAppearance.performAsCurrentDrawingAppearance {
          layer.backgroundColor = fill?.cgColor ?? resting
        }
        layer.removeAnimation(forKey: fillAnimation)
        if animate && isEnabled && !pressed && !trackingPress && feedback.duration > 0
          && !NSWorkspace.shared.accessibilityDisplayShouldReduceMotion {
          let transition = CABasicAnimation(keyPath: "backgroundColor")
          transition.fromValue = old ?? NSColor.clear.cgColor
          transition.toValue = layer.backgroundColor ?? NSColor.clear.cgColor
          transition.duration = feedback.duration
          transition.timingFunction = CAMediaTimingFunction(name: .easeOut)
          layer.add(transition, forKey: fillAnimation)
        }
      }
      observedState(inside: inside, pressed: pressed)
    }
    // The cell can complete keyboard or pointer tracking by resetting its
    // highlight internally without calling the public highlighted setter.
    override func performClick(_ sender: Any?) {
      super.performClick(sender)
      refreshState(pressed: isHighlighted)
    }
    override func mouseDown(with event: NSEvent) {
      // Paint before AppKit enters its synchronous tracking loop. The cell
      // still owns tracking, cancellation and delivery of the native action.
      trackingPress = hasFeedback && isEnabled && event.type == .leftMouseDown
        && containsFeedbackPoint(convert(event.locationInWindow, from: nil))
      if trackingPress {
        inside = true
        refreshState(pressed: true)
      }
      defer {
        trackingPress = false
        if hasFeedback {
          inside = window.map { containsFeedbackPoint(convert($0.mouseLocationOutsideOfEventStream, from: nil)) } ?? false
        }
        refreshState(pressed: hasFeedback ? false : isHighlighted)
      }
      super.mouseDown(with: event)
    }
    private func updateFill() {
      refreshState(pressed: isHighlighted)
      if feedback == nil, let hover { layer?.backgroundColor = inside && isEnabled ? hover : resting }
    }
    func configure(leading: Bool, trailing: Bool, hover: CGColor?) {
      self.leading = leading
      self.trailing = trailing
      let right = (userInterfaceLayoutDirection == .rightToLeft) != trailing
      alignment = leading || trailing ? (right ? .right : .left) : .center
      resting = layer?.backgroundColor
      self.hover = hover
      updateTracking()
    }
    private func updateTracking() {
      if (hover != nil || observe != nil || feedback != nil) && area == nil {
        var options: NSTrackingArea.Options = [.activeInKeyWindow, .inVisibleRect, .mouseEnteredAndExited]
        if feedback != nil { options.formUnion([.mouseMoved, .enabledDuringMouseDrag]) }
        let tracking = NSTrackingArea(rect: .zero, options: options, owner: self, userInfo: nil)
        area = tracking
        addTrackingArea(tracking)
      } else if hover == nil, observe == nil, feedback == nil, let area {
        removeTrackingArea(area)
        self.area = nil
        inside = false
      }
      updateFill()
    }
    func updatePointer(_ point: NSPoint?) {
      let next = point.map(containsFeedbackPoint) ?? false
      guard next != inside else { return }
      inside = next
      refreshState(pressed: isHighlighted, animate: true)
    }
    override func mouseMoved(with event: NSEvent) {
      guard feedback != nil else { super.mouseMoved(with: event); return }
      updatePointer(convert(event.locationInWindow, from: nil))
    }
    override func mouseEntered(with event: NSEvent) {
      guard area != nil && event.trackingArea === area else { super.mouseEntered(with: event); return }
      if feedback != nil { updatePointer(convert(event.locationInWindow, from: nil)); return }
      inside = true
      updateFill()
    }
    override func mouseExited(with event: NSEvent) {
      guard area != nil && event.trackingArea === area else { super.mouseExited(with: event); return }
      if feedback != nil { updatePointer(nil); return }
      inside = false
      updateFill()
    }
  }
  final class FlippedView: NSView {
    var gridColumns = 0
    var gridAdmission: ((NativeButton) -> Bool)?
    private var cells: [NativeButton] { subviews.compactMap { $0.isHidden ? nil : $0 as? NativeButton } }
    private func available(_ button: NativeButton) -> Bool {
      button.window != nil && button.isEnabled && !button.isHiddenOrHasHiddenAncestor
        && gridAdmission?(button) == true
    }
    var tabStop: NativeButton? {
      let eligible = cells.filter(available)
      return eligible.first { $0 === window?.firstResponder }
        ?? eligible.first { $0.rowSelected == true } ?? eligible.first
    }
    func moveFocus(from button: NativeButton, event: NSEvent) -> Bool {
      guard let window, event.window === window, window.firstResponder === button,
        available(button), event.modifierFlags.intersection([.command, .control, .option, .shift]).isEmpty,
        [115, 119, 123, 124, 125, 126].contains(event.keyCode) else { return false }
      let buttons = cells
      guard let index = buttons.firstIndex(where: { $0 === button }) else { return false }
      if let next = GridKeyRoute.destination(event.keyCode, from: index, columns: gridColumns,
        count: buttons.count, enabled: { available(buttons[$0]) }) {
        let target = buttons[next]
        if window.makeFirstResponder(target), target.window === window {
          target.scrollToVisible(target.bounds)
        }
      }
      return true
    }
    weak var presence: NativePresence?
    override func viewDidHide() {
      super.viewDidHide()
      presence?.update(false)
    }
    override func viewWillMove(toWindow newWindow: NSWindow?) {
      if newWindow == nil { presence?.update(false) }
      super.viewWillMove(toWindow: newWindow)
    }
    override var isFlipped: Bool { true }
    var ignoresPointer = false
    override func hitTest(_ point: NSPoint) -> NSView? { ignoresPointer ? nil : super.hitTest(point) }
  }
  final class NativeInput: NSTextField {
    weak var projectedLayout: IsolatedInputLayout?
    override func viewDidMoveToWindow() {
      super.viewDidMoveToWindow()
      projectedLayout?.attachmentChanged()
    }
    var alignsToPhysicalFrame = false
    var useControlInk = false
    var selectOnFocus = false

    private func selectOnEntry() {
      guard selectOnFocus, let editor = currentEditor() as? NSTextView,
        window?.firstResponder === editor, !editor.hasMarkedText() else { return }
      editor.setSelectedRange(NSRange(location: 0, length: editor.string.utf16.count))
    }
    override func becomeFirstResponder() -> Bool {
      let accepted = super.becomeFirstResponder()
      if accepted { selectOnEntry() }
      return accepted
    }
    override func mouseDown(with event: NSEvent) {
      let entering = selectOnFocus && currentEditor() == nil
      super.mouseDown(with: event)
      if entering { selectOnEntry() }
    }

    func replaceCommittedValue(_ text: String) {
      guard let editor = currentEditor() as? NSTextView, window?.firstResponder === editor else {
        stringValue = text
        return
      }
      guard !editor.hasMarkedText() else { return }
      let range = editor.selectedRange()
      stringValue = text
      guard currentEditor() === editor, window?.firstResponder === editor,
        !editor.hasMarkedText() else { return }
      if !editor.string.utf16.elementsEqual(text.utf16) { editor.string = text }
      guard range.location != NSNotFound else { return }
      // A shorter replacement can also put a UTF-16 offset inside a surrogate pair.
      func boundary(_ offset: Int) -> Int {
        let value = text as NSString
        if offset >= value.length { return value.length }
        return value.rangeOfComposedCharacterSequence(at: offset).location
      }
      let start = boundary(range.location)
      editor.setSelectedRange(NSRange(location: start, length: boundary(NSMaxRange(range)) - start))
    }
    override var alignmentRectInsets: NSEdgeInsets {
      alignsToPhysicalFrame ? NSEdgeInsets() : super.alignmentRectInsets
    }
    override class var cellClass: AnyClass? {
      get { NativeInputCell.self }
      set {}
    }
    var plainInsets: CGSize? { (cell as? NativeInputCell)?.plainInsets }
    // AppKit leaves two points on each side of the field editor. Keep its
    // native padding and extend only the control, never the layout or hit area.
    var editorOutset: CGFloat = 0 {
      didSet {
        // Changing presentation need not produce a new Taffy frame.
        guard oldValue != editorOutset else { return }
        if frame.width > 0 { frame = frame.insetBy(dx: oldValue - editorOutset, dy: 0) }
        invalidateIntrinsicContentSize()
      }
    }

    override func hitTest(_ point: NSPoint) -> NSView? {
      if editorOutset > 0, !frame.insetBy(dx: editorOutset, dy: 0).contains(point) { return nil }
      return super.hitTest(point)
    }

    func makePlain(_ insets: CGSize) {
      (cell as? NativeInputCell)?.plainInsets = insets
      isBezeled = false
      isBordered = false
      drawsBackground = false
      focusRingType = .none
      invalidateIntrinsicContentSize()
      needsDisplay = true
    }
    override var intrinsicContentSize: NSSize {
      var fit = super.intrinsicContentSize
      if let inset = plainInsets {
        if fit.width >= 0 { fit.width = max(0, fit.width + 2 * (inset.width - editorOutset)) }
        if fit.height >= 0 { fit.height += 2 * inset.height }
      }
      return fit
    }

    override func setAccessibilityValue(_ value: Any?) {
      guard let text = value as? String else { return }
      stringValue = text
      if let action = action { sendAction(action, to: target) }
    }
  }
  typealias NativeControl = NSControl
  typealias SwitchControl = NSSwitch
  public typealias NativeView = NSView
#else
  import UIKit
  import CoreText
  final class NativeButton: UIButton {
    weak var backControl: UIButton?
    override func point(inside point: CGPoint, with event: UIEvent?) -> Bool {
      guard let backControl else { return super.point(inside: point, with: event) }
      let rect = backControl.convert(backControl.bounds, to: self)
      return bounds.contains(point) && rect.insetBy(dx: min(0, (rect.width - 44) / 2),
        dy: min(0, (rect.height - 44) / 2)).contains(point)
    }
    var menuEnded: ((UIContextMenuInteractionAnimating?) -> Void)?
    override func contextMenuInteraction(_ interaction: UIContextMenuInteraction,
      willEndFor configuration: UIContextMenuConfiguration, animator: UIContextMenuInteractionAnimating?) {
      super.contextMenuInteraction(interaction, willEndFor: configuration, animator: animator)
      menuEnded?(animator)
    }
    var arrows: NativeArrows?
    override var keyCommands: [UIKeyCommand]? {
      (arrows?.commands() ?? []) + (super.keyCommands ?? [])
    }
    @objc func navigateResult(_ command: UIKeyCommand) { arrows?.perform(command) }
    var actionRole: UInt32 = 0
    var actionChecked = false
    var rowSelected: Bool?
    var decoration: NativeView?
    var preserveDisabledContent = false
    var reported: UInt8?
    var observe: ((UInt8) -> Void)? { didSet { configure(leading: contentHorizontalAlignment == .leading, trailing: contentHorizontalAlignment == .trailing, hover: hover) } }
    override var isHighlighted: Bool { didSet { updateFill() } }
    private var pointer: UIHoverGestureRecognizer?
    private var resting: UIColor?
    private var hover: UIColor?
    override var isEnabled: Bool { didSet { backControl?.isEnabled = isEnabled; updateFill() } }
    @objc private func updateFill() {
      let inside = pointer?.state == .began || pointer?.state == .changed
      decoration?.alpha = isEnabled ? (isHighlighted ? 0.7 : 1) : (preserveDisabledContent ? 1 : 0.5)
      decoration?.tintAdjustmentMode = !isEnabled && preserveDisabledContent ? .normal : .automatic
      observedState(inside: inside, pressed: isHighlighted)
      guard let hover else { return }
      backgroundColor = inside && isEnabled ? hover : resting
    }
    override func layoutSubviews() {
      super.layoutSubviews()
      if let decoration, subviews.last !== decoration { bringSubviewToFront(decoration) }
      guard configuration?.image == nil, contentHorizontalAlignment == .leading || contentHorizontalAlignment == .trailing, let titleLabel else { return }
      let inset = min(12, bounds.width / 2)
      var rect = titleLabel.frame
      rect.size.width = min(rect.width, bounds.width - 2 * inset)
      rect.origin.x = (effectiveUserInterfaceLayoutDirection == .rightToLeft) != (contentHorizontalAlignment == .trailing)
        ? bounds.maxX - inset - rect.width : bounds.minX + inset
      titleLabel.frame = rect
    }
    func configure(leading: Bool, trailing: Bool, hover: UIColor?) {
      contentHorizontalAlignment = trailing ? .trailing : leading ? .leading : .center
      resting = backgroundColor
      self.hover = hover
      if (hover != nil || observe != nil) && pointer == nil {
        let gesture = UIHoverGestureRecognizer(target: self, action: #selector(updateFill))
        pointer = gesture
        addGestureRecognizer(gesture)
      } else if hover == nil, observe == nil, let pointer {
        removeGestureRecognizer(pointer)
        self.pointer = nil
      }
      updateFill()
    }
  }
  final class NativeToggle: UIView {
    let control = BoundSwitch(frame: .zero)
    let label = UILabel()
    override init(frame: CGRect) {
      super.init(frame: frame)
      label.font = .preferredFont(forTextStyle: .body)
      label.adjustsFontForContentSizeCategory = true
      label.numberOfLines = 0
      label.isAccessibilityElement = false
      addSubview(label)
      addSubview(control)
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) unsupported") }
    override func sizeThatFits(_ size: CGSize) -> CGSize {
      let toggle = control.sizeThatFits(size)
      let text = label.sizeThatFits(
        CGSize(width: max(0, size.width - toggle.width - 8), height: size.height))
      return CGSize(width: text.width + 8 + toggle.width, height: max(text.height, toggle.height))
    }
    override func layoutSubviews() {
      super.layoutSubviews()
      let size = control.sizeThatFits(bounds.size)
      control.frame = CGRect(
        x: max(0, bounds.width - size.width), y: max(0, (bounds.height - size.height) / 2),
        width: size.width, height: size.height)
      label.frame = CGRect(
        x: 0, y: 0, width: max(0, bounds.width - size.width - 8), height: bounds.height)
    }
  }
  typealias NativeControl = UIControl
  typealias SwitchControl = UISwitch
  public typealias NativeView = UIView
#endif

// Native switches move before sending their action. Keep the accepted value
// on the control so a rejected action can restore it without emitting an edit.
final class BoundSwitch: SwitchControl {
  var accepted = false
  func display(_ value: Bool) {
    accepted = value
    #if os(macOS)
      state = value ? .on : .off
    #else
      isOn = value
    #endif
  }
}

func string(_ bytes: EidosBytes) -> String {
  guard let data = bytes.data, bytes.len > 0 else { return "" }
  return String(decoding: UnsafeBufferPointer(start: data, count: bytes.len), as: UTF8.self)
}
public final class EidosHost: NSObject {
  let app: OpaquePointer
  #if os(macOS)
    weak var templateLayers: EidosTemplateLayers?
    var projectedInput: IsolatedInputLayout? {
      didSet { (root as? HostRootView)?.projectedField = projectedInput?.field }
    }
    private func ownsInput(_ field: NativeInput, in window: NSWindow) -> Bool {
      field.window === window && (field.isDescendant(of: root) ||
        (projectedInput?.field === field && root.window === window))
    }
    var pendingFocusTarget: UInt32? { focusCoordinator?.pendingTarget }
    func refreshProjectedFocus() { focusCoordinator?.attach() }
  #endif
  #if os(macOS)
    public let root: NativeView = HostRootView()
  #else
    public let root: NativeView = HostRootView()
  #endif
  let navigation = NativeNavigation()
  let overlays = NativeOverlays()
  var views: [UInt32: NativeView] = [:]
  var kinds: [UInt32: UInt32] = [:]
  var decorationOwners: [UInt32: UInt32] = [:]
  var buttonLabels: [UInt32: Set<UInt32>] = [:]
  private var presence = [UInt32: NativePresence]()
  private var help = [UInt32: NativeHelp]()
  private var submitInputs = Set<UInt32>()
  private var modifiedSubmitInputs = Set<UInt32>()
  private var markedInputs = Set<UInt32>()
  private var observedInputs = Set<UInt32>()
  private var markObservers: [UInt32: CFRunLoopObserver] = [:]
  #if os(macOS)
    private var plainTabInputs = Set<UInt32>()
    private var nonrepeatingInputs = Set<UInt32>()
    private var confirmationKeys: [UInt32: (TimeInterval, UInt16)] = [:]
    private var selectionObservers: [UInt32: NSObjectProtocol] = [:]
    private var spokenTextLabels: [UInt32: String] = [:]
  #endif
  var parents: [UInt32: Int32] = [:]
  var frames: [UInt32: EidosFrame] = [:]
  private var fontFamilies: [UInt32: String] = [:]
  var appearances: [UInt32: EidosAppearance] = [:]
  private var focusBorders = Set<UInt32>()
  private var placeholderColors: [UInt32: UInt32] = [:]
  #if os(macOS)
    var defaultFonts: [UInt32: NSFont] = [:]
    var defaultBorders: [UInt32: Bool] = [:]
    var defaultBezels: [UInt32: NSButton.BezelStyle] = [:]
  #else
    var defaultFonts: [UInt32: UIFont] = [:]
    var defaultClipping: [UInt32: Bool] = [:]
  #endif
  var enabledDirty = false
  private var environment: NativeEnvironment?
  private var focusCoordinator: NativeFocus?
  var managesWindows = false

  private func updateWindowAppearance() {
    #if os(macOS)
      templateLayers?.schedule()
      projectedInput?.attachmentChanged()
      projectedInput?.schedule()
    #endif
    guard managesWindows, let window = root.window else { return }
    #if os(macOS)
      window.appearance = root.appearance
    #else
      window.overrideUserInterfaceStyle = root.overrideUserInterfaceStyle
    #endif
  }

  private func setColorScheme(_ kind: UInt32) {
    #if os(macOS)
      root.appearance = kind == 0 ? nil : NSAppearance(named: kind == 2 ? .darkAqua : .aqua)
      overlays.updateAppearance(root.appearance)
    #else
      root.overrideUserInterfaceStyle = kind == 2 ? .dark : kind == 1 ? .light : .unspecified
    #endif
    updateWindowAppearance()
    systemServices?.updateAppearance()
  }
  var ownsMenuBar = false
  private var menuCoordinator: NativeMenus?
  var menus: NativeMenus { if menuCoordinator == nil { menuCoordinator = NativeMenus(host:self) }; return menuCoordinator! }
  #if !os(macOS)
  public func buildMenu(_ builder: UIMenuBuilder) { menuCoordinator?.buildMenu(builder) }
  #endif
  private var shortcutCoordinator: NativeShortcuts?
  private var shortcuts: NativeShortcuts {
    if shortcutCoordinator == nil { shortcutCoordinator = NativeShortcuts(host: self) }
    return shortcutCoordinator!
  }
  func shortcutOrigin() -> (view: NativeView, owner: UInt32)? { focus.keyboardOrigin() }
  #if os(macOS)
  private var searchPopups: [UInt32: NativeSuggestions] = [:]
  func isComposingSearch(_ id: UInt32) -> Bool { markedInputs.contains(id) }

  private var dialogKeys: [UInt32: (primary: UInt32, cancel: UInt32)] = [:]

  private func routeDialogKey(_ event: NSEvent) -> Bool {
    guard !dialogKeys.isEmpty, !closed, !applying, !pumping, event.type == .keyDown,
      [36, 76, 53].contains(event.keyCode),
      event.modifierFlags.intersection([.command, .option, .control, .shift]).isEmpty,
      let window = root.window, event.window === window, window.isKeyWindow,
      let origin = shortcutOrigin(), let view = views[origin.owner],
      acceptsAction(origin.owner, from: view) else { return false }
    // Leave multiline editing, suggestion popups, and custom controls to their
    // native handlers. A field's own submit callback wins over the default.
    if let field = view as? NSTextField {
      guard let editor = origin.view as? NSTextView, editor.isFieldEditor,
        field.currentEditor() === editor, !editor.hasMarkedText(), !markedInputs.contains(origin.owner),
        !(field is NSSearchField), event.keyCode == 53 || !submitInputs.contains(origin.owner)
      else { return false }
      if let key = confirmationKeys[origin.owner], key == (event.timestamp, event.keyCode) { return false }
    } else if !(view is NSButton || view is NSSwitch) { return false }
    var node = origin.owner
    while let parent = parents[node], parent >= 0 {
      node = UInt32(parent)
      guard let keys = dialogKeys[node] else { continue }
      let id = event.keyCode == 53 ? keys.cancel : keys.primary
      guard let scope = views[node], let button = views[id] as? NativeButton,
        button.window === window, button.isDescendant(of: scope),
        admittedControl(button) == id else { return false }
      if !event.isARepeat { button.performClick(nil) }
      return true
    }
    return false
  }

  func handleWindowKey(_ event: NSEvent) -> Bool {
    guard event.type == .keyDown, event.keyCode == 53 ||
      (!dialogKeys.isEmpty && [36, 76].contains(event.keyCode) &&
        event.modifierFlags.intersection([.command, .option, .control, .shift]).isEmpty)
      else { return false }
    return handleKeyEvent(event)
  }

  public func handleKeyEvent(_ event: NSEvent) -> Bool {
    if !dialogKeys.isEmpty, event.type == .keyDown, [36, 76, 53].contains(event.keyCode),
       let editor = root.window?.firstResponder as? NSTextView, editor.hasMarkedText() {
      return false
    }
    if event.type == .keyDown, event.keyCode == 53, !searchPopups.isEmpty,
       let window = root.window, event.window === window,
       let editor = window.firstResponder as? NSTextView,
       let popup = searchPopups.values.first(where: { $0.owns(editor) }) {
      // Give the input method first refusal, including Escape during composition.
      return popup.escape()
    }
    if event.keyCode == 53, overlays.escape() { return true }
    if !closed, !applying, !pumping, event.type == .keyDown,
       event.modifierFlags.intersection(.deviceIndependentFlagsMask).subtracting(.capsLock) == .command,
       let window = root.window, event.window === window,
       let editor = window.firstResponder as? NSTextView, editor.isFieldEditor, !editor.isEditable,
       let origin = shortcutOrigin(), let label = views[origin.owner] as? NativeTextLabel,
       label.currentEditor() === editor,
       label.isSelectable, !label.isEditable, label.isDescendant(of: root),
       label.isEnabled, !label.isHiddenOrHasHiddenAncestor {
      switch event.charactersIgnoringModifiers?.lowercased() {
      case "a": editor.selectAll(nil); return true
      case "c": editor.copy(nil); return true
      case "x", "v": return true
      default: break
      }
    }
    if shortcutCoordinator?.handle(event) == true { return true }
    return navigation.handle(event) || routeDialogKey(event)
  }
  #else
  public var shortcutKeyCommands: [UIKeyCommand] { shortcutCoordinator?.keyCommands() ?? [] }
  @objc public func performShortcut(_ command: UIKeyCommand) { _ = shortcutCoordinator?.perform(command) }
  public func canPerformShortcut(_ command: UIKeyCommand) -> Bool { shortcutCoordinator?.canPerform(command) ?? false }
  #endif
  private var focus: NativeFocus {
    if focusCoordinator == nil { focusCoordinator = NativeFocus(host: self) }
    return focusCoordinator!
  }
  private var transferCoordinator:NativeTransfers?
  var transfers:NativeTransfers {if transferCoordinator == nil{transferCoordinator=NativeTransfers(self)};return transferCoordinator!}
  func transferEvent(_ id:UInt32,_ bytes:Data,retired:(()->Void)?=nil){interactions.send(2,id,bytes,retired:retired)}
  private var interactionEvents:NativeInteractionEvents?
  var interactions:NativeInteractionEvents{if interactionEvents == nil{interactionEvents=NativeInteractionEvents(self)};return interactionEvents!}
  var applying = false
  var pumping = false
  private var imagePool: NativeImages?
  var images: NativeImages { if imagePool == nil { imagePool = NativeImages(host: self) }; return imagePool! }
  #if os(macOS)
    var dirtyViewports = Set<UInt32>()
    var viewportUpdateScheduled = false
    private var labelMeasurements: [UInt32: (width: Float, size: NSSize)] = [:]
  #else
    let measurements = LabelMeasurements()
    var fontObserver: NSObjectProtocol?
  #endif
  var pendingScroll: [UInt32: (Double, CGFloat, CGFloat)] = [:]
  var scrollScheduled = false
  var pendingReveals: [UInt32: (target: UInt32, centered: Bool)] = [:]
  var reportedViewports: [UInt32: CGSize] = [:]
  let registry: EidosNativeRegistry
  var components: [UInt32: EidosNativeComponent] = [:]
  var closed = false
  private var intrinsicWidth: CGFloat?
  private var preferredSize = CGSize.zero
  private var notifiedSize: CGSize?
  private var sizePending = false
  public var onPreferredSizeChanged: ((CGSize) -> Void)?
  public var onIntent: ((Data) -> Void)?
  var controlsSuspended = false
  private var systemServices: SystemServices?
  var services: SystemServices {
    if let systemServices { return systemServices }
    let services = SystemServices(host: self)
    systemServices = services
    return services
  }
  let ownsApplication: Bool
  private var wake: EidosWakeToken!
  public override convenience init() {
    let registry = EidosNativeRegistry()
    registerApplicationExtensions(registry)
    guard let app = eidos_app_create() else { fatalError("Could not create Eidos application") }
    self.init(application: app, registry: registry)
  }
  public init(
    application: OpaquePointer, registry: EidosNativeRegistry, ownsApplication: Bool = true
  ) {
    precondition(Thread.isMainThread)
    self.app = application
    self.registry = registry
    self.ownsApplication = ownsApplication
    super.init()
    wake = EidosWakeToken(host: self)
    check(
      eidos_ui_set_waker(
        app,
        { context in
          Unmanaged<EidosWakeToken>.fromOpaque(context!).takeUnretainedValue().schedule()
        }, Unmanaged.passUnretained(wake).toOpaque()))
    #if !os(macOS)
      fontObserver = NotificationCenter.default.addObserver(
        forName: Notification.Name(kCTFontManagerRegisteredFontsChangedNotification as String),
        object: nil, queue: .main
      ) { [weak self] _ in
        DispatchQueue.main.async { [weak self] in self?.invalidate() }
      }
    #endif
    environment = NativeEnvironment(host: self)
    (root as? HostRootView)?.metricsChanged = { [weak self] in
      DispatchQueue.main.async { [weak self] in
        #if os(macOS)
          self?.invalidate()
        #else
          self?.refreshFonts()
        #endif
      }
    }
    (root as? HostRootView)?.environmentChanged = { [weak self] in
      self?.environment?.refresh()
      #if os(macOS)
        self?.templateLayers?.schedule()
      #endif
    }
    (root as? HostRootView)?.focusWindowChanged = { [weak self] in self?.updateWindowAppearance(); self?.focusCoordinator?.attach(); if let self { DispatchQueue.main.async { [weak self] in if let self, !self.closed { NativeWindows.report(self) } } } }
    environment?.initial()
    flush()
  }
  deinit {
    #if !os(macOS)
      if let fontObserver { NotificationCenter.default.removeObserver(fontObserver) }
    #endif
    close()
  }
  func detachPresentationOwner() {
    guard !closed else { return }
    transferCoordinator?.detach()
    menuCoordinator?.detachOwner()
    let cancelled = systemServices?.detachOwner() ?? []
    systemServices = nil
    if !cancelled.isEmpty { services.cancelledOwnerRequests(cancelled) }
  }
  @discardableResult public func close() -> String? {
    precondition(Thread.isMainThread)
    guard !closed else { return nil }
    let closing = eidos_ui_lifecycle(app, UInt32(EIDOS_CLOSING))
    var error = closing == 1 ? nil : string(eidos_ui_last_error(app))
    if eidos_ui_clear_waker(app) != 1, error == nil { error = string(eidos_ui_last_error(app)) }
    closed = true
    pendingReveals.removeAll()
    #if os(macOS)
      templateLayers?.close()
      projectedInput?.retire()
      projectedInput = nil
      for popup in searchPopups.values { popup.close() }
      searchPopups.removeAll()
    #endif
    for id in markedInputs.union(markObservers.keys) { clearMarked(id) }
    onIntent = nil
    onPreferredSizeChanged = nil
    overlays.close()
    menuCoordinator?.close()
    shortcutCoordinator?.close()
    focusCoordinator?.close()
    (root as? HostRootView)?.focusWindowChanged = nil
    environment?.close()
    (root as? HostRootView)?.environmentChanged = nil
    (root as? HostRootView)?.metricsChanged = nil
    imagePool?.close()
    systemServices?.close()
    #if !os(macOS)
      if let fontObserver { NotificationCenter.default.removeObserver(fontObserver) }
      fontObserver = nil
    #endif
    wake.cancel()
    transferCoordinator?.close()
    interactionEvents?.close()
    for id in Array(views.keys) { remove(id) }
    root.removeFromSuperview()
    if ownsApplication { eidos_ui_destroy(app) }
    return error
  }
  public func drain() {
    precondition(Thread.isMainThread)
    guard !closed else { return }
    check(eidos_ui_dispatch(app))
    flush()
  }
  public func lifecycle(_ event: UInt32) {
    precondition(Thread.isMainThread)
    guard !closed else { return }
    if event == UInt32(EIDOS_BACKGROUND){transferCoordinator?.detach();for view in views.values{(view as? NativeCanvas)?.input.cancel()}}
    check(eidos_ui_lifecycle(app, event))
    focusCoordinator?.refresh()
    environment?.refresh()
    if event == UInt32(EIDOS_BACKGROUND) || event == UInt32(EIDOS_FOREGROUND) {
      controlsSuspended = event == UInt32(EIDOS_BACKGROUND)
      for component in components.values {
        if let progress = component.view as? NativeProgressLifecycle {
          progress.suspended = controlsSuspended; progress.refresh()
        }
      }
    }
    flush()
  }
  public func resize(_ size: CGSize) {
    precondition(Thread.isMainThread)
    guard !closed else { return }
    if intrinsicWidth != nil {
      intrinsicWidth = nil
      notifiedSize = nil
      (root as? HostRootView)?.preferredHeight = nil
      root.invalidateIntrinsicContentSize()
    }
    root.frame.size = size
    layout()
  }
  /// Horizontal overflow in points, including padding, from the last completed layout.
  /// Reading it on the main thread leaves pending updates and native frames untouched.
  public var horizontalOverflow: (left: CGFloat, right: CGFloat) {
    precondition(Thread.isMainThread)
    guard !closed else { return (0, 0) }
    var overflow = EidosHorizontalOverflow()
    guard eidos_ui_horizontal_overflow(app, &overflow) == 1 else { return (0, 0) }
    return (CGFloat(overflow.left), CGFloat(overflow.right))
  }
  /// Lay out at this width until the next explicit resize. The parent owns the root frame.
  public func sizeThatFits(width: CGFloat) -> CGSize {
    precondition(Thread.isMainThread)
    guard !closed, width.isFinite, width > 0, Float(width).isFinite else { return .zero }
    intrinsicWidth = width
    layout()
    return preferredSize
  }
  private func preferredSizeDidChange(_ size: CGSize) {
    preferredSize = size
    (root as? HostRootView)?.preferredHeight = size.height
    guard !sizePending, size != notifiedSize else { return }
    sizePending = true
    DispatchQueue.main.async { [weak self] in
      guard let self else { return }
      self.sizePending = false
      guard !self.closed, self.intrinsicWidth != nil, self.preferredSize != self.notifiedSize else { return }
      self.notifiedSize = self.preferredSize
      self.root.invalidateIntrinsicContentSize()
      self.onPreferredSizeChanged?(self.preferredSize)
    }
  }
  @discardableResult public func updateSnapshot(_ data: Data) -> Bool {
    precondition(Thread.isMainThread)
    guard !closed, !applying, !pumping else { return false }
    let accepted = data.withUnsafeBytes { bytes in
      eidos_ui_snapshot(app, EidosBytes(data: bytes.bindMemory(to: UInt8.self).baseAddress, len: bytes.count))
    }
    guard accepted == 1 else { return false }
    flush()
    return true
  }
  func check(_ status: Int32) { precondition(status == 1, string(eidos_ui_last_error(app))) }
  func create(_ command: EidosCommand) {
    let text = string(command.text)
    let label = string(command.label)
    let view: NativeView
    #if os(macOS)
      switch command.kind {
      case 22: view = NativeScrim(frame: .zero)
      case 19: view = NativeBadge(text, label: label)
      case 16:
        let parent = UInt32(exactly: command.parent)
        let decoration = parent.map { kinds[$0] == 15 || decorationOwners[$0] != nil } ?? false
        view = makeSymbol(text, label: decoration ? "" : label, registry: registry)
      case 9: view = makeExtension(command)
      case 2:
        let field = NativeTextLabel(labelWithString: text)
        if command.checked != 0 { field.isSelectable = true }
        field.lineBreakMode = .byWordWrapping
        field.maximumNumberOfLines = 0
        view = field
      case 3, 5, 15, 20, 21:
        let button = command.kind == 5 || command.kind == 20 || command.kind == 21
          ? NSButton(title: text, target: self, action: #selector(changed(_:)))
          : NativeButton(title: text, target: self, action: #selector(changed(_:)))
        if command.kind == 5 || command.kind == 20 || command.kind == 21 {
          button.setButtonType(command.kind == 20 ? .radio : .switch)
          if command.kind == 21 && text.isEmpty && !label.isEmpty {
            button.imagePosition = .imageOnly
            button.setAccessibilityLabel(label)
            button.cell?.setAccessibilityLabel(label)
          }
          button.state = command.checked != 0 ? .on : .off
        }
        button.tag = Int(command.id)
        view = button
      case 11:
        let control = BoundSwitch(frame: .zero)
        control.setAccessibilityLabel(label)
        control.tag = Int(command.id)
        control.display(command.checked != 0)
        control.target = self
        control.action = #selector(changed(_:))
        view = control
      case 14: view = NativeOTPDisplay(command)
      case 13:
        let otp = NativeOTP(command)
        otp.field.delegate = self
        otp.field.target = self
        otp.field.action = #selector(changed(_:))
        view = otp
      case 4, 12, 17, 18:
        let field: NSTextField = command.kind == 12 && command.checked == 0
          ? NSSecureTextField(string: text) : command.kind == 17
          ? NativeSearch(string: text) : NativeInput(string: text)
        if command.kind == 4 || command.kind == 17 { field.placeholderString = label }
        field.target = self
        field.action = #selector(changed(_:))
        field.setAccessibilityLabel(label)
        field.tag = Int(command.id)
        field.delegate = self
        view = field
      case 7: view = NativeVirtualList(frame: .zero)
      case 8: view = NativeCanvas(frame: .zero)
      case 6:
        let scroll = NativeScrollViewport(frame: .zero)
        scroll.hasVerticalScroller = true
        scroll.drawsBackground = false
        trackViewport(scroll, id: command.id)
        view = scroll
      case 0, 1, 10: view = FlippedView()
      default: preconditionFailure("Unsupported native node kind")
      }
      if !(view is NativeOTP) { view.setAccessibilityIdentifier("eidos-\(command.id)") }
    #else
      switch command.kind {
      case 22: view = NativeScrim(frame: .zero)
      case 19: view = NativeBadge(text, label: label)
      case 16: view = makeSymbol(text, label: label, registry: registry)
      case 9: view = makeExtension(command)
      case 2 where command.checked != 0:
        let field = NativeSelectableText(text)
        // Selection in a read-only view need not emit begin/end editing notifications.
        field.focusChanged = { [weak self] in self?.focusCoordinator?.attach() }
        view = field
      case 2:
        let field = UILabel()
        field.numberOfLines = 0
        field.font = .preferredFont(forTextStyle: .body)
        field.adjustsFontForContentSizeCategory = true
        field.text = text
        view = field
      case 20, 21:
        let button = UIButton(type: .system)
        var config = UIButton.Configuration.plain()
        let standalone = command.kind == 21 && text.isEmpty && !label.isEmpty
        config.title = standalone ? nil : text
        config.imagePadding = standalone ? 0 : 8
        config.contentInsets = .zero
        button.configuration = config
        button.contentHorizontalAlignment = standalone ? .center : .leading
        button.accessibilityLabel = standalone ? label : text
        button.addTarget(self, action: #selector(changed(_:)), for: .touchUpInside)
        view = button
      case 3, 15:
        let button = NativeButton(type: .system)
        button.setTitle(text, for: .normal)
        button.titleLabel?.adjustsFontForContentSizeCategory = true
        button.addTarget(self, action: #selector(changed(_:)), for: .touchUpInside)
        view = button
      case 14: view = NativeOTPDisplay(command)
      case 13:
        let otp = NativeOTP(command)
        otp.field.delegate = self
        otp.field.addTarget(self, action: #selector(changed(_:)), for: .editingChanged)
        view = otp
      case 4, 12, 17, 18:
        let field: UITextField = command.kind == 17 ? NativeSearch(frame: .zero)
          : command.kind == 4 ? NativeInput(frame: .zero) : UITextField()
        (field as? NativeInput)?.placeholderLabel = label
        if command.kind == 17 {
          field.placeholder = label
          field.returnKeyType = .search
          field.clearButtonMode = .whileEditing
        } else if command.kind == 18 {
          field.keyboardType = command.index & 2 != 0 ? .numbersAndPunctuation :
            command.index & 1 != 0 ? .decimalPad : .numberPad
        }
        field.isSecureTextEntry = command.kind == 12 && command.checked == 0
        if command.kind == 12 {
          field.autocorrectionType = .no
          field.autocapitalizationType = .none
          field.spellCheckingType = .no
          field.textContentType = .password
        }
        if command.kind != 17 { field.borderStyle = .roundedRect }
        field.font = .preferredFont(forTextStyle: .body)
        field.adjustsFontForContentSizeCategory = true
        field.text = text
        field.accessibilityLabel = label
        field.addTarget(self, action: #selector(changed(_:)), for: .editingChanged)
        view = field
      case 5, 11:
        let control: BoundSwitch
        if command.kind == 5 {
          let toggle = NativeToggle(frame: .zero)
          toggle.label.text = text
          control = toggle.control
          view = toggle
        } else {
          control = BoundSwitch(frame: .zero)
          view = control
        }
        control.accessibilityLabel = label.isEmpty ? text : label
        control.accessibilityIdentifier = "eidos-\(command.id)"
        control.tag = Int(command.id)
        control.display(command.checked != 0)
        control.addTarget(self, action: #selector(changed(_:)), for: .valueChanged)
      case 7: view = NativeVirtualList(frame: .zero)
      case 8: view = NativeCanvas(frame: .zero)
      case 6: view = UIScrollView()
      case 0, 1, 10: view = UIView()
      default: preconditionFailure("Unsupported native node kind")
      }
      view.tag = Int(command.id)
      view.accessibilityIdentifier = view is NativeToggle || view is NativeOTP ? nil : "eidos-\(command.id)"
    #endif
    if let scrim = view as? NativeScrim {
      let id = command.id
      scrim.dismiss = { [weak self, weak scrim] in
        guard let self, let scrim, !self.closed, !self.applying, !self.pumping,
          scrim.window != nil, self.views[id] === scrim, self.acceptsAction(id, from: scrim)
        else { return }
        self.check(eidos_ui_event(self.app, id, 0, EidosBytes(data: nil, len: 0), 0))
        self.flush()
      }
    }
    if let list = view as? NativeVirtualList {
      #if os(macOS)
        list.setAccessibilityLabel(label)
      #else
        list.accessibilityLabel = label
      #endif
    }
    if command.kind == 3, let button = view as? NativeButton {
      button.actionRole = command.index
      #if !os(macOS)
        if command.index == 3 || command.index == 4 { menus.bindPrimary(button, command.id) }
      #endif
      #if !os(macOS)
        if button.actionRole == 4 {
          button.accessibilityLabel = text
          button.setTitle(nil, for: .normal)
        }
      #endif
      button.applyActionRole(0)
    }
    if command.kind == 15, let button = view as? NativeButton {
      button.installContent(label)
      #if os(macOS)
        button.iconTile = command.index == 9
      #endif
    }
    if let canvas = view as? NativeCanvas {
      canvas.input.node=command.id
      canvas.input.pointer={ [weak self] sample in self?.interactions.send(0,command.id,sample.bytes(command.id)) }
      canvas.input.gesture={ [weak self] bytes in self?.interactions.send(1,command.id,bytes) }
      #if os(macOS)
        canvas.setAccessibilityElement(true)
        canvas.setAccessibilityLabel(label.isEmpty ? text : label)
      #else
        canvas.isAccessibilityElement = true
        canvas.accessibilityLabel = label.isEmpty ? text : label
      #endif
      canvas.pointer = { [weak self] phase, pointer, point, buttons, modifiers in
        guard let self, !self.applying, self.views[command.id] != nil else { return }
        self.check(
          eidos_ui_pointer(
            self.app, command.id, phase, pointer, Float(point.x), Float(point.y), buttons, modifiers
          ))
        self.flush()
      }
    }
    if let virtual = view as? NativeVirtualList {
      virtual.changed = { [weak self] offset, width, height in
        self?.queueScroll(command.id, offset, width, height)
      }
    }
    precondition(views[command.id] == nil, "Duplicate native node")
    views[command.id] = view
    kinds[command.id] = command.kind
    components[command.id]?.focusChanged = { [weak self] focused in self?.focusCoordinator?.customChanged(command.id, focused) }
    focusCoordinator?.added(command.id, view)
    if components[command.id]?.iosInputFocused == true { focusCoordinator?.customChanged(command.id, true) }
    #if os(macOS)
      if let control = view as? NSControl {
        defaultFonts[command.id] = control.font ?? .systemFont(ofSize: NSFont.systemFontSize)
      }
      if let field = view as? NSTextField { defaultBorders[command.id] = field.isBezeled }
      if let button = view as? NSButton {
        defaultBorders[command.id] = button.isBordered
        defaultBezels[command.id] = button.bezelStyle
      }
    #else
      defaultClipping[command.id] = view.clipsToBounds
      if let label = view as? UILabel { defaultFonts[command.id] = label.font }
      if let label = view as? NativeSelectableText { defaultFonts[command.id] = label.font }
      if let field = view as? UITextField { defaultFonts[command.id] = field.font }
      if let button = view as? UIButton { defaultFonts[command.id] = button.titleLabel?.font }
      if let toggle = view as? NativeToggle { defaultFonts[command.id] = toggle.label.font }
    #endif
    enabledDirty = true
    parents[command.id] = command.parent
    if command.parent >= 0 { attachDecoration(command.id, parent: UInt32(command.parent)) }
    let owner = command.parent < 0 ? root : views[UInt32(command.parent)]!
    let parent = (owner as? NativeButton)?.decoration ?? owner
    #if os(macOS)
      if let virtual = parent as? NativeVirtualList {
        virtual.rows.addSubview(view)
      } else if let scroll = parent as? NSScrollView {
        scroll.documentView = view
      } else {
        parent.addSubview(view)
      }
    #else
      parent.addSubview(view)
    #endif
  }
  func remove(_ id: UInt32) {
    cancelReveals(in: id)
    #if os(macOS)
      dialogKeys.removeValue(forKey: id)
      (views[id] as? FlippedView)?.gridColumns = 0
      (views[id] as? FlippedView)?.gridAdmission = nil
      if let input = projectedInput, input.field === views[id] {
        input.retire()
        projectedInput = nil
      }
      if let scroll = views[id] as? NativeScrollViewport {
        scroll.viewportChanged = nil
        dirtyViewports.remove(id)
      }
      searchPopups.removeValue(forKey: id)?.close()
    #endif
    overlays.remove(id)
    navigation.remove(id)
    transferCoordinator?.removed(id)
    (views[id] as? NativeCanvas)?.input.remove();interactionEvents?.removed(id)
    guard let view = views.removeValue(forKey: id) else {
      preconditionFailure("Unknown native node")
    }
    menuCoordinator?.removed(id)
    presence.removeValue(forKey: id)?.detach()
    help.removeValue(forKey: id)
    submitInputs.remove(id)
    modifiedSubmitInputs.remove(id)
    #if os(macOS)
      plainTabInputs.remove(id)
      nonrepeatingInputs.remove(id)
      confirmationKeys.removeValue(forKey: id)
    #endif
    observedInputs.remove(id)
    clearMarked(id)
    shortcutCoordinator?.removedNode(id)
    focusCoordinator?.removed(id, view)
    components[id]?.focusChanged = nil
    components.removeValue(forKey: id)?.dispose()
    if let otp = view as? NativeOTP {
      otp.field.delegate = nil
      #if os(macOS)
        otp.field.target = nil
        otp.field.action = nil
      #else
        otp.field.removeTarget(self, action: nil, for: .allEvents)
      #endif
    }
    #if os(macOS)
      if let field = view as? NativeInput {
        (field.cell as? NativeInputCell)?.setInheritedSelection(false, for: field)
      }
      if let label = view as? NativeTextLabel, label.isSelectable { label.abortEditing() }
      if let field = view as? NSTextField { field.delegate = nil }
      if let control = view as? NSControl {
        control.target = nil
        control.action = nil
      }
    #else
      if let label = view as? NativeSelectableText {
        label.focusChanged = nil
        if label.isFirstResponder { _ = label.resignFirstResponder() }
      }
      (view as? UITextField)?.delegate = nil
      if let toggle = view as? NativeToggle {
        toggle.control.removeTarget(self, action: nil, for: .allEvents)
      }
      if let control = view as? UIControl {
        control.removeTarget(self, action: nil, for: .allEvents)
      }
    #endif
    (view as? NativeVirtualList)?.changed = nil
    (view as? NativeCanvas)?.pointer = nil
    reportedViewports.removeValue(forKey: id)
    pendingScroll.removeValue(forKey: id)
    view.removeFromSuperview()
    if let owner = decorationOwners.removeValue(forKey: id) { buttonLabels[owner]?.remove(id) }
    if kinds[id] == 15 { buttonLabels.removeValue(forKey: id) }
    kinds.removeValue(forKey: id)
    parents.removeValue(forKey: id)
    frames.removeValue(forKey: id)
    appearances.removeValue(forKey: id)
    if !focusBorders.isEmpty { focusBorders.remove(id) }
    if !placeholderColors.isEmpty { placeholderColors.removeValue(forKey: id) }
    fontFamilies.removeValue(forKey: id)
    defaultFonts.removeValue(forKey: id)
    #if os(macOS)
      spokenTextLabels.removeValue(forKey: id)
      defaultBorders.removeValue(forKey: id)
      defaultBezels.removeValue(forKey: id)
    #else
      defaultClipping.removeValue(forKey: id)
    #endif
  }
  private func clearMarked(_ id: UInt32, keepWatching: Bool = false) {
    markedInputs.remove(id)
    if !keepWatching, let observer = markObservers.removeValue(forKey: id) {
      CFRunLoopObserverInvalidate(observer)
    }
    #if os(macOS)
      if let observer = selectionObservers.removeValue(forKey: id) {
        NotificationCenter.default.removeObserver(observer)
      }
    #endif
  }

  // Unmarking unchanged text need not change the selection either. Check
  // the opted-in editor before the main loop sleeps. No timer or wakeup
  // is needed. Stop on editing end, detach, or loss of the editor.
  private func watchMark(_ id: UInt32) {
    guard observedInputs.contains(id), markObservers[id] == nil, !closed else { return }
    let observer = CFRunLoopObserverCreateWithHandler(
      nil, CFRunLoopActivity.beforeWaiting.rawValue, true, 0
    ) { [weak self] observer, _ in
      guard let self, let observer, self.markObservers[id] === observer else { return }
      guard !self.applying, !self.pumping, !self.closed else { return }
      #if os(macOS)
        let field = self.views[id] as? NSTextField
        let editor = field?.currentEditor() as? NSTextView
        let editing = editor != nil
        let marked = editor?.hasMarkedText() == true
      #else
        let field = self.views[id] as? UITextField
        let editing = field?.isFirstResponder == true
        let marked = field?.markedTextRange != nil
      #endif
      if let field, editing && marked && !self.markedInputs.contains(id) {
        self.changed(field)
      } else if !marked {
        self.finishMarked(id)
      }
      if !editing && self.markObservers[id] === observer && !self.markedInputs.contains(id) {
        self.clearMarked(id)
      }
    }
    markObservers[id] = observer
    CFRunLoopAddObserver(CFRunLoopGetMain(), observer, .commonModes)
  }

  // Some IMEs remove the marked range without another text change.
  private func finishMarked(_ id: UInt32) {
    guard markedInputs.contains(id), !closed, !applying, !pumping else { return }
    #if os(macOS)
      guard let field = views[id] as? NSTextField,
        (field.currentEditor() as? NSTextView)?.hasMarkedText() != true else { return }
    #else
      guard let field = views[id] as? UITextField, field.markedTextRange == nil else { return }
    #endif
    sendChange(field, finishing: observedInputs.contains(id))
  }

  private func admittedControl(_ sender: NativeControl) -> UInt32? {
    guard !closed, !applying, let id = UInt32(exactly: sender.tag),
          let view = views[id], let kind = kinds[id] else { return nil }
    switch kind {
    case 13: guard (view as? NativeOTP)?.field === sender else { return nil }
    #if !os(macOS)
    case 5: guard (view as? NativeToggle)?.control === sender else { return nil }
    #else
    case 5: guard view === sender else { return nil }
    #endif
    case 3, 4, 11, 12, 15, 17, 18, 20, 21: guard view === sender else { return nil }
    default: return nil
    }

    guard acceptsAction(id, from: sender) else {
      if let toggle = sender as? BoundSwitch { toggle.display(toggle.accepted) }
      return nil
    }
    return id
  }

  private func acceptsAction(_ id: UInt32, from sender: NativeView) -> Bool {
    func interactive(_ item: NativeView) -> Bool {
      if item.isHidden || (item as? NativeControl)?.isEnabled == false { return false }
      #if !os(macOS)
        if !item.isUserInteractionEnabled { return false }
      #endif
      return true
    }
    var native: NativeView? = sender
    while let item = native {
      guard interactive(item) else { return false }
      native = item.superview
    }
    // Overlays can present a native control outside its logical parent.
    var current = id
    while true {
      guard let item = views[current], interactive(item), let parent = parents[current] else { return false }
      if let style = appearances[current], style.mask & 128 != 0, style.enabled == 0 { return false }
      if parent < 0 { break }
      current = UInt32(parent)
    }
    return !overlays.blocks(id)
  }

  @objc func changed(_ sender: AnyObject) { sendChange(sender, finishing: false) }

  private func sendChange(_ sender: AnyObject, finishing: Bool) {
    guard let control = sender as? NativeControl, let id = admittedControl(control),
          let kind = kinds[id] else { return }
    var text = ""
    var checked: UInt8 = 0
    if let otp = views[id] as? NativeOTP {
      guard otp.edited() else { return }
      text = otp.value
    } else {
      #if os(macOS)
        if let field = sender as? NSTextField {
          if (field.currentEditor() as? NSTextView)?.hasMarkedText() == true { checked = 1 }
          text = observedInputs.contains(id) ? (field.currentEditor()?.string ?? field.stringValue) : field.stringValue
          if text.utf8.contains(0) {
            text = text.replacingOccurrences(of: "\0", with: "")
            field.stringValue = text
            field.currentEditor()?.string = text
          }
        }
        if let toggle = sender as? NSButton { checked = toggle.state == .on ? 1 : 0 }
        if let toggle = sender as? NSSwitch { checked = toggle.state == .on ? 1 : 0 }
      #else
        if let field = sender as? UITextField {
          if field.markedTextRange != nil { checked = 1 }
          text = field.text ?? ""
          if text.utf8.contains(0) {
            text = text.replacingOccurrences(of: "\0", with: "")
            field.text = text
          }
        }
        if let toggle = sender as? UISwitch { checked = toggle.isOn ? 1 : 0 }
      #endif
    }
    #if os(macOS)
      (sender as? NativeSearch)?.suggestions?.edited(
        marked: checked != 0, finishing: checked == 0 && markedInputs.contains(id))
    #endif
    if kind == 4 || kind == 17 {
      if checked == 1 {
        if markedInputs.insert(id).inserted {
          if observedInputs.contains(id) {
            watchMark(id)
          }
          #if os(macOS)
            if !observedInputs.contains(id), let editor = (sender as? NSTextField)?.currentEditor() {
              selectionObservers[id] = NotificationCenter.default.addObserver(
                forName: NSTextView.didChangeSelectionNotification, object: editor, queue: .main
              ) { [weak self] _ in
                DispatchQueue.main.async { [weak self] in self?.finishMarked(id) }
              }
            }
          #endif
        }
      } else if markedInputs.contains(id) {
        #if os(macOS)
          // An IME may commit before dispatching a command for this same key.
          if plainTabInputs.contains(id) || nonrepeatingInputs.contains(id) || !dialogKeys.isEmpty,
            let event = NSApp.currentEvent, event.type == .keyDown {
            confirmationKeys[id] = (event.timestamp, event.keyCode)
          }
        #endif
        clearMarked(id, keepWatching: true)
        if finishing { checked = 2 }
      }
    }
    let bytes = Array(text.utf8)
    bytes.withUnsafeBufferPointer { buffer in
      check(
        eidos_ui_event(
          app, id, (kind == 4 || kind == 12 || kind == 13 || kind == 17 || kind == 18) ? 1 : (kind == 5 || kind == 11) ? 2 : 0,
          EidosBytes(data: buffer.baseAddress, len: buffer.count), checked))
    }
    (sender as? BoundSwitch)?.accepted = checked != 0
    flush()
  }
  private func submit(_ id: UInt32, modifiers: UInt8 = 0) -> Bool {
    guard !closed, !applying, submitInputs.contains(id) else { return false }
    check(eidos_ui_event(app, id, 3, EidosBytes(data: nil, len: 0), modifiers))
    flush()
    return true
  }
  func queueScroll(_ id: UInt32, _ offset: Double, _ width: CGFloat, _ height: CGFloat) {
    guard !closed, !applying else { return }
    pendingScroll[id] = (offset, width, height)
    guard !scrollScheduled else { return }
    scrollScheduled = true
    DispatchQueue.main.async { [weak self] in
      guard let self, !self.closed else { return }
      self.scrollScheduled = false
      let pending = self.pendingScroll
      self.pendingScroll.removeAll()
      for (id, value) in pending where self.views[id] != nil {
        self.check(eidos_ui_scroll(self.app, id, value.0, Float(value.1), Float(value.2)))
        self.flush()
      }
    }
  }
  func flush() {
    guard !closed, !pumping else { return }
    pumping = true
    defer { pumping = false; systemServices?.resume(); imagePool?.resume(); environment?.resume(); focusCoordinator?.resume(); shortcutCoordinator?.resume(); menuCoordinator?.resume(); interactionEvents?.resume(); NativeWindows.resume() }
    var needsLayout = true
    for _ in 0..<64 {
      let count = applyUpdates()
      let viewportChanged = reportViewports()
      if viewportChanged {
        needsLayout = true
        continue
      }
      if count == 0 && !needsLayout {
        if !pendingReveals.isEmpty {
          applyReveals(ready: intrinsicWidth != nil || !root.bounds.isEmpty)
        }
        return
      }
      performLayout()
      needsLayout = false
    }
    DispatchQueue.main.async { [weak self] in self?.flush() }
  }
  @discardableResult func applyUpdates() -> Int {
    applying = true
    defer { applying = false; systemServices?.resume(); imagePool?.resume() }
    var batch = EidosCommands()
    check(eidos_ui_updates(app, &batch))
    if let commands = batch.data {
      for command in UnsafeBufferPointer(start: commands, count: batch.len) {
        switch command.op {
        case 72:
          let id = command.id
          guard let view = views[id], presence[id] == nil,
            kinds[id] == 0 || kinds[id] == 1 || kinds[id] == 10 else { break }
          let observer = NativePresence()
          presence[id] = observer
          observer.attach(self, view, id)
        case 76:
          #if os(macOS)
            let id = command.id
            guard let grid = views[id] as? FlippedView else { break }
            grid.gridColumns = Int(command.index)
            grid.gridAdmission = { [weak self, weak grid] button in
              guard let self, !self.closed, let grid, self.views[id] === grid,
                let child = UInt32(exactly: button.tag), self.views[child] === button,
                self.parents[child] == Int32(exactly: id) else { return false }
              return self.acceptsAction(child, from: button)
            }
          #endif
        case 77:
          #if os(macOS)
            if views[command.id] != nil { dialogKeys[command.id] = (command.index, command.kind) }
          #endif
        case 75:
          if kinds[command.id] == 4 || kinds[command.id] == 17 { observedInputs.insert(command.id) }
        case 64: pendingReveals[command.index] = (command.id, command.checked != 0)
        case 81:
          guard kinds[command.id] == 15, let button = views[command.id] as? NativeButton else { break }
          button.rowSelected = command.checked != 0
          applyAppearance(command.id, appearances[command.id] ?? EidosAppearance())
        case 82:
          guard let button = views[command.id] as? NativeButton else { break }
          #if os(macOS)
            button.setAccessibilityExpanded(command.checked != 0)
            button.cell?.setAccessibilityExpanded(command.checked != 0)
          #else
            if #available(iOS 18.0, *) {
              button.accessibilityExpandedStatus = command.checked != 0 ? .expanded : .collapsed
            }
          #endif
        case 83:
          guard kinds[command.id] == 6 else { break }
          let name = string(command.text)
          #if os(macOS)
            views[command.id]?.setAccessibilityLabel(name.isEmpty ? nil : name)
          #else
            views[command.id]?.accessibilityLabel = name.isEmpty ? nil : name
          #endif
        case 84:
          #if os(macOS)
            guard kinds[command.id] == 4, let field = views[command.id] as? NativeInput else { break }
            field.alignment = command.index & 1 != 0 ? .center : .natural
            field.selectOnFocus = command.index & 2 != 0
          #endif
        case 85:
          #if os(macOS)
            guard kinds[command.id] == 4, let field = views[command.id] as? NativeInput,
              let window = field.window, window.isKeyWindow, ownsInput(field, in: window),
              field.isEditable, field.isEnabled, !field.isHiddenOrHasHiddenAncestor,
              !markedInputs.contains(command.id), let editor = field.currentEditor() as? NSTextView,
              window.firstResponder === editor, !editor.hasMarkedText() else { break }
            NSApp.orderFrontCharacterPalette(field)
          #endif
        case 86:
          guard let button = views[command.id] as? NativeButton else { break }
          #if os(macOS)
            button.setAccessibilityElement(command.checked == 0)
            button.cell?.setAccessibilityElement(command.checked == 0)
          #else
            button.isAccessibilityElement = command.checked == 0
          #endif
        case 87:
          #if os(macOS)
            guard let button = views[command.id] as? NativeButton else { break }
            button.accentOpacity = CGFloat(min(command.index, 255)) / 255
            applyAppearance(command.id, appearances[command.id] ?? EidosAppearance())
          #endif
        case 38: overlays.present(command, self)
        case 46:
          guard kinds[command.id] == 4, let field = views[command.id] as? NativeInput else { break }
          field.makePlain(CGSize(width: CGFloat(command.index & 0xffff), height: CGFloat(command.index >> 16)))
          #if os(macOS)
            field.editorOutset = command.checked != 0 ? 2 : 0
          #endif
        case 48: hideDecorativeText(command.id)
        case 69:
          guard kinds[command.id] == 4, let field = views[command.id] as? NativeInput else { break }
          let hint = string(command.text)
          #if os(macOS)
            applyPlaceholder(command.id, replacement: hint)
            if let name = spokenTextLabels[command.id] { field.cell?.setAccessibilityLabel(name) }
          #else
            field.placeholderLabel = hint
            field.hasExplicitPlaceholder = true
            applyPlaceholder(command.id)
          #endif
          field.invalidateIntrinsicContentSize()
        case 49:
          guard kinds[command.id] == 4 else { break }
          placeholderColors[command.id] = command.checked != 0 ? command.index : nil
          applyPlaceholder(command.id)
        case 47:
          guard let kind = kinds[command.id], kind == 2 || kind == 4 || kind == 17,
                let view = views[command.id] else { break }
          let spoken = string(command.text)
          #if os(macOS)
            let name = spoken.isEmpty ? nil : spoken
            spokenTextLabels[command.id] = name
            view.setAccessibilityLabel(name)
            // AppKit may expose the existing text cell directly under the window.
            (view as? NSTextField)?.cell?.setAccessibilityLabel(name)
          #else
            view.accessibilityLabel = spoken.isEmpty ? nil : spoken
          #endif
        case 45:
          guard let view = views[command.id] else { break }
          let identifier = string(command.text)
          #if os(macOS)
            ((view as? NativeOTP)?.field ?? view).setAccessibilityIdentifier(identifier)
          #else
            ((view as? NativeOTP)?.field ?? (view as? NativeToggle)?.control ?? view).accessibilityIdentifier = identifier
          #endif
        case 44: setColorScheme(command.kind)
        case 43:
          if let button = views[command.id] as? NativeButton {
            button.actionChecked = command.checked != 0
            button.applyActionRole(appearances[command.id]?.mask ?? 0)
            if command.index == 2 {
              #if os(macOS)
                button.setAccessibilityExpanded(button.actionChecked)
              #else
                if #available(iOS 18.0, *) {
                  button.accessibilityExpandedStatus = button.actionChecked ? .expanded : .collapsed
                } else {
                  button.accessibilityValue = button.actionChecked ? "Expanded" : "Collapsed"
                }
              #endif
              continue
            }
          }
          #if os(macOS)
            if let button = views[command.id] as? NSButton {
              if command.index == 1 {
                button.setAccessibilityRole(.link)
                button.setAccessibilityValue(command.checked != 0 ? "Visited" : nil)
              } else {
                button.setAccessibilityRole(.checkBox)
                button.setAccessibilityValue(NSNumber(value: command.checked != 0))
              }
            }
          #else
            if let button = views[command.id] as? UIButton {
              if command.index == 1 {
                button.accessibilityTraits.remove(.button)
                button.accessibilityTraits.insert(.link)
                button.accessibilityValue = command.checked != 0 ? "Visited" : nil
              } else if command.checked != 0 {
                button.accessibilityTraits.insert(.selected)
              } else {
                button.accessibilityTraits.remove(.selected)
              }
            }
          #endif
        case 42:
          #if os(macOS)
            if let button = views[command.id] as? NSButton {
              button.allowsMixedState = command.index == 2
              button.state = command.index == 2 ? .mixed : command.index == 1 ? .on : .off
            }
          #else
            if let button = views[command.id] as? UIButton {
              let selected = command.index == 1
              let symbol = command.kind == 20
                ? (selected ? "checkmark.circle.fill" : "circle")
                : (command.index == 2 ? "minus.square.fill" : selected ? "checkmark.square.fill" : "square")
              button.configuration?.image = UIImage(systemName: symbol)
              button.accessibilityValue = command.index == 2 ? "Mixed" : nil
              if selected { button.accessibilityTraits.insert(.selected) }
              else { button.accessibilityTraits.remove(.selected) }
            }
          #endif
        case 40: _ = NativeArrows(self, command)
        case 41: (views[command.id] as? NativeButton)?.applyItemInfo(command)
        case 39: overlays.bind(command.id, self)
        case 35:
          if let button = views[command.id] as? NativeButton {
            button.rowSelected = command.checked != 0
            applyAppearance(command.id, appearances[command.id] ?? EidosAppearance())
          }
        case 36:
          if let view = views[command.id] {
            if command.checked == 0 {
              cancelReveals(in: command.id)
              focusCoordinator?.hidden(view)
              // End-editing notifications during a batch cannot reenter Rust.
              // Invalidate marked-text observers before the native resignation.
              #if os(macOS)
                if let input = projectedInput, input.isInside(view) { clearMarked(input.id) }
              #endif
              for id in markedInputs.union(markObservers.keys) {
                if let field = views[id], field === view || field.isDescendant(of: view) {
                  clearMarked(id)
                }
              }
            }
            navigation.show(view, command)
            #if os(macOS)
              projectedInput?.visibilityChanged(command.id, visible: command.checked != 0)
            #else
              if command.checked == 0 {
                for (id, observer) in presence where !presenceVisible(id) { observer.update(false) }
              }
            #endif
          }
        case 37:
          navigation.register(command.id, self)
        case 56:
          #if os(macOS)
            if let popup = searchPopups[command.id] {
              popup.update(command)
            } else if let field = views[command.id] as? NativeSearch {
              let popup = NativeSuggestions(self, field, command)
              searchPopups[command.id] = popup
              field.suggestions = popup
            }
          #endif
        case 60:
          #if os(macOS)
            if decorationOwners[command.id] == nil {
              (views[command.id] as? NativeTextLabel)?.requestSwiftUIText()
            }
          #endif
        case 51, 55, 59: break // WinUI-only metadata
        case 61:
          #if os(macOS)
            if let label = views[command.id] as? NativeTextLabel {
              label.alignment = .center
              label.refreshInk()
            }
          #else
            (views[command.id] as? UILabel)?.textAlignment = .center
            (views[command.id] as? NativeSelectableText)?.textAlignment = .center
          #endif
        case 54:
          guard kinds[command.id] == 2, (1...6).contains(command.index) else { break }
          #if os(macOS)
            #if compiler(>=6.2)
              if #available(macOS 26.0, *), let field = views[command.id] as? NativeTextLabel {
                field.setAccessibilityRole(.headingRole)
                field.cell?.setAccessibilityRole(.headingRole)
              }
            #endif
          #else
            views[command.id]?.accessibilityTraits.insert(.header)
          #endif
        case 50:
          #if os(macOS)
            if let button = views[command.id] as? NativeButton {
              func ink(_ value: UInt32) -> NSColor? {
                if command.checked == 0 { return nil }
                return command.checked == 2
                  ? NSColor.labelColor.withAlphaComponent(CGFloat(value & 255) / 255) : color(value)
              }
              button.setFeedback(hover: ink(command.kind), pressed: ink(command.index),
                                 duration: TimeInterval(command.parent) / 1000)
            }
          #endif
        case 33, 34, 52, 53:
          if let view = views[command.id] {
            help[command.id, default: NativeHelp()].apply(command, to: view)
          }
        case 32:
          if let button = views[command.id] as? NativeButton {
            let id = command.id
            button.observe = { [weak self, weak button] bits in
              guard let self, !self.closed, let button, self.views[id] === button else { return }
              if eidos_ui_event(self.app, id, 4, EidosBytes(), bits) == 1 { self.flush() }
            }
          }
        case 63:
          #if os(macOS)
            let id = command.id
            if let button = views[id] as? NativeButton {
              button.middleClick = { [weak self, weak button] in
                guard let self, !self.closed, let button, self.views[id] === button else { return }
                if eidos_ui_event(self.app, id, 12, EidosBytes(), 0) == 1 { self.flush() }
              }
            }
          #endif
        case 62:
          #if os(macOS)
            if kinds[command.id] == 4 { plainTabInputs.insert(command.id) }
          #endif
        case 31:
          submitInputs.insert(command.id)
          #if os(macOS)
            if command.index == 3 && kinds[command.id] == 4 { nonrepeatingInputs.insert(command.id) }
            else { nonrepeatingInputs.remove(command.id) }
          #endif
          if command.index == 1 { modifiedSubmitInputs.insert(command.id) }
          else { modifiedSubmitInputs.remove(command.id) }
          #if !os(macOS)
            if let field = (views[command.id] as? NativeOTP)?.field ?? (views[command.id] as? UITextField) {
              field.delegate = self
              field.returnKeyType = kinds[command.id] == 17 ? .search : .done
              if kinds[command.id] == 13 || field.keyboardType == .numberPad || field.keyboardType == .decimalPad {
                field.enableNumericSubmit()
              }
            }
          #endif
        case 30:
          let payload = data(command.text)
          DispatchQueue.main.async { [weak self] in
            guard let self, !self.closed else { return }
            self.onIntent?(payload)
          }
        case 9, 10: services.command(command)
        case 11, 12: images.command(command)
        case 13, 14: focus.command(command)
        case 65: focusCoordinator?.cancelPending(command.id)
        case 15, 16: shortcuts.command(command)
        case 26...29: transfers.command(command)
        case 24:
          precondition(command.index == 1 && command.text.len == 16)
          let bytes=data(command.text);guard let canvas=views[command.id] as? NativeCanvas else{preconditionFailure("Gesture target is not canvas")}
          canvas.input.configure(NativeMenus.word(bytes,0,8),UInt32(NativeMenus.word(bytes,8,4)),UInt32(NativeMenus.word(bytes,12,4)))
        case 25:precondition(command.text.len == 0);(views[command.id] as? NativeCanvas)?.input.remove()
        case 17...20: menus.command(command)
        case 21...23: NativeWindows.command(host:self, command:command)
        case 8:
          guard let component = components[command.id] else {
            preconditionFailure("Unknown extension")
          }
          component.update(data(command.native_extension.properties))
        case 0: create(command)
        case 1: remove(command.id)
        case 2:
          let text = string(command.text)
          (views[command.id] as? NativeOTP)?.setValue(text)
          (views[command.id] as? NativeOTPDisplay)?.setValue(text)
          #if os(macOS)
            if let field = views[command.id] as? NSTextField,
              (field.currentEditor() as? NSTextView)?.hasMarkedText() != true,
              !field.stringValue.utf16.elementsEqual(text.utf16)
                || (field is NativeInput && field.currentEditor()?.string.utf16.elementsEqual(text.utf16) == false) {
              if let input = field as? NativeInput {
                input.replaceCommittedValue(text)
              } else {
                field.stringValue = text
              }
              (field as? NativeSearch)?.suggestions?.edited(marked: false)
              (field as? NativeTextLabel)?.refreshInk()
              if let label = field as? NativeTextLabel, label.isSelectable,
                 let editor = label.currentEditor(), editor.string != text {
                editor.string = text
              }
              if !spokenTextLabels.isEmpty, let name = spokenTextLabels[command.id] {
                field.cell?.setAccessibilityLabel(name)
              }
            }
            if let button = views[command.id] as? NSButton { button.title = text }
          #else
            if let field = views[command.id] as? UITextField, field.text != text, field.markedTextRange == nil {
              field.text = text
            }
            if let label = views[command.id] as? NativeSelectableText, label.text != text {
              label.text = text
            }
            if let label = views[command.id] as? UILabel {
              label.text = text
              if label is NativeBadge && label.accessibilityValue != nil { label.accessibilityValue = text }
            }
            if let button = views[command.id] as? NativeButton, button.actionRole == 4 {
              button.accessibilityLabel = text
            } else if let button = views[command.id] as? UIButton {
              button.setTitle(text, for: .normal)
              button.configuration?.title = text
            }
          #endif
          (views[command.id] as? NativeButton)?.applyActionRole(appearances[command.id]?.mask ?? 0)
        case 6: (views[command.id] as! NativeVirtualList).setMetrics(command.virtual_info)
        case 7:
          let canvas = views[command.id] as! NativeCanvas
          canvas.drawing.replace(command.drawing)
          #if os(macOS)
            canvas.needsDisplay = true
          #else
            canvas.setNeedsDisplay()
          #endif
        case 5: applyAppearance(command.id, command.appearance)
        case 4:
          guard let view = views[command.id], let parent = view.superview else {
            preconditionFailure("Missing move target")
          }
          #if os(macOS)
            let siblings = parent.subviews.filter { $0 !== view }
            let index = min(Int(command.index), siblings.count)
            if index == 0 {
              parent.addSubview(view, positioned: .below, relativeTo: siblings.first)
            } else {
              parent.addSubview(view, positioned: .above, relativeTo: siblings[index - 1])
            }
          #else
            parent.insertSubview(view, at: min(Int(command.index), parent.subviews.count - 1))
          #endif
        case 3:
          #if os(macOS)
            (views[command.id] as? NSButton)?.state = command.checked != 0 ? .on : .off
          #else
            (views[command.id] as? NativeToggle)?.control.display(command.checked != 0)
          #endif
          (views[command.id] as? BoundSwitch)?.display(command.checked != 0)
        default: preconditionFailure("Unknown Eidos command")
        }
      }
    }
    if enabledDirty {
      updateEnabled()
      enabledDirty = false
    }
    #if os(macOS)
      if batch.len != 0 {
        for popup in searchPopups.values { popup.reconcile() }
      }
    #endif
    return batch.len
  }
  func layout() { flush() }
  func performLayout() {
    let wasApplying = applying
    applying = true
    defer {
      #if os(macOS)
        if !labelMeasurements.isEmpty { labelMeasurements.removeAll(keepingCapacity: true) }
      #endif
      applying = wasApplying
    }
    let width = intrinsicWidth ?? root.bounds.width
    guard width > 0 else { return }
    var preferred = EidosUiSize()
    guard layoutFrames(width, preferred: &preferred) else { return }
    #if os(macOS)
      // Finish consuming the borrowed frame batch before reporting widths.
      // Bound retries in case a native layout oscillates between two sizes.
      for _ in 0..<2 {
        guard updateScrollbarWidths() else { break }
        guard layoutFrames(width, preferred: &preferred) else { return }
      }
    #endif
    if intrinsicWidth != nil {
      preferredSizeDidChange(CGSize(width: width, height: CGFloat(preferred.height)))
    }
    overlays.layout()
    #if os(macOS)
      templateLayers?.schedule()
      projectedInput?.schedule()
    #endif
  }
  private func layoutFrames(_ width: CGFloat, preferred: inout EidosUiSize) -> Bool {
    var frames = EidosFrames()
    let measure: EidosUiMeasure = { context, id, width, height in
      let host = Unmanaged<EidosHost>.fromOpaque(context!).takeUnretainedValue()
      guard let view = host.views[id] else { return EidosUiSize(width: 0, height: 0) }
      if let badge = view as? NativeBadge {
        let size = badge.badgeSize
        return EidosUiSize(width: Float(size.width), height: Float(size.height))
      }
      if let component = host.components[id] {
        let size = component.measure(
          CGSize(
            width: width < 0 ? .greatestFiniteMagnitude : CGFloat(width),
            height: height < 0 ? .greatestFiniteMagnitude : CGFloat(height)))
        return EidosUiSize(width: Float(size.width), height: Float(size.height))
      }
      #if os(macOS)
        let size: NSSize
        if let field = view as? NSTextField, !field.isEditable, width >= 0 {
          // AppKit measures with unbounded height, so only width affects this label within a pass.
          let isLabel = host.kinds[id] == 2
          if isLabel, let previous = host.labelMeasurements[id], previous.width == width {
            size = previous.size
          } else {
            let measured: NSSize
            if isLabel && field.maximumNumberOfLines == 1 {
              // Truncation must not request the full unwrapped width or another line.
              let natural = field.fittingSize
              measured = NSSize(width: min(CGFloat(width), natural.width), height: natural.height)
            } else {
              measured = field.cell!.cellSize(
                forBounds: NSRect(
                  x: 0, y: 0, width: CGFloat(width), height: .greatestFiniteMagnitude))
            }
            // Taffy rounds frames to whole points. Rounding a label down can
            // move the final glyph onto an extra line outside its frame.
            size = isLabel ? NSSize(width: ceil(measured.width), height: ceil(measured.height)) : measured
            if isLabel { host.labelMeasurements[id] = (width, size) }
          }
        } else {
          var fit = view.fittingSize
          if let button = view as? NativeButton {
            if button.actionRole == 4 { fit.width = max(32, fit.width) }
            if button.actionRole == 5 { fit.width += 24 }
          }
          size = host.kinds[id] == 2 ? NSSize(width: ceil(fit.width), height: ceil(fit.height)) : fit
        }
      #else
        let proposal = CGSize(
          width: width < 0 ? CGFloat.greatestFiniteMagnitude : CGFloat(width),
          height: height < 0 ? CGFloat.greatestFiniteMagnitude : CGFloat(height))
        let size: CGSize
        if let label = view as? NativeSelectableText {
          size = label.measuredSize(proposal)
        } else if host.kinds[id] == 2, let label = view as? UILabel {
          // Taffy places views on whole points. Preserve the last glyph when
          // UIKit measures a line on a fractional point boundary.
          let fit = host.measurements.size(ofPlainLabel: label, fitting: proposal)
          let measuredWidth = label.numberOfLines == 1 ? min(proposal.width, fit.width) : fit.width
          size = CGSize(width: ceil(measuredWidth), height: ceil(fit.height))
        } else {
          if let button = view as? NativeButton, button.decoration == nil {
            var fit = button.intrinsicContentSize
            if button.actionRole == 4 { fit.width = max(44, fit.width) }
            size = CGSize(width: min(proposal.width, ceil(fit.width)), height: ceil(fit.height))
          } else {
            size = view.sizeThatFits(proposal)
          }
        }
      #endif
      return EidosUiSize(width: Float(size.width), height: Float(size.height))
    }
    let context = Unmanaged.passUnretained(self).toOpaque()
    if intrinsicWidth != nil {
      check(eidos_ui_layout_intrinsic(app, Float(width), measure, context, &frames, &preferred))
      guard preferred.height >= 0 else { return false }
    } else {
      check(eidos_ui_layout(app, Float(width), Float(root.bounds.height), measure, context, &frames))
    }
    if let data = frames.data {
      let changes = UnsafeBufferPointer(start: data, count: frames.len)
      for frame in changes { self.frames[frame.id] = frame }
      for frame in changes {
        let parentID = parents[frame.id] ?? -1
        let parentFrame = parentID < 0 ? nil : self.frames[UInt32(parentID)]
        var rect = CGRect(
          x: CGFloat(frame.x - (parentFrame?.x ?? 0)), y: CGFloat(frame.y - (parentFrame?.y ?? 0)),
          width: CGFloat(frame.width), height: CGFloat(frame.height))
        if parentID >= 0, let virtual = views[UInt32(parentID)] as? NativeVirtualList {
          rect.origin.y += virtual.physicalOffset
        }
        if parentID >= 0, kinds[UInt32(parentID)] == 15, let parentFrame {
          #if os(macOS)
            let rtl = root.userInterfaceLayoutDirection == .rightToLeft
          #else
            let rtl = root.effectiveUserInterfaceLayoutDirection == .rightToLeft
          #endif
          if rtl { rect.origin.x = CGFloat(parentFrame.width) - rect.maxX }
        }
        #if !os(macOS)
          if let segments = views[frame.id] as? NativeSegments {
            segments.place(in: rect)
          } else {
            views[frame.id]?.frame = rect
          }
        #else
          if let isolated = projectedInput?.field, views[frame.id] === isolated { continue }
          if let field = views[frame.id] as? NativeInput, field.editorOutset > 0, rect.width > 0 {
            rect = rect.insetBy(dx: -field.editorOutset, dy: 0)
          }
          views[frame.id]?.frame = rect
          if kinds[frame.id] == 6 { dirtyViewports.insert(frame.id) }
        #endif
        #if !os(macOS)
          if parentID >= 0, kinds[UInt32(parentID)] != 7,
            let scroll = views[UInt32(parentID)] as? UIScrollView
          {
            scroll.contentSize = CGSize(width: rect.maxX, height: rect.maxY)
          }
        #endif
      }
    }
    return true
  }
  func reportViewports() -> Bool {
    for (id, view) in views where kinds[id] == 7 {
      let virtual = view as! NativeVirtualList
      #if os(macOS)
        let size = virtual.contentView.bounds.size
      #else
        let size = virtual.bounds.size
      #endif
      if size.width > 0 && size.height > 0 && reportedViewports[id] != size {
        reportedViewports[id] = size
        check(
          eidos_ui_scroll(app, id, virtual.logicalOffset, Float(size.width), Float(size.height)))
        return true
      }
    }
    return false
  }
  func hideDecorativeText(_ id: UInt32) {
    guard kinds[id] == 2, let view = views[id] else { return }
    #if os(macOS)
      (view as? NativeTextLabel)?.decorative = true
      // AppKit may expose the text cell directly in the window's AX children.
      view.setAccessibilityElement(false)
      view.setAccessibilityChildren([])
      if let label = view as? NSTextField {
        label.cell?.setAccessibilityElement(false)
        label.refusesFirstResponder = true
      }
    #else
      view.isAccessibilityElement = false
      view.accessibilityElementsHidden = true
      view.isUserInteractionEnabled = false
    #endif
  }

  private func applyFocusColor(_ view: NativeView) {
    #if os(macOS)
      view.effectiveAppearance.performAsCurrentDrawingAppearance {
        view.layer?.borderColor = NSColor.keyboardFocusIndicatorColor.cgColor
      }
    #else
      view.layer.borderColor = view.tintColor.resolvedColor(with: view.traitCollection).cgColor
    #endif
  }

  #if os(macOS)
    private func color(_ rgba: UInt32) -> NSColor {
      NSColor(
        srgbRed: CGFloat((rgba >> 24) & 255) / 255, green: CGFloat((rgba >> 16) & 255) / 255,
        blue: CGFloat((rgba >> 8) & 255) / 255, alpha: CGFloat(rgba & 255) / 255)
    }
  #else
    private func color(_ rgba: UInt32) -> UIColor {
      UIColor(
        red: CGFloat((rgba >> 24) & 255) / 255, green: CGFloat((rgba >> 16) & 255) / 255,
        blue: CGFloat((rgba >> 8) & 255) / 255, alpha: CGFloat(rgba & 255) / 255)
    }
  #endif

  private func applyPlaceholder(_ id: UInt32, replacement: String? = nil) {
    guard let field = views[id] as? NativeInput else { return }
    let secondary = (appearances[id]?.mask ?? 0) & (1 << 25) != 0
    #if os(macOS)
      let text = replacement ?? field.placeholderAttributedString?.string ?? field.placeholderString ?? ""
      let tint = placeholderColors[id].map { rgba in
        NSWorkspace.shared.accessibilityDisplayShouldIncreaseContrast
          ? NSColor.labelColor.withAlphaComponent(1) : color(rgba)
      } ?? (secondary ? NSColor.secondaryLabelColor : nil)
      if let tint {
        field.placeholderAttributedString = NSAttributedString(
          string: text, attributes: [.foregroundColor: tint])
      } else {
        field.placeholderString = text
      }
    #else
      let tint = placeholderColors[id].map { rgba in
        field.traitCollection.accessibilityContrast == .high
          ? UIColor.label.withAlphaComponent(1) : color(rgba)
      } ?? (secondary ? UIColor.secondaryLabel : nil)
      if tint == nil && field.hasExplicitPlaceholder {
        field.attributedPlaceholder = nil
        field.placeholder = field.placeholderLabel
        return
      }
      // UIKit inputs normally use the label only for accessibility.
      field.attributedPlaceholder = tint.map {
        NSAttributedString(string: field.placeholderLabel, attributes: [.foregroundColor: $0])
      }
    #endif
  }

  // Layer colors and explicit placeholder overrides depend on native contrast.
  func refreshNativeColors() {
    for id in focusBorders {
      if let view = views[id] { applyFocusColor(view) }
    }
    for id in placeholderColors.keys { applyPlaceholder(id) }
  }

  func applyAppearance(_ id: UInt32, _ style: EidosAppearance) {
    guard let view = views[id] else { preconditionFailure("Missing appearance target") }
    let previous = appearances[id]
    let wasEnabled = previous == nil || previous!.mask & 128 == 0 || previous!.enabled != 0
    let nowEnabled = style.mask & 128 == 0 || style.enabled != 0
    if wasEnabled != nowEnabled { enabledDirty = true }
    var cached = style
    if style.font_family.len > 0 {
      fontFamilies[id] = string(style.font_family)
    } else if style.mask & 1024 == 0 {
      fontFamilies.removeValue(forKey: id)
    }
    cached.font_family = EidosBytes(data: nil, len: 0)
    appearances[id] = cached
    func has(_ bit: UInt32) -> Bool { style.mask & (1 << bit) != 0 }
    let focusBorder = has(23) && !has(2) && (kinds[id] == 0 || kinds[id] == 1 || kinds[id] == 10)
    if focusBorder { focusBorders.insert(id) }
    else if let previous, previous.mask & (1 << 23) != 0 { focusBorders.remove(id) }
    let secondary = has(22) && kinds[id] == 2
    let changed = style.mask ^ (previous?.mask ?? 0)
    if kinds[id] == 15, changed & (1 << 28) != 0 {
      (view as? NativeButton)?.preserveDisabledContent = has(28)
      enabledDirty = true
    }
    if changed & ((1 << 24) | (1 << 26) | (1 << 31)) != 0, kinds[id] == 2 {
      // Bit 31 selects middle truncation only on single-line ellipsized labels.
      // Leave the complete string and any explicit accessibility name intact.
      let truncation: NSLineBreakMode = has(24) && has(31) ? .byTruncatingMiddle : .byTruncatingTail
      #if os(macOS)
        if let label = view as? NativeTextLabel {
          label.insetFree = has(26) && !label.isSelectable
          label.maximumNumberOfLines = has(24) || has(26) ? 1 : 0
          label.lineBreakMode = has(24) ? truncation : (has(26) ? .byClipping : .byWordWrapping)
        }
      #else
        if let label = view as? NativeSelectableText {
          label.textContainer.maximumNumberOfLines = has(24) || has(26) ? 1 : 0
          label.textContainer.lineBreakMode = has(24) ? truncation : (has(26) ? .byClipping : .byWordWrapping)
        }
        if let label = view as? UILabel {
          label.numberOfLines = has(24) || has(26) ? 1 : 0
          label.lineBreakMode = has(26) && !has(24) ? .byClipping : truncation
        }
      #endif
    }
    if changed & (1 << 25) != 0, kinds[id] == 4, placeholderColors[id] == nil {
      applyPlaceholder(id)
    }
    func styledFont(_ base: EditorFont, scale: Bool = true) -> EditorFont {
      let tabular = kinds[id] == 2 && has(21)
      guard tabular || style.mask & (8 | 1024 | 2048 | 4096) != 0 else { return base }
      let size = has(3) ? CGFloat(style.font_size) : base.pointSize
      #if os(macOS)
        typealias Descriptor = NSFontDescriptor
      #else
        typealias Descriptor = UIFontDescriptor
        let italic = Descriptor.SymbolicTraits.traitItalic
      #endif
      var descriptor = base.fontDescriptor
      let tabularSystem = tabular && fontFamilies[id] == nil
      if has(11) || tabularSystem {
        let weights: [EditorFont.Weight] = [
          .ultraLight, .thin, .light, .regular, .medium, .semibold, .bold, .heavy, .black
        ]
        let weight = has(11) ? weights[min(8, max(0, (Int(style.font_weight) + 50) / 100 - 1))] : .regular
        descriptor = tabularSystem
          ? EditorFont.monospacedDigitSystemFont(ofSize: size, weight: weight).fontDescriptor
          : EditorFont.systemFont(ofSize: size, weight: weight).fontDescriptor
        if let family = fontFamilies[id] {
          descriptor = Descriptor(fontAttributes: [
            .family: family, .traits: [Descriptor.TraitKey.weight: weight.rawValue]
          ])
        }
      } else if let family = fontFamilies[id] {
        descriptor = Descriptor(fontAttributes: [.family: family])
      }
      if tabular && !tabularSystem {
        descriptor = descriptor.addingAttributes([.featureSettings: [[
          kCTFontFeatureTypeIdentifierKey: kNumberSpacingType,
          kCTFontFeatureSelectorIdentifierKey: kMonospacedNumbersSelector
        ]]])
      }
      #if os(macOS)
        var font = NSFont(descriptor: descriptor, size: size) ?? .systemFont(ofSize: size)
        if has(12) {
          let manager = NSFontManager.shared
          font = style.font_italic != 0
            ? manager.convert(font, toHaveTrait: .italicFontMask)
            : manager.convert(font, toNotHaveTrait: .italicFontMask)
        }
        return font
      #else
        if has(12) {
          descriptor = UIFont(descriptor: descriptor, size: size).fontDescriptor
          var traits = descriptor.symbolicTraits
          if style.font_italic != 0 { traits.insert(italic) } else { traits.remove(italic) }
          descriptor = descriptor.withSymbolicTraits(traits) ?? descriptor
        }
        let font = UIFont(descriptor: descriptor, size: size)
        return has(3) && scale
          ? UIFontMetrics(forTextStyle: .body).scaledFont(for: font, compatibleWith: view.traitCollection)
          : font
      #endif
    }
    #if os(macOS)
      view.wantsLayer = true
      view.layer?.backgroundColor = has(0) ? color(style.background_rgba).cgColor : nil
      if focusBorder { applyFocusColor(view) }
      else { view.layer?.borderColor = has(2) ? color(style.border_rgba).cgColor : NSColor.clear.cgColor }
      view.layer?.borderWidth = has(4) ? CGFloat(style.border_width) : 0
      view.layer?.cornerRadius = has(5) ? CGFloat(style.corner_radius) : 0
      view.layer?.masksToBounds = has(5)
      view.alphaValue = has(6) ? CGFloat(style.opacity) : 1
      if let scroll = view as? NSScrollView {
        scroll.drawsBackground = has(0)
        scroll.contentView.drawsBackground = has(0)
        scroll.backgroundColor = has(0) ? color(style.background_rgba) : .controlBackgroundColor
        scroll.contentView.backgroundColor = scroll.backgroundColor
      }
      if let editor = (view as? NativeEditorContainer)?.editorOwner {
        editor.appearance(font: styledFont(.systemFont(ofSize: 14), scale: false), foreground: has(1) ? color(style.foreground_rgba) : nil)
      }
      if let control = view as? NSControl, let base = defaultFonts[id] {
        let font = styledFont(base)
        if !(control is NativeInput) || control.font != font { control.font = font }
      }
      let tint: NSColor? = has(1) ? color(style.foreground_rgba) : has(29) ? .labelColor : nil
      if let field = view as? NSTextField {
        // Avoid reconfiguring a live input editor on selection-only changes.
        let input = field is NativeInput
        let fieldTint: NSColor? = !has(1) && (field as? NativeInput)?.useControlInk == true
            ? .controlTextColor : tint
        let ink = fieldTint ??
          (field.isEditable ? NSColor.textColor : has(20) ? .systemRed : secondary ? .secondaryLabelColor : .labelColor)
        if !input || field.textColor != ink { field.textColor = ink }
        (field as? NativeTextLabel)?.refreshInk()
        let plain = (field as? NativeInput)?.plainInsets != nil
        let bezeled = plain || style.mask & 53 != 0 ? false : (defaultBorders[id] ?? false)
        if !input || field.isBezeled != bezeled { field.isBezeled = bezeled }
        let draws = field.isEditable && !plain && !has(0)
        if !input || field.drawsBackground != draws { field.drawsBackground = draws }
        if field.isEditable && !plain && (!input || field.backgroundColor != .textBackgroundColor) {
          field.backgroundColor = .textBackgroundColor
        }
      }
      if kinds[id] == 4, let field = view as? NativeInput {
        (field.cell as? NativeInputCell)?.setInheritedSelection(has(30), for: field)
      }
      if kinds[id] == 16 { (view as? NSImageView)?.contentTintColor = tint }
      if let button = view as? NSButton {
        button.contentTintColor = tint
        button.bezelColor = has(0) ? color(style.background_rgba) : nil
        button.isBordered = (style.mask & 53 != 0) ? false : (defaultBorders[id] ?? true)
        button.bezelStyle = defaultBezels[id] ?? .rounded
        if button is NativeButton {
          button.hasDestructiveAction = has(17)
          if has(16) { button.isBordered = false }
          #if compiler(>=6.2)
          if #available(macOS 26.0, *) {
            button.tintProminence = has(15) ? .primary : .automatic
            if has(18) && button.isBordered { button.bezelStyle = .glass }
          } else if has(15) && button.isBordered {
            button.bezelColor = .controlAccentColor
          }
          #else
          if has(15) && button.isBordered { button.bezelColor = .controlAccentColor }
          #endif
        }
        if style.mask & 512 != 0,
          let bezel = NSButton.BezelStyle(rawValue: UInt(style.macos_bezel_style))
        {
          button.bezelStyle = bezel
          button.isBordered = true
        }
        if let button = button as? NativeButton {
          var hover = has(13) ? color(style.hover_background_rgba).cgColor : nil
          if let selected = button.rowSelected {
            button.setAccessibilitySelected(selected)
            button.cell?.setAccessibilitySelected(selected)
            if !has(9) { button.isBordered = false }
            if !has(5) { button.layer?.cornerRadius = 6 }
            if button.iconTile && selected {
              button.layer?.borderColor = NSColor.controlAccentColor.cgColor
              button.layer?.borderWidth = 2
              if tint == nil { button.contentTintColor = .controlAccentColor }
            }
            if !has(0) && selected {
              button.layer?.backgroundColor = NSColor.controlAccentColor.withAlphaComponent(0.20).cgColor
            }
            if !has(13) {
              hover = selected ? NSColor.controlAccentColor.withAlphaComponent(0.27).cgColor
                : NSColor.labelColor.withAlphaComponent(0.07).cgColor
            }
          }
          if button.accentOpacity > 0 {
            button.isBordered = false
            button.layer?.backgroundColor = NSColor.controlAccentColor.withAlphaComponent(button.accentOpacity).cgColor
          }
          button.configure(leading: has(14), trailing: has(19), hover: hover)
        }
      }
    #else
      view.backgroundColor = has(0) ? color(style.background_rgba) : nil
      if focusBorder { applyFocusColor(view) }
      else { view.layer.borderColor = has(2) ? color(style.border_rgba).cgColor : UIColor.clear.cgColor }
      view.layer.borderWidth = has(4) ? CGFloat(style.border_width) : 0
      view.layer.cornerRadius = has(5) ? CGFloat(style.corner_radius) : 0
      view.layer.masksToBounds = has(5) || (defaultClipping[id] ?? false)
      view.alpha = has(6) ? CGFloat(style.opacity) : 1
      if let editor = (view as? NativeEditorTextView)?.editorOwner {
        editor.appearance(font: styledFont(.systemFont(ofSize: 14), scale: false), foreground: has(1) ? color(style.foreground_rgba) : nil)
      }
      if let label = view as? NativeSelectableText {
        label.backgroundColor = has(0) ? color(style.background_rgba) : .clear
        label.textColor = has(1) ? color(style.foreground_rgba) : has(20) ? .systemRed : secondary ? .secondaryLabel : .label
        if let base = defaultFonts[id] { label.font = styledFont(base) }
      }
      if let label = view as? UILabel {
        // UILabel may retain an opaque backing when nil replaces its clear default.
        label.isOpaque = false
        label.backgroundColor = has(0) ? color(style.background_rgba) : .clear
        label.textColor = has(1) ? color(style.foreground_rgba) : has(20) ? .systemRed : secondary ? .secondaryLabel : .label
        if let base = defaultFonts[id] {
          label.font = styledFont(base)
        }
      }
      if let field = view as? UITextField {
        if kinds[id] != 17 {
          let plain = (field as? NativeInput)?.plainInsets != nil
          field.borderStyle = plain || style.mask & 53 != 0 ? .none : .roundedRect
        }
        field.textColor = has(1) ? color(style.foreground_rgba) : .label
        if let base = defaultFonts[id] {
          field.font = styledFont(base)
        }
      }
      if kinds[id] == 16 { view.tintColor = has(1) ? color(style.foreground_rgba) : .label }
      if let button = view as? UIButton {
        if (style.mask | (previous?.mask ?? 0)) & (15 << 15) != 0 {
          var config: UIButton.Configuration?
          if style.mask & 53 == 0 && !has(16) {
            if has(15) { config = .filled() }
            else if has(18) { config = .tinted() }
            #if compiler(>=6.2)
            if #available(iOS 26.0, *), has(18) {
              config = has(15) ? .prominentGlass() : .glass()
            }
            #endif
          }
          let tint: UIColor? = has(1) ? color(style.foreground_rgba) : (has(17) ? .systemRed : nil)
          config?.title = button.title(for: .normal)
          config?.titleLineBreakMode = .byTruncatingTail
          config?.contentInsets = NSDirectionalEdgeInsets(top: 4, leading: 12, bottom: 4, trailing: 12)
          config?.baseForegroundColor = tint
          button.tintColor = has(17) ? .systemRed : nil
          button.configuration = config
        }
        if let button = button as? NativeButton {
          var hover = has(13) ? color(style.hover_background_rgba) : nil
          if let selected = button.rowSelected {
            if selected { button.accessibilityTraits.insert(.selected) }
            else { button.accessibilityTraits.remove(.selected) }
            if !has(5) { button.layer.cornerRadius = 10 }
            if !has(0) && selected { button.backgroundColor = button.tintColor.withAlphaComponent(0.15) }
            if !has(13) { hover = selected ? button.tintColor.withAlphaComponent(0.22) : .tertiarySystemFill }
          }
          button.configure(leading: has(14), trailing: has(19), hover: hover)
        }
        button.setTitleColor(has(1) ? color(style.foreground_rgba) : nil, for: .normal)
        if let base = defaultFonts[id] {
          button.titleLabel?.font = styledFont(base)
        }
      }
      if let control = (view as? NativeToggle)?.control ?? (view as? UISwitch) {
        control.onTintColor = has(1) ? color(style.foreground_rgba) : nil
      }
      if let toggle = view as? NativeToggle {
        toggle.label.textColor = has(1) ? color(style.foreground_rgba) : .label
        if let base = defaultFonts[id] {
          toggle.label.font = styledFont(base)
        }
      }
    #endif
    if let badge = view as? NativeBadge {
      badge.automaticFill = !has(0)
      badge.automaticRadius = !has(5)
      badge.updateFill()
    }
    (view as? NativeButton)?.applyActionRole(style.mask)
    if let owner = decorationOwners[id] { inheritForeground(id, from: owner) }
    if let labels = buttonLabels[id] {
      for label in labels { inheritForeground(label, from: id) }
    }
  }
  func updateEnabled() {
    for (id, view) in views {
      var enabled = true
      var current: Int32 = Int32(id)
      #if os(macOS)
        var stop: Int32 = -1
        // ButtonContent excludes static labels and symbols from hit testing and AX.
        // Avoid AppKit's extra cell dimming without changing the button itself.
        if let owner = decorationOwners[id], kinds[id] == 2 || kinds[id] == 16,
          (views[owner] as? NativeButton)?.preserveDisabledContent == true {
          stop = Int32(owner)
        }
      #else
        let stop: Int32 = -1
      #endif
      while current >= 0 && current != stop {
        if let style = appearances[UInt32(current)], style.mask & 128 != 0, style.enabled == 0 {
          enabled = false
          break
        }
        current = parents[UInt32(current)] ?? -1
      }
      if overlays.blocks(id) { enabled = false }
      if !enabled, observedInputs.contains(id) { clearMarked(id) }
      // A disabled scrim still shields siblings underneath it.
      if let scrim = view as? NativeScrim {
        scrim.dismissalEnabled = enabled
        continue
      }
      (view as? NativeEditingEnabled)?.editingEnabled(enabled)
      #if os(macOS)
        (view as? NativeCanvas)?.enabled = enabled
        (view as? BuiltinProgress)?.setAccessibilityEnabled(enabled)
        (view as? BuiltinProgressRing)?.setAccessibilityEnabled(enabled)
        if let control = view as? NSControl, control.isEnabled != enabled {
          control.isEnabled = enabled
          (control as? NativeTextLabel)?.refreshInk()
        }
      #else
        if let ring = view as? BuiltinProgressRing {
          ring.accessibilityTraits = enabled ? [.updatesFrequently] : [.updatesFrequently, .notEnabled]
          continue
        }
        if view.isUserInteractionEnabled != enabled { view.isUserInteractionEnabled = enabled }
        if let control = view as? UIControl, control.isEnabled != enabled {
          control.isEnabled = enabled
        }
        if let toggle = view as? NativeToggle, toggle.control.isEnabled != enabled {
          toggle.control.isEnabled = enabled
        }
      #endif
    }
  }
  #if !os(macOS)
    func refreshFonts() {
      guard !closed else { return }
      let preferred = UIFont.preferredFont(
        forTextStyle: .body, compatibleWith: root.traitCollection)
      for (id, view) in views {
        if let label = view as? UILabel {
          let font = label is NativeBadge ? UIFont.preferredFont(forTextStyle: .caption1) : preferred
          defaultFonts[id] = font
          label.font = font
        }
        if let label = view as? NativeSelectableText {
          defaultFonts[id] = preferred
          label.font = preferred
        }
        if let input = view as? UITextField {
          defaultFonts[id] = preferred
          input.font = preferred
        }
        if let button = view as? UIButton {
          defaultFonts[id] = preferred
          button.titleLabel?.font = preferred
        }
        if let toggle = view as? NativeToggle {
          defaultFonts[id] = preferred
          toggle.label.font = preferred
        }
        if let style = appearances[id] { applyAppearance(id, style) }
      }
      invalidate()
    }
  #endif
  public func invalidate() {
    guard !closed else { return }
    #if !os(macOS)
      measurements.clear()
    #endif
    check(eidos_ui_invalidate_measurements(app))
    layout()
  }
}
#if os(macOS)
  extension EidosHost: NSTextFieldDelegate {
    public func control(_ control: NSControl, textView: NSTextView,
      doCommandBy commandSelector: Selector) -> Bool {
      guard let id = admittedControl(control) else { return false }
      if let popup = (control as? NativeSearch)?.suggestions {
        guard !textView.hasMarkedText(), !markedInputs.contains(id) else { return false }
        if NSApp.currentEvent?.modifierFlags.intersection([.command, .control, .option, .shift]).isEmpty != false,
           popup.command(commandSelector, editor: textView) { return true }
      }
      if let arrows = (control as? NativeSearch)?.arrows, !textView.hasMarkedText(),
        NSApp.currentEvent?.modifierFlags.intersection([.command, .control, .option, .shift]).isEmpty != false {
        if commandSelector == #selector(NSResponder.moveUp(_:)) { return arrows.send(1) }
        if commandSelector == #selector(NSResponder.moveDown(_:)) { return arrows.send(2) }
      }
      let event = NSApp.currentEvent
      let flags = event.flatMap { $0.type == .keyDown ? $0.modifierFlags : nil } ?? []
      let bits: UInt8 = (flags.contains(.shift) ? 1 : 0) | (flags.contains(.control) ? 2 : 0)
        | (flags.contains(.option) ? 4 : 0) | (flags.contains(.command) ? 8 : 0)
      let tab = commandSelector == #selector(NSResponder.insertTab(_:))
      let lineBreak = commandSelector == #selector(NSResponder.insertLineBreak(_:)) ||
        commandSelector == #selector(NSResponder.insertNewlineIgnoringFieldEditor(_:))
      let newline = commandSelector == #selector(NSResponder.insertNewline(_:))
      if (tab && plainTabInputs.contains(id)) || ((newline || lineBreak) && nonrepeatingInputs.contains(id)) {
        guard let field = control as? NativeInput, let window = field.window else { return false }
        func active() -> Bool {
          !closed && !applying && !pumping && views[id] === field && kinds[id] == 4
            && ownsInput(field, in: window)
            && !field.isHiddenOrHasHiddenAncestor && field.isEnabled && field.isEditable
            && window.firstResponder === textView && field.currentEditor() === textView
            && textView.isEditable
        }
        let key = event.flatMap { $0.type == .keyDown ? $0 : nil }
        let confirming = key.map { event in
          confirmationKeys[id].map { $0 == (event.timestamp, event.keyCode) } ?? false
        } ?? false
        switch FieldKeyRoute.resolve(command: tab ? .tab : lineBreak ? .lineBreak : .newline,
          keyCode: key?.keyCode, modifiers: bits, repeating: key?.isARepeat ?? false,
          active: active(), composing: textView.hasMarkedText() || markedInputs.contains(id),
          confirming: confirming, tab: plainTabInputs.contains(id),
          nonrepeatingSubmit: nonrepeatingInputs.contains(id)) {
        case .native: return false
        case .consume: return true
        case .plainTab:
          var handled: UInt8 = 0
          guard eidos_ui_plain_tab(app, id, &handled) == 1 else { return false }
          flush()
          // A callback can retire this editor even when declining the command.
          return handled != 0 || !active()
        case .submit: break
        }
      } else {
        let shiftedReturn = modifiedSubmitInputs.contains(id) && flags.contains(.shift)
          && (event?.keyCode == 36 || event?.keyCode == 76)
        guard newline || (shiftedReturn && lineBreak),
          control.isEnabled, !textView.hasMarkedText() else { return false }
      }
      func canSelect(_ field: NativeInput, in window: NSWindow) -> Bool {
        !closed && !markedInputs.contains(id) && kinds[id] == 4 && views[id] === field
          && (appearances[id]?.mask ?? 0) & (1 << 31) != 0
          && ownsInput(field, in: window)
          && !field.isHiddenOrHasHiddenAncestor && field.isEnabled && field.isEditable
          && window.firstResponder === textView && field.currentEditor() === textView
          && textView.isEditable && !textView.hasMarkedText()
      }
      guard let field = control as? NativeInput, let window = field.window,
        canSelect(field, in: window) else { return submit(id, modifiers: bits) }

      // Submission can synchronously replace the field, move focus or change the query.
      let original = textView.string
      let wasKey = window.isKeyWindow
      guard submit(id, modifiers: bits) else { return false }
      if canSelect(field, in: window), !wasKey || window.isKeyWindow,
        original.utf16.elementsEqual(textView.string.utf16) {
        textView.setSelectedRange(NSRange(location: 0, length: original.utf16.count))
      }
      return true
    }
    public func controlTextDidBeginEditing(_ notification: Notification) {
      if let field = notification.object as? NSTextField, let id = UInt32(exactly: field.tag),
         views[id] === field { watchMark(id) }
    }
    public func controlTextDidEndEditing(_ notification: Notification) {
      if let field = notification.object as? NSTextField {
        if let id = UInt32(exactly: field.tag), views[id] === field { finishMarked(id) }
        (field as? NativeSearch)?.suggestions?.dismiss()
      }
    }
    public func controlTextDidChange(_ notification: Notification) {
      changed(notification.object as AnyObject)
    }
  }
#else
  extension EidosHost: UITextFieldDelegate {
    public func textFieldDidBeginEditing(_ field: UITextField) {
      if let id = UInt32(exactly: field.tag), views[id] === field { watchMark(id) }
    }
    public func textFieldDidChangeSelection(_ textField: UITextField) {
      (textField.superview as? NativeOTP)?.redraw()
      let id = UInt32(textField.tag)
      if markedInputs.contains(id), !observedInputs.contains(id) {
        DispatchQueue.main.async { [weak self] in self?.finishMarked(id) }
      }
    }
    public func textFieldDidEndEditing(_ textField: UITextField) {
      if let id = UInt32(exactly: textField.tag), views[id] === textField { finishMarked(id) }
    }
    public func textFieldShouldReturn(_ textField: UITextField) -> Bool {
      guard let id = admittedControl(textField), textField.markedTextRange == nil else { return false }
      return submit(id)
    }
  }
#endif
