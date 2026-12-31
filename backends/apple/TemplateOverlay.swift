#if os(macOS) && EIDOS_COMPOSITION_PROBE
import AppKit
import SwiftUI

@MainActor
public struct EidosTemplateOverlay: View {
  public enum Partition {
    case all, only(String), excluding(String)

    func membership(in symbols: [UInt32: String]) -> (UInt32) -> Bool {
      switch self {
      case .all: return { _ in true }
      case .only(let name):
        let target = EidosTemplateProbe.uniqueTarget(name, in: symbols)
        return { $0 == target }
      case .excluding(let name):
        let target = EidosTemplateProbe.uniqueTarget(name, in: symbols)
        return { $0 != target }
      }
    }
  }

  @ObservedObject private var probe: EidosTemplateProbe
  private let partition: Partition

  public init(probe: EidosTemplateProbe, partition: Partition = .all) {
    self.probe = probe
    self.partition = partition
  }

  private var items: [EidosTemplateProbe.Item] {
    if case .all = partition { return probe.items }
    let includes = partition.membership(in: probe.symbols)
    return probe.items.filter { includes($0.id) }
  }

  public var body: some View {
    GeometryReader { _ in
      ForEach(items) { item in
        TemplateMirror(probe: probe, item: item)
          .frame(width: item.frame.width, height: item.frame.height)
          .position(x: item.frame.midX, y: item.frame.midY)
      }
    }
    // Eidos has already resolved layout direction in these physical coordinates.
    .environment(\.layoutDirection, .leftToRight)
    .allowsHitTesting(false)
    .accessibilityHidden(true)
  }
}

private struct TemplateMirror: NSViewRepresentable {
  let probe: EidosTemplateProbe
  let item: EidosTemplateProbe.Item

  func makeNSView(context: Context) -> TemplateMirrorView {
    let view = TemplateMirrorView()
    view.refusesFirstResponder = true
    view.imageScaling = .scaleProportionallyUpOrDown
    return view
  }

  func updateNSView(_ view: TemplateMirrorView, context: Context) {
    view.appearance = item.appearance
    view.image = item.image
    view.contentTintColor = item.tint
    view.alphaValue = item.alpha
    view.isEnabled = item.enabled
    view.setAccessibilityElement(false)
    view.setAccessibilityChildren([])
    view.cell?.setAccessibilityElement(false)
    view.bind(probe, id: item.id)
  }

  static func dismantleNSView(_ view: TemplateMirrorView, coordinator: ()) {
    view.unbind()
  }
}

private final class TemplateMirrorView: NSImageView {
  private weak var probe: EidosTemplateProbe?
  private var itemID: UInt32 = 0

  override var acceptsFirstResponder: Bool { false }
  override func hitTest(_ point: NSPoint) -> NSView? { nil }

  func bind(_ owner: EidosTemplateProbe, id: UInt32) {
    guard probe !== owner || itemID != id else { return }
    unbind()
    probe = owner
    itemID = id
    if window != nil { owner.mount(id, view: self) }
  }

  func unbind() {
    if window != nil { probe?.unmount(itemID, view: self) }
    probe = nil
  }

  override func viewWillMove(toWindow newWindow: NSWindow?) {
    if window != nil { probe?.unmount(itemID, view: self) }
    super.viewWillMove(toWindow: newWindow)
  }

  override func viewDidMoveToWindow() {
    super.viewDidMoveToWindow()
    if window != nil { probe?.mount(itemID, view: self) }
  }
}
#endif
