import Foundation
#if os(macOS)
  import AppKit
  final class HostRootView: NSView {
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

