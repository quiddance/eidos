import Foundation
#if os(macOS)
  import AppKit
  final class HostRootView: NSView {
    weak var projectedField: NativeInput?
    override func hitTest(_ point: NSPoint) -> NSView? {
      let hit = super.hitTest(point)
      // Let the sibling representable receive clicks through structural views.
      guard let field = projectedField, let window, field.window === window,
            hit === self || hit is FlippedView, let parent = field.superview,
            field.hitTest(parent.convert(point, from: superview)) != nil else { return hit }
      return nil
    }
    var preferredHeight: CGFloat?
    override var intrinsicContentSize: CGSize {
      guard let preferredHeight else { return super.intrinsicContentSize }
      return CGSize(width: NSView.noIntrinsicMetric, height: preferredHeight)
    }
    var environmentChanged: (() -> Void)?
    var focusWindowChanged: (() -> Void)?
    var metricsChanged: (() -> Void)?
    weak var transfers:NativeTransfers?
    override var isFlipped: Bool { true }
    override func draggingEntered(_ sender:NSDraggingInfo)->NSDragOperation{transfers?.macOperation(sender) ?? []}
    override func draggingUpdated(_ sender:NSDraggingInfo)->NSDragOperation{transfers?.macOperation(sender) ?? []}
    override func prepareForDragOperation(_ sender:NSDraggingInfo)->Bool{transfers?.macOperation(sender) == .copy}
    override func performDragOperation(_ sender:NSDraggingInfo)->Bool{transfers?.macDrop(sender) ?? false}
    override func viewDidChangeBackingProperties() {
      super.viewDidChangeBackingProperties()
      metricsChanged?()
    }
    override func viewDidChangeEffectiveAppearance() {
      super.viewDidChangeEffectiveAppearance()
      environmentChanged?()
    }
    override func viewDidMoveToWindow() {
      super.viewDidMoveToWindow()
      focusWindowChanged?()
      environmentChanged?()
    }
  }
#else
  import UIKit
  final class HostRootView: UIView {
    var preferredHeight: CGFloat?
    override var intrinsicContentSize: CGSize {
      guard let preferredHeight else { return super.intrinsicContentSize }
      return CGSize(width: UIView.noIntrinsicMetric, height: preferredHeight)
    }
    var environmentChanged: (() -> Void)?
    var focusWindowChanged: (() -> Void)?
    var metricsChanged: (() -> Void)?
    override func tintColorDidChange() {
      super.tintColorDidChange()
      environmentChanged?()
    }
    override func traitCollectionDidChange(_ previousTraitCollection: UITraitCollection?) {
      super.traitCollectionDidChange(previousTraitCollection)
      if traitCollection.preferredContentSizeCategory != previousTraitCollection?.preferredContentSizeCategory
        || traitCollection.displayScale != previousTraitCollection?.displayScale {
        metricsChanged?()
      }
      environmentChanged?()
    }
    override func didMoveToWindow() {
      super.didMoveToWindow()
      focusWindowChanged?()
      environmentChanged?()
    }
  }
#endif

