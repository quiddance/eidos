#if os(macOS) && EIDOS_COMPOSITION_PROBE
import AppKit
import SwiftUI

/// One static comparison, with a fresh host already laid out at its final size.
/// Prepare once in the fixture owner before mounting either representable.
@MainActor
public struct EidosIsolatedInput: View {
  private let host: EidosHost
  private let field: NativeInput
  private let id: UInt32
  private let originalBounds: CGRect
  public let originalFrame: CGRect

  public init?(host: EidosHost, automationID: String) {
    guard !host.closed, host.root.window == nil, !host.root.bounds.isEmpty,
          !automationID.isEmpty else { return nil }
    let matches = host.views.filter { $0.value.accessibilityIdentifier() == automationID }
    guard matches.count == 1, let (id, view) = matches.first, host.kinds[id] == 4,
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
    originalBounds = host.root.bounds
    originalFrame = frame
    // Keep the actual native cell, font, value and delegate. No second editor.
    field.removeFromSuperview()
  }

  /// Reject a capture if SwiftUI changed the field geometry or host identity.
  public var isAligned: Bool {
    guard !host.closed, host.views[id] === field, let window = host.root.window,
          field.window === window, !field.isDescendant(of: host.root),
          !field.isHiddenOrHasHiddenAncestor, host.root.bounds == originalBounds else { return false }
    return field.convert(field.bounds, to: host.root) == originalFrame
  }

  public var body: some View {
    GeometryReader { geometry in
      let x = originalFrame.midX - originalBounds.minX
      InputSurface(field: field)
        .frame(width: originalFrame.width, height: originalFrame.height)
        .position(x: direction == .rightToLeft ? geometry.size.width - x : x,
                  y: originalFrame.midY - originalBounds.minY)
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
