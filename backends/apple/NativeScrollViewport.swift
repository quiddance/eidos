#if os(macOS)
import AppKit

// The clip view is authoritative even when AppKit switches scroller styles
// after mounting. Never enter Rust from tile(), including during frame updates.
final class NativeScrollViewport: NSScrollView {
  var viewportChanged: (() -> Void)?
  private var reportedWidth: Float = 0
  private var measuring = false

  private var reservation: Float {
    guard scrollerStyle != .overlay, bounds.width > 0 else { return 0 }
    return Float(max(0, bounds.width - contentView.frame.width))
  }

  override func tile() {
    super.tile()
    if viewportChanged != nil, !measuring, reservation != reportedWidth { viewportChanged?() }
  }

  override var scrollerStyle: NSScroller.Style {
    didSet { if oldValue != scrollerStyle { viewportChanged?() } }
  }

  func changedReservation() -> Float? {
    guard bounds.width > 0 else { return nil }
    measuring = true
    defer { measuring = false }
    layoutSubtreeIfNeeded()
    tile()
    let width = reservation
    guard width.isFinite, width != reportedWidth else { return nil }
    reportedWidth = width
    return width
  }
}

extension EidosHost {
  func trackViewport(_ scroll: NativeScrollViewport, id: UInt32) {
    scroll.viewportChanged = { [weak self, weak scroll] in
      guard let self, !self.closed, let scroll, self.views[id] === scroll else { return }
      self.dirtyViewports.insert(id)
      guard !self.pumping, !self.viewportUpdateScheduled else { return }
      self.viewportUpdateScheduled = true
      DispatchQueue.main.async { [weak self] in
        guard let self else { return }
        self.viewportUpdateScheduled = false
        if !self.closed && !self.dirtyViewports.isEmpty { self.flush() }
      }
    }
  }

  func updateScrollbarWidths() -> Bool {
    guard !dirtyViewports.isEmpty else { return false }
    let ids = dirtyViewports
    dirtyViewports.removeAll()
    var changed = false
    for id in ids {
      guard let scroll = views[id] as? NativeScrollViewport,
            let width = scroll.changedReservation() else { continue }
      check(eidos_ui_set_scrollbar_width(app, id, width))
      changed = true
    }
    return changed
  }
}
#endif
