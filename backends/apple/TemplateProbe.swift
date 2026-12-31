#if os(macOS) && EIDOS_COMPOSITION_PROBE
import AppKit
import Combine

/// Static composition experiment for one mounted host. Use on the UI thread.
public final class EidosTemplateProbe: ObservableObject {
  struct Item: Identifiable, Equatable {
    let id: UInt32
    let frame: CGRect
    let image: NSImage
    let tint: NSColor?
    let alpha: CGFloat
    let enabled: Bool
    let appearance: NSAppearance
  }

  @Published private(set) var items: [Item] = []
  private weak var host: EidosHost?
  private let mirrors = NSMapTable<NSNumber, NSImageView>.strongToWeakObjects()
  private var pending = false

  public init(host: EidosHost) {
    precondition(Thread.isMainThread && !host.closed && host.templateProbe == nil)
    self.host = host
    host.templateProbe = self
    schedule()
  }

  deinit { restore() }

  public var templateCount: Int { items.count }
  public var mountedCount: Int {
    items.filter { (host?.views[$0.id] as? NativeSymbol)?.projectsTemplate == true }.count
  }

  func schedule() {
    guard !pending, host != nil else { return }
    pending = true
    DispatchQueue.main.async { [weak self] in
      self?.pending = false
      self?.refresh()
    }
  }

  // Only project fully visible registered templates. Never move the underlying
  // control, its image or its accessibility peer out of the host hierarchy.
  private func item(_ host: EidosHost, _ id: UInt32) -> Item? {
    guard host.kinds[id] == 16, let view = host.views[id] as? NativeSymbol,
      view.isProbeTemplate, let image = view.image, view.isDescendant(of: host.root),
      !view.isHiddenOrHasHiddenAncestor, !view.bounds.isEmpty,
      view.visibleRect.contains(view.bounds) else { return nil }
    var alpha: CGFloat = 1
    var current: NSView? = view
    while let ancestor = current, ancestor !== host.root {
      guard !(ancestor is NSScrollView), ancestor.frameRotation == 0,
            ancestor.boundsRotation == 0 else { return nil }
      alpha *= ancestor.alphaValue
      current = ancestor.superview
    }
    let frame = view.convert(view.bounds, to: host.root)
    guard frame.size == view.bounds.size, host.root.bounds.contains(frame), alpha > 0 else { return nil }
    return Item(id: id, frame: frame.offsetBy(dx: -host.root.bounds.minX, dy: -host.root.bounds.minY),
                image: image, tint: view.contentTintColor, alpha: alpha,
                enabled: view.isEnabled, appearance: view.effectiveAppearance)
  }

  /// Refresh after attachment or a change to native appearance. Let SwiftUI
  /// finish a layout turn before comparing mountedCount and templateCount.
  public func refresh() {
    precondition(Thread.isMainThread)
    guard let host, !host.closed else { return }
    let next = host.root.window == nil ? [] : host.views.keys.sorted().compactMap { item(host, $0) }
    let live = Set(next.map(\.id))
    for old in items where !live.contains(old.id) {
      (host.views[old.id] as? NativeSymbol)?.projectsTemplate = false
      mirrors.object(forKey: NSNumber(value: old.id))?.isHidden = true
    }
    if next != items { items = next }
    for entry in next {
      if let mirror = mirrors.object(forKey: NSNumber(value: entry.id)) {
        mount(entry.id, view: mirror)
      }
    }
  }

  func mount(_ id: UInt32, view: NSImageView) {
    let key = NSNumber(value: id)
    if let old = mirrors.object(forKey: key), old !== view { old.isHidden = true }
    mirrors.setObject(view, forKey: key)
    let active = host?.root.window != nil && view.window === host?.root.window &&
      items.contains { $0.id == id }
    view.isHidden = !active
    (host?.views[id] as? NativeSymbol)?.projectsTemplate = active
  }

  func unmount(_ id: UInt32, view: NSImageView) {
    let key = NSNumber(value: id)
    guard mirrors.object(forKey: key) === view else { return }
    mirrors.removeObject(forKey: key)
    (host?.views[id] as? NativeSymbol)?.projectsTemplate = false
  }

  private func restore() {
    for item in items {
      (host?.views[item.id] as? NativeSymbol)?.projectsTemplate = false
      mirrors.object(forKey: NSNumber(value: item.id))?.isHidden = true
    }
    mirrors.removeAllObjects()
  }

  public func close() {
    precondition(Thread.isMainThread)
    restore()
    host?.templateProbe = nil
    host = nil
    if !items.isEmpty { items = [] }
  }
}
#endif
