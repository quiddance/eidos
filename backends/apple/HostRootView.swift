import Foundation
#if os(macOS)
  import AppKit
  final class HostRootView: NSView {
    var environmentChanged: (() -> Void)?
    var focusWindowChanged: (() -> Void)?
    override var isFlipped: Bool { true }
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
    var environmentChanged: (() -> Void)?
    var focusWindowChanged: (() -> Void)?
    override func traitCollectionDidChange(_ previousTraitCollection: UITraitCollection?) {
      super.traitCollectionDidChange(previousTraitCollection)
      environmentChanged?()
    }
    override func didMoveToWindow() {
      super.didMoveToWindow()
      focusWindowChanged?()
      environmentChanged?()
    }
  }
#endif

