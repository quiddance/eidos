#if os(macOS)
import AppKit
import SwiftUI

final class IsolatedInputLayout: ObservableObject {
  struct Placement: Equatable {
    let frame: CGRect
    let bounds: CGRect

    static func resolve(_ logical: CGRect, outset: CGFloat, bounds: CGRect) -> Placement? {
      guard logical.size.width >= 0, logical.size.height > 0 else { return nil }
      // Match performLayout: a collapsed editor keeps its logical origin and
      // receives no outset. Check its whole vertical span, including the edges.
      if logical.size.width == 0 {
        guard !bounds.isEmpty, logical.minX >= bounds.minX, logical.minX <= bounds.maxX,
              logical.minY >= bounds.minY, logical.maxY <= bounds.maxY else { return nil }
        return Placement(frame: logical, bounds: bounds)
      }
      let frame = logical.insetBy(dx: -outset, dy: 0)
      guard bounds.contains(frame) else { return nil }
      return Placement(frame: frame, bounds: bounds)
    }
  }

  @Published private(set) var placement: Placement
  private weak var host: EidosHost?
  private weak var parent: NSView?
  weak var field: NativeInput?
  let id: UInt32
  private var pending = false
  private var explicitlyHidden = false

  init(host: EidosHost, id: UInt32, field: NativeInput, frame: CGRect) {
    self.host = host
    self.id = id
    self.field = field
    parent = field.superview
    placement = Placement(frame: frame, bounds: host.root.bounds)
  }

  enum Decision { case wait, cancel, deliver }
  enum InitialFocus: String {
    case idle, armed, waitingForAttachment, waitingForActivation, cancelled, attempting, accepted, refused

    var pending: Bool {
      self == .armed || self == .waitingForAttachment || self == .waitingForActivation
    }

    mutating func evaluate(valid: Bool, attached: Bool, active: Bool) -> Decision {
      if self == .cancelled { self = .idle; return .cancel }
      guard pending else { return .deliver }
      guard valid else { self = .cancelled; return .cancel }
      guard attached else { self = .waitingForAttachment; return .wait }
      guard active else { self = .waitingForActivation; return .wait }
      self = .attempting
      return .deliver
    }
  }

  var initial: InitialFocus = .idle
  private var rootAttached = false
  private var fieldAttached = false

  func attachmentChanged() {
    schedule()
    guard initial.pending, let host, !host.closed else { return }
    let root = host.root.window != nil, input = field?.window != nil
    if (rootAttached && !root) || (fieldAttached && !input) {
      initial = .cancelled
    }
    rootAttached = root
    fieldAttached = input
    host.refreshProjectedFocus()
  }

  func resigned(_ note: Notification) {
    guard initial.pending else { return }
    if note.name == NSWindow.didResignKeyNotification, let window = note.object as? NSWindow,
       window === host?.root.window || window === field?.window {
      initial = .cancelled
    }
    if note.name == NSApplication.didResignActiveNotification {
      initial = .cancelled
    }
  }

  func cancelInitialFocus() {
    if initial.pending || initial == .cancelled {
      initial = .idle
    }
  }

  func initialFocusDecision(enabled: Bool, selectAll _: Bool) -> Decision {
    guard let host, let field else { return .cancel }
    let root = host.root.window
    let same = root != nil && field.window === root
    let peer = root?.firstResponder as? NSTextView
    let valid = enabled && field.isEnabled && !field.isHiddenOrHasHiddenAncestor
      && parent?.isHiddenOrHasHiddenAncestor == false && host.views[id] === field
      && (root == nil || field.window == nil || same)
      && (peer == nil || field.currentEditor() === peer)
      && (root?.firstResponder as? NSTextInputClient)?.hasMarkedText() != true
    let decision = initial.evaluate(valid: valid, attached: same,
                                    active: NSApp.isActive && root?.isKeyWindow == true)
    return decision
  }

  private var ownsEditor: Bool {
    guard let field, let editor = field.currentEditor() else { return false }
    return field.window?.firstResponder === editor
  }

  func didAttemptFocus() {
    if initial == .attempting { initial = ownsEditor ? .accepted : .refused }
  }

  func isInside(_ view: NSView) -> Bool {
    field === view || parent === view || parent?.isDescendant(of: view) == true
  }

  func retire() {
    cancelInitialFocus()
    field?.isHidden = true
    field?.projectedLayout = nil
    host = nil
  }

  func visibilityChanged(_ target: UInt32, visible: Bool) {
    guard let field else { return }
    if target == id { explicitlyHidden = !visible }
    let hidden = explicitlyHidden || parent?.isHiddenOrHasHiddenAncestor != false
    if hidden, let editor = field.currentEditor(), field.window?.firstResponder === editor {
      field.window?.makeFirstResponder(nil)
    }
    field.isHidden = hidden
    schedule()
  }

  func schedule() {
    guard !pending else { return }
    pending = true
    DispatchQueue.main.async { [weak self] in
      guard let self else { return }
      self.pending = false
      if let next = self.expected, next != self.placement { self.placement = next }
    }
  }

  var expected: Placement? {
    guard let host, !host.closed, host.projectedInput === self,
          let field, host.views[id] === field, field.plainInsets != nil,
          let window = host.root.window, field.window === window,
          !field.isDescendant(of: host.root), !field.isHiddenOrHasHiddenAncestor,
          let parent, parent === host.root || parent.isDescendant(of: host.root),
          !parent.isHiddenOrHasHiddenAncestor, let layout = host.frames[id] else { return nil }
    var ancestor: NSView? = parent
    while let view = ancestor, view !== host.root {
      guard view.alphaValue == 1, view.frameRotation == 0,
            view.boundsRotation == 0 else { return nil }
      ancestor = view.superview
    }
    // Rust frames are absolute. The real editor extends beyond its logical content.
    let logical = CGRect(x: CGFloat(layout.x), y: CGFloat(layout.y),
                       width: CGFloat(layout.width), height: CGFloat(layout.height))
    return Placement.resolve(logical, outset: field.editorOutset, bounds: host.root.bounds)
  }
}

/// Mount one retained plain text field beside its host root in the same SwiftUI stack.
/// Prepare once after layout and before either sibling enters a window.
@MainActor
public struct EidosProjectedInput: View {
  private let host: EidosHost
  private let field: NativeInput
  private let id: UInt32
  @ObservedObject private var layout: IsolatedInputLayout
  public let originalFrame: CGRect

  public init?(host: EidosHost, automationID: String, usesControlTextColor: Bool = false) {
    guard !host.closed, host.projectedInput == nil, host.root.window == nil, !host.root.bounds.isEmpty,
          !automationID.isEmpty else { return nil }
    let matches = host.views.filter { $0.value.accessibilityIdentifier() == automationID }
    guard matches.count == 1, let (id, view) = matches.first, host.kinds[id] == 4,
          !usesControlTextColor || (host.appearances[id]?.mask ?? 0) & 2 == 0,
          let field = view as? NativeInput, field.plainInsets != nil,
          field.window == nil, field.currentEditor() == nil,
          field.isDescendant(of: host.root), !field.isHiddenOrHasHiddenAncestor,
          !field.bounds.isEmpty else { return nil }
    var parent = field.superview
    while let view = parent, view !== host.root {
      guard !(view is NSScrollView), view.alphaValue == 1,
            view.frameRotation == 0, view.boundsRotation == 0 else { return nil }
      parent = view.superview
    }
    let frame = field.convert(field.bounds, to: host.root)
    guard frame.size == field.bounds.size, host.root.bounds.contains(frame) else { return nil }
    self.host = host
    self.field = field
    self.id = id
    let layout = IsolatedInputLayout(host: host, id: id, field: field, frame: frame)
    _layout = ObservedObject(wrappedValue: layout)
    host.projectedInput = layout
    originalFrame = frame
    // Keep the actual native cell, font, value and delegate. No second editor.
    field.removeFromSuperview()
    // The captured frame already includes the editor outset. SwiftUI must use it once.
    field.alignsToPhysicalFrame = true
    field.projectedLayout = layout
    if host.pendingFocusTarget == id { layout.initial = .armed }
    if usesControlTextColor {
      field.useControlInk = true
      field.textColor = .controlTextColor
    }
  }

  public var usesControlTextColor: Bool {
    field.useControlInk && !host.closed && host.views[id] === field && (host.appearances[id]?.mask ?? 0) & 2 == 0
      && field.textColor == NSColor.controlTextColor
  }

  /// Live target before SwiftUI settles. Nil for an invalid tracked placement.
  public var expectedFrame: CGRect? { layout.expected?.frame }

  public var currentFrame: CGRect { layout.placement.frame }

  /// UTF-16 selection of the active editor, excluding marked text.
  public var activeSelection: NSRange? {
    guard isAligned, let editor = field.currentEditor() as? NSTextView,
          field.window?.firstResponder === editor, !editor.hasMarkedText() else { return nil }
    return editor.selectedRange()
  }

  /// Queue a fresh placement after changing the external root bounds.
  public func refresh() {
    layout.schedule()
  }

  /// Whether the field matches its current host layout.
  public var isAligned: Bool {
    guard !host.closed, host.views[id] === field, let window = host.root.window,
          field.window === window, !field.isDescendant(of: host.root),
          !field.isHiddenOrHasHiddenAncestor, host.root.bounds == layout.placement.bounds
    else { return false }
    if layout.expected != layout.placement { return false }
    return field.convert(field.bounds, to: host.root) == currentFrame
  }

  public var body: some View {
    GeometryReader { geometry in
      let x = currentFrame.midX - layout.placement.bounds.minX
      InputSurface(field: field)
        .frame(width: currentFrame.width, height: currentFrame.height)
        .position(x: direction == .rightToLeft ? geometry.size.width - x : x,
                  y: currentFrame.midY - layout.placement.bounds.minY)
    }
  }

  @Environment(\.layoutDirection) private var direction
}

private struct InputSurface: NSViewRepresentable {
  let field: NativeInput
  func makeNSView(context: Context) -> NSTextField { field }
  func updateNSView(_ view: NSTextField, context: Context) {}
  func sizeThatFits(_ proposal: ProposedViewSize, nsView: NSTextField, context: Context) -> CGSize? {
    guard let width = proposal.width, let height = proposal.height,
          width.isFinite, height.isFinite else { return nil }
    return CGSize(width: width, height: height)
  }
}
#endif
