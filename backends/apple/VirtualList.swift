import Foundation

#if os(macOS)
  import AppKit
  final class NativeVirtualList: NSScrollView {
    let rows = FlippedView()
    var logicalOffset: Double = 0
    var extent: Double = 0
    var applyingMetrics = false
    private var wheelScrolling = false
    private var lastPhysical: CGFloat = 0
    private var endObservation: NSObjectProtocol?
    var changed: ((Double, CGFloat, CGFloat) -> Void)?
    var observation: NSObjectProtocol?
    var physicalOffset: CGFloat { contentView.bounds.minY }
    override init(frame: NSRect) {
      super.init(frame: frame)
      documentView = rows
      hasVerticalScroller = true
      // The bounded physical track must not bounce outside the clamped logical range.
      verticalScrollElasticity = .none
      drawsBackground = false
      contentView.postsBoundsChangedNotifications = true
      observation = NotificationCenter.default.addObserver(
        forName: NSView.boundsDidChangeNotification, object: contentView, queue: .main
      ) { [weak self] _ in
        guard let self, !self.applyingMetrics else { return }
        let range = max(0, self.extent - Double(self.contentView.bounds.height))
        let physical = max(0, self.rows.bounds.height - self.contentView.bounds.height)
        let offset = min(max(0, self.physicalOffset), physical)
        if self.wheelScrolling {
          self.logicalOffset = min(
            max(0, self.logicalOffset + Double(offset - self.lastPhysical)), range)
        } else {
          self.logicalOffset = physical > 0 ? Double(offset / physical) * range : 0
        }
        self.lastPhysical = offset
        self.reflectScrolledClipView(self.contentView)
        self.changed?(
          self.logicalOffset, self.contentView.bounds.width, self.contentView.bounds.height)
      }
      endObservation = NotificationCenter.default.addObserver(
        forName: NSScrollView.didEndLiveScrollNotification, object: self, queue: .main
      ) { [weak self] _ in self?.finishWheelScroll() }
    }
    required init?(coder: NSCoder) { fatalError("Unsupported") }
    deinit {
      if let observation { NotificationCenter.default.removeObserver(observation) }
      if let endObservation { NotificationCenter.default.removeObserver(endObservation) }
    }
    private func positionRows(at offset: CGFloat, from old: CGFloat) {
      let previous = applyingMetrics
      applyingMetrics = true
      defer { applyingMetrics = previous }
      let origin = CGPoint(x: 0, y: offset)
      if contentView.bounds.origin != origin {
        contentView.scroll(to: origin)
        reflectScrolledClipView(contentView)
      }
      lastPhysical = min(
        max(0, physicalOffset), max(0, rows.bounds.height - contentView.bounds.height))
      let shift = physicalOffset - old
      if shift != 0 { for row in rows.subviews { row.frame.origin.y += shift } }
    }
    private func finishWheelScroll() {
      guard wheelScrolling else { return }
      wheelScrolling = false
      let range = max(0, extent - Double(contentView.bounds.height))
      let physical = max(0, rows.bounds.height - contentView.bounds.height)
      positionRows(
        at: range > 0 ? CGFloat(logicalOffset / range) * physical : 0, from: physicalOffset)
    }
    override func reflectScrolledClipView(_ clipView: NSClipView) {
      super.reflectScrolledClipView(clipView)
      if wheelScrolling {
        let range = max(0, extent - Double(contentView.bounds.height))
        verticalScroller?.doubleValue = range > 0 ? logicalOffset / range : 0
      }
    }
    override func scrollWheel(with event: NSEvent) {
      guard
        event.hasPreciseScrollingDeltas && (!event.phase.isEmpty || !event.momentumPhase.isEmpty)
      else {
        finishWheelScroll()
        let delta = Double(event.scrollingDeltaY) * (event.hasPreciseScrollingDeltas ? 1 : 20)
        logicalOffset = min(
          max(0, logicalOffset - delta), max(0, extent - Double(contentView.bounds.height)))
        changed?(logicalOffset, contentView.bounds.width, contentView.bounds.height)
        return
      }
      let physical = max(0, rows.bounds.height - contentView.bounds.height)
      let remaining = max(0, extent - Double(contentView.bounds.height) - logicalOffset)
      let margin = contentView.bounds.height
      if !wheelScrolling || physicalOffset < margin && logicalOffset > Double(margin)
        || physicalOffset > physical - margin && remaining > Double(margin)
      {
        wheelScrolling = true
        // Give native momentum local room without scaling its pointwise movement.
        let offset =
          min(CGFloat(logicalOffset), physical / 2)
          + max(0, physical / 2 - CGFloat(remaining))
        positionRows(at: offset, from: physicalOffset)
      }
      super.scrollWheel(with: event)
      if event.phase.contains(.cancelled) { finishWheelScroll() }
    }
    func setMetrics(_ info: EidosVirtual) {
      applyingMetrics = true
      defer { applyingMetrics = false }
      extent = info.extent
      logicalOffset = info.offset
      let old = physicalOffset
      let height = max(contentView.bounds.height, CGFloat(min(extent, 1_000_000)))
      let size = CGSize(width: contentView.bounds.width, height: height)
      if rows.frame.size != size { rows.frame.size = size }
      let range = max(0, extent - Double(contentView.bounds.height))
      let physical = max(0, height - contentView.bounds.height)
      let offset =
        wheelScrolling && logicalOffset > 0 && logicalOffset < range
        ? old
        : range > 0 ? CGFloat(logicalOffset / range) * physical : 0
      positionRows(at: offset, from: old)
      reflectScrolledClipView(contentView)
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
