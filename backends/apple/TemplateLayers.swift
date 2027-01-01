#if os(macOS)
import AppKit
import Combine
import SwiftUI

/// Mirrors decorative templates from one mounted host. Create, update and release on the main thread.
public final class EidosTemplateLayers: ObservableObject {
  struct Item: Identifiable, Equatable {
    let id: UInt32
    let frame: CGRect
    let image: NSImage
    let ink: Ink
    var tint: NSColor? { ink.tint }
    let alpha: CGFloat
    let enabled: Bool
    let appearance: NSAppearance
  }

  // Compare the original color and factor, not a new dynamic provider on every refresh.
  struct Ink: Equatable {
    let source: NSColor?
    let factor: CGFloat
    let usesSwiftUIPrimary: Bool

    init(_ source: NSColor?, leafAlpha: CGFloat, targeted: Bool, usesSwiftUIPrimary: Bool = false) {
      self.source = source
      factor = targeted && source != nil && leafAlpha > 0 && leafAlpha < 1 ? leafAlpha : 1
      self.usesSwiftUIPrimary = usesSwiftUIPrimary && factor != 1
    }

    var tint: NSColor? {
      guard let source, factor != 1 else { return source }
      if usesSwiftUIPrimary { return NSColor(SwiftUI.Color.primary.opacity(Double(factor))) }
      return NSColor(name: nil) { appearance in
        var result = source
        appearance.performAsCurrentDrawingAppearance {
          result = source.withAlphaComponent(source.alphaComponent * factor)
        }
        return result
      }
    }
  }

  static func uniqueTarget(_ identifier: String?, in symbols: [UInt32: String]) -> UInt32? {
    guard let identifier, !identifier.isEmpty else { return nil }
    let matches = symbols.filter { $0.value == identifier }
    return matches.count == 1 ? matches.first?.key : nil
  }

  @Published private(set) var items: [Item] = []
  private(set) var symbols: [UInt32: String] = [:]
  private weak var host: EidosHost?
  private let mirrors = NSMapTable<NSNumber, NSImageView>.strongToWeakObjects()
  private var pending = false

  private let tintID: String?
  private let usesSwiftUIPrimary: Bool

  public init(host: EidosHost, tintOpacityFor automationID: String? = nil,
              usesSwiftUIPrimary: Bool = false) {
    precondition(Thread.isMainThread && !host.closed && host.templateLayers == nil)
    tintID = automationID
    self.usesSwiftUIPrimary = usesSwiftUIPrimary
    self.host = host
    host.templateLayers = self
    schedule()
  }

  deinit { restore() }

  public var tintOpacityCount: Int { items.filter { $0.ink.factor != 1 }.count }
  public var swiftUIPrimaryCount: Int { items.filter { $0.ink.usesSwiftUIPrimary }.count }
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
  private func item(_ host: EidosHost, _ id: UInt32, target: UInt32?) -> Item? {
    guard host.kinds[id] == 16, let view = host.views[id] as? NativeSymbol,
      view.isDecorativeTemplate, let image = view.image, view.isDescendant(of: host.root),
      !view.isHiddenOrHasHiddenAncestor, !view.bounds.isEmpty,
      view.visibleRect.contains(view.bounds) else { return nil }
    let ink = Ink(view.contentTintColor, leafAlpha: view.alphaValue, targeted: id == target,
                  usesSwiftUIPrimary: usesSwiftUIPrimary)
    var alpha: CGFloat = 1
    var current: NSView? = view
    while let ancestor = current, ancestor !== host.root {
      guard !(ancestor is NSScrollView), ancestor.frameRotation == 0,
            ancestor.boundsRotation == 0 else { return nil }
      if ancestor !== view || ink.factor == 1 { alpha *= ancestor.alphaValue }
      current = ancestor.superview
    }
    let frame = view.convert(view.bounds, to: host.root)
    guard frame.size == view.bounds.size, host.root.bounds.contains(frame), alpha > 0 else { return nil }
    return Item(id: id, frame: frame.offsetBy(dx: -host.root.bounds.minX, dy: -host.root.bounds.minY),
                image: image, ink: ink, alpha: alpha,
                enabled: view.isEnabled, appearance: view.effectiveAppearance)
  }

  /// Refresh after attachment or a change to native appearance. Let SwiftUI
  /// finish a layout turn before comparing mountedCount and templateCount.
  public func refresh() {
    precondition(Thread.isMainThread)
    guard let host, !host.closed else { return }
    let identifiers = host.views.compactMapValues {
      ($0 as? NativeSymbol)?.accessibilityIdentifier()
    }
    let changed = symbols != identifiers
    symbols = identifiers
    let target = Self.uniqueTarget(tintID, in: symbols)
    let next = host.root.window == nil ? [] : host.views.keys.sorted().compactMap {
      item(host, $0, target: target)
    }
    let live = Set(next.map(\.id))
    for old in items where !live.contains(old.id) {
      (host.views[old.id] as? NativeSymbol)?.projectsTemplate = false
      mirrors.object(forKey: NSNumber(value: old.id))?.isHidden = true
    }
    if changed || next != items { items = next }
    for entry in next {
      if let mirror = mirrors.object(forKey: NSNumber(value: entry.id)) {
        mount(entry.id, view: mirror)
      }
    }
  }

  func mount(_ id: UInt32, view: NSImageView) {
    guard let host, !host.closed, host.templateLayers === self else {
      view.isHidden = true
      return
    }
    let key = NSNumber(value: id)
    if let old = mirrors.object(forKey: key), old !== view { old.isHidden = true }
    mirrors.setObject(view, forKey: key)
    let active = host.root.window != nil && view.window === host.root.window &&
      items.contains { $0.id == id }
    view.isHidden = !active
    (host.views[id] as? NativeSymbol)?.projectsTemplate = active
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
    host?.templateLayers = nil
    host = nil
    symbols = [:]
    if !items.isEmpty { items = [] }
  }
}
#endif
