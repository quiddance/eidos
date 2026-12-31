#if os(macOS) && EIDOS_COMPOSITION_PROBE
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
  private let id: UInt32
  private var pending = false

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
  private var waitedForAttachment = false
  private var waitedForActivation = false
  private var cancelled = false
  private var selectionRequested = false

  func attachmentChanged() {
    guard initial.pending, let host, !host.closed else { return }
    let root = host.root.window != nil, input = field?.window != nil
    if (rootAttached && !root) || (fieldAttached && !input) {
      initial = .cancelled
      cancelled = true
    }
    rootAttached = root
    fieldAttached = input
    host.refreshProbeFocus()
  }

  func resigned(_ note: Notification) {
    guard initial.pending else { return }
    if note.name == NSWindow.didResignKeyNotification, let window = note.object as? NSWindow,
       window === host?.root.window || window === field?.window {
      initial = .cancelled
      cancelled = true
    }
    if note.name == NSApplication.didResignActiveNotification {
      initial = .cancelled
      cancelled = true
    }
  }

  func cancelInitialFocus() {
    if initial.pending || initial == .cancelled {
      initial = .idle
      cancelled = true
    }
  }

  func initialFocusDecision(enabled: Bool, selectAll: Bool) -> Decision {
    guard let host, let field else { return .cancel }
    if initial.pending { selectionRequested = selectAll }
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
    if initial == .waitingForAttachment { waitedForAttachment = true }
    if initial == .waitingForActivation { waitedForActivation = true }
    if decision == .cancel { cancelled = true }
    return decision
  }

  private var ownsEditor: Bool {
    guard let field, let editor = field.currentEditor() else { return false }
    return field.window?.firstResponder === editor
  }

  func didAttemptFocus() {
    if initial == .attempting { initial = ownsEditor ? .accepted : .refused }
  }

  var focusDiagnostics: String {
    let window = host?.root.window
    return "initial=\(initial.rawValue) pending=\(host?.probePendingFocus == id) cancelled=\(cancelled)"
      + " waitedAttachment=\(waitedForAttachment) waitedActivation=\(waitedForActivation)"
      + " root=\(window != nil) field=\(field?.window != nil) same=\(window != nil && field?.window === window)"
      + " selectAll=\(selectionRequested) enabled=\(field?.isEnabled == true) hidden=\(field?.isHiddenOrHasHiddenAncestor == true)"
      + " key=\(window?.isKeyWindow == true) active=\(NSApp.isActive) editor=\(ownsEditor)"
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
    guard let host, !host.closed, host.inputProbe === self,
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

/// One comparison with a fresh, already laid out host. Tracking is geometry-only.
/// Prepare once in the fixture owner before mounting either representable.
@MainActor
public struct EidosIsolatedInput: View {
  private let host: EidosHost
  private let field: NativeInput
  private let id: UInt32
  @ObservedObject private var layout: IsolatedInputLayout
  private let tracksLayout: Bool
  public let originalFrame: CGRect

  public init?(host: EidosHost, automationID: String, tracksLayout: Bool = false,
               usesControlTextColor: Bool = false, waitForInitialFocus: Bool = false) {
    guard !waitForInitialFocus || tracksLayout, !host.closed, (!tracksLayout || host.inputProbe == nil), host.root.window == nil, !host.root.bounds.isEmpty,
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
    self.tracksLayout = tracksLayout
    let layout = IsolatedInputLayout(host: host, id: id, field: field, frame: frame)
    _layout = ObservedObject(wrappedValue: layout)
    if tracksLayout { host.inputProbe = layout }
    originalFrame = frame
    // Keep the actual native cell, font, value and delegate. No second editor.
    field.removeFromSuperview()
    // The captured frame already includes the editor outset. SwiftUI must use it once.
    field.alignsToPhysicalFrame = true
    if waitForInitialFocus && host.probePendingFocus == id {
      layout.initial = .armed
      field.focusProbe = layout
    }
    if usesControlTextColor {
      field.probeControlTextColor = true
      field.textColor = .controlTextColor
    }
  }

  public var focusDiagnostics: String { layout.focusDiagnostics }

  public var usesControlTextColor: Bool {
    field.probeControlTextColor && !host.closed && host.views[id] === field && (host.appearances[id]?.mask ?? 0) & 2 == 0
      && field.textColor == NSColor.controlTextColor
  }

  /// Live target before SwiftUI settles. Nil for an invalid tracked placement.
  public var expectedFrame: CGRect? { tracksLayout ? layout.expected?.frame : originalFrame }

  public var currentFrame: CGRect { layout.placement.frame }

  /// UTF-16 selection of the active editor, excluding marked text.
  public var activeSelection: NSRange? {
    guard isAligned, let editor = field.currentEditor() as? NSTextView,
          field.window?.firstResponder === editor, !editor.hasMarkedText() else { return nil }
    return editor.selectedRange()
  }

  /// Queue a fresh placement after the fixture changes the external root bounds.
  public func refresh() {
    if tracksLayout { layout.schedule() }
  }

  /// Reject a capture if SwiftUI changed the field geometry or host identity.
  public var isAligned: Bool {
    guard !host.closed, host.views[id] === field, let window = host.root.window,
          field.window === window, !field.isDescendant(of: host.root),
          !field.isHiddenOrHasHiddenAncestor, host.root.bounds == layout.placement.bounds
    else { return false }
    if tracksLayout && layout.expected != layout.placement { return false }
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
