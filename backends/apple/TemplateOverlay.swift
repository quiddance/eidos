#if os(macOS)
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
        let target = EidosTemplateLayers.uniqueTarget(name, in: symbols)
        return { $0 == target }
      case .excluding(let name):
        let target = EidosTemplateLayers.uniqueTarget(name, in: symbols)
        return { $0 != target }
      }
    }
  }

  @ObservedObject private var layers: EidosTemplateLayers
  private let partition: Partition

  public init(layers: EidosTemplateLayers, partition: Partition = .all) {
    self.layers = layers
    self.partition = partition
  }

  private var items: [EidosTemplateLayers.Item] {
    if case .all = partition { return layers.items }
    let includes = partition.membership(in: layers.symbols)
    return layers.items.filter { includes($0.id) }
  }

  public var body: some View {
    GeometryReader { _ in
      ForEach(items) { item in
        TemplateMirror(layers: layers, item: item)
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
  let layers: EidosTemplateLayers
  let item: EidosTemplateLayers.Item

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
    view.bind(layers, id: item.id)
  }

  static func dismantleNSView(_ view: TemplateMirrorView, coordinator: ()) {
    view.unbind()
  }
}

private final class TemplateMirrorView: NSImageView {
  private weak var layers: EidosTemplateLayers?
  private var itemID: UInt32 = 0

  override var acceptsFirstResponder: Bool { false }
  override func hitTest(_ point: NSPoint) -> NSView? { nil }

  func bind(_ owner: EidosTemplateLayers, id: UInt32) {
    guard layers !== owner || itemID != id else { return }
    unbind()
    layers = owner
    itemID = id
    if window != nil { owner.mount(id, view: self) }
  }

  func unbind() {
    layers?.unmount(itemID, view: self)
    isHidden = true
    layers = nil
  }

  override func viewWillMove(toWindow newWindow: NSWindow?) {
    if window != nil { layers?.unmount(itemID, view: self) }
    super.viewWillMove(toWindow: newWindow)
  }

  override func viewDidMoveToWindow() {
    super.viewDidMoveToWindow()
    if window != nil { layers?.mount(itemID, view: self) }
  }
}
#endif
