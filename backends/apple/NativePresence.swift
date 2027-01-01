#if os(macOS)
  import AppKit
#else
  import UIKit
#endif

// Observe the existing container without introducing a hit-test or focus target.
final class NativePresence: NSObject {
  private weak var host: EidosHost?
  private weak var view: NativeView?
  private var id: UInt32 = 0
  private var inside = false
  private var reported = false
  private var pending = false

  #if os(macOS)
    private var area: NSTrackingArea?
    @objc func mouseEntered(_ event: NSEvent) { update(true) }
    @objc func mouseExited(_ event: NSEvent) { update(false) }
  #else
    private var pointer: UIHoverGestureRecognizer?
    @objc private func hover(_ sender: UIHoverGestureRecognizer) {
      update(sender.state == .began || sender.state == .changed)
    }
  #endif

  func attach(_ host: EidosHost, _ view: NativeView, _ id: UInt32) {
    self.host = host
    self.view = view
    self.id = id
    #if os(macOS)
      let tracking = NSTrackingArea(rect: .zero, options: [
        .inVisibleRect, .activeInKeyWindow, .mouseEnteredAndExited, .enabledDuringMouseDrag
      ], owner: self, userInfo: nil)
      area = tracking
      (view as? FlippedView)?.presence = self
      view.addTrackingArea(tracking)
    #else
      let recognizer = UIHoverGestureRecognizer(target: self, action: #selector(hover(_:)))
      recognizer.cancelsTouchesInView = false
      pointer = recognizer
      view.addGestureRecognizer(recognizer)
    #endif
  }

  func detach() {
    host = nil
    #if os(macOS)
      if let area { view?.removeTrackingArea(area) }
      (view as? FlippedView)?.presence = nil
    #else
      if let pointer { view?.removeGestureRecognizer(pointer) }
    #endif
  }

  func update(_ value: Bool) {
    inside = value
    guard !pending, inside != reported else { return }
    pending = true
    DispatchQueue.main.async { [weak self] in self?.deliver() }
  }

  private func deliver() {
    pending = false
    guard let host, !host.closed, let view, host.views[id] === view else { return }
    if host.applying || host.pumping { update(inside); return }
    inside = inside && host.presenceVisible(id)
    guard inside != reported else { return }
    reported = inside
    if eidos_ui_event(host.app, id, 13, EidosBytes(), inside ? 1 : 0) == 1 { host.flush() }
  }
}

extension EidosHost {
  func presenceVisible(_ id: UInt32) -> Bool {
    guard let view = views[id], view.window != nil else { return false }
    var item: NativeView? = view
    while let current = item {
      if current.isHidden { return false }
      #if os(macOS)
        if current.alphaValue == 0 { return false }
      #else
        if current.alpha == 0 { return false }
      #endif
      item = current.superview
    }
    return true
  }

}
