#if os(macOS)
import AppKit
#else
import UIKit
#endif

// Clamp to the offsets that contain the target, or, for an oversized target,
// keep the viewport inside it. A visible target never moves the scroll view.
func revealOffset(_ rect: CGRect, top: CGFloat, height: CGFloat, centered: Bool = false) -> CGFloat {
  if centered { return rect.midY - height / 2 }
  let a = rect.minY, b = rect.maxY - height
  return min(max(top, min(a, b)), max(a, b))
}

extension EidosHost {
  func cancelReveals(in subtree: UInt32) {
    guard !pendingReveals.isEmpty else { return }
    pendingReveals = pendingReveals.filter { _, request in
      var current: UInt32? = request.target
      while let id = current {
        if id == subtree { return false }
        current = parents[id].flatMap { UInt32(exactly: $0) }
      }
      return true
    }
  }

  private func revealTarget(_ target: UInt32, in scope: UInt32) -> NativeView? {
    guard kinds[scope] == 6, let scroll = views[scope], let view = views[target],
          view !== scroll, view.isDescendant(of: scroll) else { return nil }
    var native: NativeView? = view
    while let item = native {
      guard !item.isHidden else { return nil }
      native = item.superview
    }
    var current = target
    var nearest: UInt32?
    while true {
      guard views[current]?.isHidden == false, let parent = parents[current] else { return nil }
      guard parent >= 0 else { break }
      current = UInt32(parent)
      if nearest == nil, kinds[current] == 6 || kinds[current] == 7 { nearest = current }
    }
    return nearest == scope ? view : nil
  }

  func applyReveals(ready: Bool) {
    for (scope, request) in pendingReveals {
      guard let view = revealTarget(request.target, in: scope) else {
        pendingReveals.removeValue(forKey: scope)
        continue
      }
      guard ready else { continue }
      pendingReveals.removeValue(forKey: scope)
      guard !view.bounds.isEmpty else { continue }
      #if os(macOS)
        guard let scroll = views[scope] as? NSScrollView else { continue }
        scroll.layoutSubtreeIfNeeded()
        let clip = scroll.contentView
        var bounds = clip.bounds
        guard bounds.height > 0 else { continue }
        bounds.origin.y = revealOffset(view.convert(view.bounds, to: clip),
                                      top: bounds.minY, height: bounds.height, centered: request.centered)
        guard bounds.minY != clip.bounds.minY else { continue }
        let y = clip.constrainBoundsRect(bounds).minY
        guard y != clip.bounds.minY else { continue }
        clip.scroll(to: NSPoint(x: clip.bounds.minX, y: y))
        scroll.reflectScrolledClipView(clip)
      #else
        guard let scroll = views[scope] as? UIScrollView else { continue }
        scroll.layoutIfNeeded()
        let inset = scroll.adjustedContentInset
        let height = scroll.bounds.height - inset.top - inset.bottom
        guard height > 0 else { continue }
        var offset = scroll.contentOffset
        let top = revealOffset(view.convert(view.bounds, to: scroll),
                               top: offset.y + inset.top, height: height, centered: request.centered)
        guard top != offset.y + inset.top else { continue }
        offset.y = max(-inset.top, min(top - inset.top,
          scroll.contentSize.height - scroll.bounds.height + inset.bottom))
        if offset != scroll.contentOffset { scroll.setContentOffset(offset, animated: false) }
      #endif
    }
  }
}
