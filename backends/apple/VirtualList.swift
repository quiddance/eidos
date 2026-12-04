import Foundation

#if os(macOS)
  import AppKit
  final class NativeVirtualList: NSScrollView {
    let rows = FlippedView()
    var logicalOffset: Double = 0
    var extent: Double = 0
    var applyingMetrics = false
    var changed: ((Double, CGFloat, CGFloat) -> Void)?
    var observation: NSObjectProtocol?
    var physicalOffset: CGFloat { contentView.bounds.minY }
    override init(frame: NSRect) {
      super.init(frame: frame)
      documentView = rows
      hasVerticalScroller = true
      drawsBackground = false
      contentView.postsBoundsChangedNotifications = true
      observation = NotificationCenter.default.addObserver(
        forName: NSView.boundsDidChangeNotification, object: contentView, queue: .main
      ) { [weak self] _ in
        guard let self, !self.applyingMetrics else { return }
        let range = max(0, self.extent - Double(self.contentView.bounds.height))
        let physical = max(0, self.rows.bounds.height - self.contentView.bounds.height)
        self.logicalOffset = physical > 0 ? Double(self.physicalOffset / physical) * range : 0
        self.changed?(
          self.logicalOffset, self.contentView.bounds.width, self.contentView.bounds.height)
      }
    }
    required init?(coder: NSCoder) { fatalError("Unsupported") }
    deinit { if let observation { NotificationCenter.default.removeObserver(observation) } }
    override func scrollWheel(with event: NSEvent) {
      let delta = Double(event.scrollingDeltaY) * (event.hasPreciseScrollingDeltas ? 1 : 20)
      logicalOffset = min(
        max(0, logicalOffset - delta), max(0, extent - Double(contentView.bounds.height)))
      changed?(logicalOffset, contentView.bounds.width, contentView.bounds.height)
    }
    func setMetrics(_ info: EidosVirtual) {
      applyingMetrics = true
      defer { applyingMetrics = false }
      extent = info.extent
      logicalOffset = info.offset
      let old = physicalOffset
      let height = max(contentView.bounds.height, CGFloat(min(extent, 1_000_000)))
      rows.frame.size = CGSize(width: contentView.bounds.width, height: height)
      let range = max(0, extent - Double(contentView.bounds.height))
      let offset =
        range > 0 ? CGFloat(logicalOffset / range) * max(0, height - contentView.bounds.height) : 0
      contentView.scroll(to: CGPoint(x: 0, y: offset))
      reflectScrolledClipView(contentView)
      let shift = physicalOffset - old
      if shift != 0 { for row in rows.subviews { row.frame.origin.y += shift } }
    }
  }
#else
  import UIKit
  final class NativeVirtualList: UIScrollView, UIScrollViewDelegate {
    var logicalOffset: Double = 0
    var extent: Double = 0
    var applyingMetrics = false
    var lastPhysical: CGFloat = 0
    private var announceAccessibilityPage = false
    var changed: ((Double, CGFloat, CGFloat) -> Void)?
    var physicalOffset: CGFloat { contentOffset.y }
    override init(frame: CGRect) {
      super.init(frame: frame)
      delegate = self
      alwaysBounceVertical = false
      contentInsetAdjustmentBehavior = .never
      if #available(iOS 17.0, *) { allowsKeyboardScrolling = false }
    }
    required init?(coder: NSCoder) { fatalError("Unsupported") }
    override var canBecomeFirstResponder: Bool { true }
    override var canBecomeFocused: Bool { true }
    private var ownsKeyboardInput: Bool {
      func containsEditor(_ view: UIView) -> Bool {
        if view.isFirstResponder && view is UITextInput { return true }
        return view.subviews.contains { containsEditor($0) }
      }
      return isScrollEnabled && isUserInteractionEnabled
        && (isFirstResponder || isFocused) && !subviews.contains { containsEditor($0) }
    }
    override func canPerformAction(_ action: Selector, withSender sender: Any?) -> Bool {
      if action == #selector(scrollKey(_:)) { return ownsKeyboardInput }
      return super.canPerformAction(action, withSender: sender)
    }
    override var keyCommands: [UIKeyCommand]? {
      guard ownsKeyboardInput else { return nil }
      return [
        UIKeyCommand.inputUpArrow, UIKeyCommand.inputDownArrow,
        UIKeyCommand.inputPageUp, UIKeyCommand.inputPageDown,
        UIKeyCommand.inputHome, UIKeyCommand.inputEnd,
      ].map { input in
        let command = UIKeyCommand(
          input: input, modifierFlags: [], action: #selector(scrollKey(_:)))
        command.wantsPriorityOverSystemBehavior = true
        return command
      }
    }
    @discardableResult private func requestLogicalOffset(_ offset: Double) -> Bool {
      guard isScrollEnabled && isUserInteractionEnabled else { return false }
      let next = min(max(0, offset), max(0, extent - Double(bounds.height)))
      guard next != logicalOffset else { return false }
      logicalOffset = next
      changed?(next, bounds.width, bounds.height)
      return true
    }
    @objc private func scrollKey(_ command: UIKeyCommand) {
      guard ownsKeyboardInput else { return }
      let page = Double(bounds.height)
      switch command.input {
      case UIKeyCommand.inputUpArrow: requestLogicalOffset(logicalOffset - 24)
      case UIKeyCommand.inputDownArrow: requestLogicalOffset(logicalOffset + 24)
      case UIKeyCommand.inputPageUp: requestLogicalOffset(logicalOffset - page)
      case UIKeyCommand.inputPageDown: requestLogicalOffset(logicalOffset + page)
      case UIKeyCommand.inputHome: requestLogicalOffset(0)
      case UIKeyCommand.inputEnd: requestLogicalOffset(extent - page)
      default: break
      }
    }
    override func accessibilityScroll(_ direction: UIAccessibilityScrollDirection) -> Bool {
      let delta: Double
      switch direction {
      case .down, .next: delta = Double(bounds.height)
      case .up, .previous: delta = -Double(bounds.height)
      default: return false
      }
      let previous = announceAccessibilityPage
      announceAccessibilityPage = true
      if requestLogicalOffset(logicalOffset + delta) { return true }
      announceAccessibilityPage = previous
      return false
    }
    func scrollViewDidScroll(_ scrollView: UIScrollView) {
      guard !applyingMetrics else { return }
      let delta = contentOffset.y - lastPhysical
      lastPhysical = contentOffset.y
      // Touch and inertial movement stay in logical points even for million-row lists.
      let range = max(0, extent - Double(bounds.height))
      if panGestureRecognizer.state == .began || panGestureRecognizer.state == .changed
        || isDecelerating
      {
        logicalOffset = min(max(0, logicalOffset + Double(delta)), range)
      } else {
        let physical = max(0, contentSize.height - bounds.height)
        logicalOffset =
          physical > 0 ? min(max(0, Double(contentOffset.y / physical) * range), range) : 0
      }
      changed?(logicalOffset, bounds.width, bounds.height)
    }
    func setMetrics(_ info: EidosVirtual) {
      applyingMetrics = true
      defer { applyingMetrics = false }
      extent = info.extent
      logicalOffset = info.offset
      let old = physicalOffset
      contentSize = CGSize(
        width: bounds.width, height: max(bounds.height, CGFloat(min(extent, 1_000_000))))
      let range = max(0, extent - Double(bounds.height))
      let offset =
        range > 0 ? CGFloat(logicalOffset / range) * max(0, contentSize.height - bounds.height) : 0
      setContentOffset(CGPoint(x: 0, y: offset), animated: false)
      lastPhysical = contentOffset.y
      if announceAccessibilityPage {
        announceAccessibilityPage = false
        DispatchQueue.main.async { [weak self] in
          guard let self, self.window != nil else { return }
          UIAccessibility.post(notification: .pageScrolled, argument: nil)
        }
      }
      let shift = physicalOffset - old
      if shift != 0 {
        for row in subviews where row.accessibilityIdentifier != nil { row.frame.origin.y += shift }
      }
    }
  }
#endif
