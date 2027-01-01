#if os(macOS)
import AppKit
typealias BarControl = NSControl
typealias BarButton = NSButton
#else
import UIKit
typealias BarControl = UIControl
typealias BarButton = UIButton
#endif

// The host owns the Taffy slot. Native bars own selection and keyboard traversal.
final class NativeBar: BarControl {
  let tabs: Bool
  private(set) var model: NativeChoiceState?
  private(set) var overflow = [Int]()
  private var widths = [CGFloat]()
  private var lastSize: CGSize?
  var emit: (Data) -> Void = { _ in }
  #if os(macOS)
    private let more = NSButton()
    private var groups = [NSSegmentedControl]()
  #else
    private let more = UIButton(type: .system)
    private let tabBar: UITabBar?
    private let toolbar: UIToolbar?
    // The floating bar includes space below its controls, even when embedded
    // in a pane. Reserve a full row of touch targets above that space.
    private static let tabRowHeight: CGFloat = 44
    private static var tabHeight: CGFloat {
      if #available(iOS 26.0, *) { return tabRowHeight + 21 }
      return 49
    }
    private var tabItems = [Data: UITabBarItem]()
    private var commands = [Data: UIBarButtonItem]()
  #endif

  init(tabs: Bool, label: String) {
    self.tabs = tabs
    #if !os(macOS)
      tabBar = tabs ? UITabBar() : nil
      toolbar = tabs ? nil : UIToolbar()
    #endif
    super.init(frame: .zero)
    #if os(macOS)
      setAccessibilityElement(true)
      setAccessibilityRole(tabs ? .tabGroup : .toolbar)
      setAccessibilityLabel(label)
      more.image = NSImage(systemSymbolName: "ellipsis.circle", accessibilityDescription: "More")
      more.bezelStyle = .toolbar
      more.target = self
      more.action = #selector(showMenu)
    #else
      isAccessibilityElement = false
      let bar: UIView = (tabBar as UIView?) ?? toolbar!
      bar.accessibilityLabel = label
      tabBar?.delegate = self
      if #available(iOS 26.0, *), let tabBar {
        // Our tabs contain titles only. UIKit's stacked layout otherwise
        // positions the title below the empty icon slot. Inline tabs already
        // center the title, so leave their appearance alone.
        let appearance = tabBar.standardAppearance
        let stacked = appearance.stackedLayoutAppearance
        for state in [stacked.normal, stacked.selected, stacked.disabled, stacked.focused] {
          state.titlePositionAdjustment = UIOffset(horizontal: 0, vertical: -5)
        }
        tabBar.standardAppearance = appearance
        tabBar.scrollEdgeAppearance = appearance
      }
      addSubview(bar)
      more.setImage(UIImage(systemName: "ellipsis.circle"), for: .normal)
      more.accessibilityLabel = "More"
      more.showsMenuAsPrimaryAction = true
    #endif
    addSubview(more)
  }
  required init?(coder: NSCoder) { fatalError("init(coder:)") }
  override var isEnabled: Bool {
    didSet {
      more.isEnabled = isEnabled
      #if os(macOS)
        for group in groups { group.isEnabled = isEnabled }
      #else
        for item in tabItems.values { item.isEnabled = isEnabled }
        for item in commands.values { item.isEnabled = isEnabled }
      #endif
    }
  }
  func update(_ bytes: Data) {
    let next = NativeChoiceState(bytes)
    model = next
    lastSize = nil
    widths = next.items.map { item in
      if !tabs && item.1.isEmpty { return 12 }
      #if os(macOS)
        let font = NSFont.systemFont(ofSize: NSFont.systemFontSize)
        return max(36, ceil((item.1 as NSString).size(withAttributes: [.font: font]).width) + 24)
      #else
        let font = UIFont.preferredFont(forTextStyle: tabs ? .caption1 : .body)
        // Reserve the native toolbar item's margins and the spacing between glass groups.
        let padding: CGFloat = tabs ? 30 : 48
        return max(48, ceil((item.1 as NSString).size(withAttributes: [.font: font]).width) + padding)
      #endif
    }
    #if os(macOS)
      needsLayout = true
    #else
      if tabs, let widest = widths.max() { widths = widths.map { _ in widest } }
      setNeedsLayout()
    #endif
  }
  func measure(_ size: CGSize) -> CGSize {
    #if os(macOS)
      let height: CGFloat = 32
    #else
      let height: CGFloat = tabs ? Self.tabHeight : 44
    #endif
    return CGSize(width: min(size.width, max(height, widths.reduce(0,+))), height: height)
  }
  #if os(macOS)
    override func layout() { super.layout(); positionButtons() }
    @objc private func activate(_ group: NSSegmentedControl) {
      guard let model, isEnabled, group.selectedSegment >= 0, groups.contains(group) else { return }
      let index = group.tag(forSegment: group.selectedSegment)
      if !tabs { group.selectedSegment = -1 }
      else { group.selectedSegment = (0..<group.segmentCount).first { group.tag(forSegment: $0) == model.selected } ?? -1 }
      if index != model.selected { emit(model.event(index)) }
    }
    @objc private func showMenu() {
      guard let model else { return }
      let menu = NSMenu()
      for i in overflow {
        if model.items[i].1.isEmpty { menu.addItem(.separator()); continue }
        let item = menu.addItem(withTitle: model.items[i].1, action: #selector(choose), keyEquivalent: "")
        item.target = self
        item.representedObject = model.event(i)
        item.state = model.selected == i ? .on : .off
      }
      menu.popUp(positioning: nil, at: NSPoint(x: 0, y: more.bounds.minY), in: more)
    }
    @objc private func choose(_ sender: NSMenuItem) {
      if isEnabled, let event = sender.representedObject as? Data { emit(event) }
    }
  #else
    override func layoutSubviews() { super.layoutSubviews(); positionButtons() }
    private func refreshMenu(_ model: NativeChoiceState) {
      var groups = [UIMenuElement](), actions = [UIAction]()
      func flush() {
        guard !actions.isEmpty else { return }
        groups.append(UIMenu(options: .displayInline, children: actions))
        actions = []
      }
      for i in overflow {
        let title = model.items[i].1
        if title.isEmpty { flush(); continue }
        let event = model.event(i)
        actions.append(UIAction(title: title, state: model.selected == i ? .on : .off) { [weak self] _ in
          guard let self, self.isEnabled else { return }
          self.emit(event)
        })
      }
      flush()
      more.menu = groups.isEmpty ? nil : UIMenu(children: groups)
    }
  #endif
  private func positionButtons() {
    guard let model, lastSize != bounds.size else { return }
    lastSize = bounds.size
    #if os(macOS)
      let rtl = userInterfaceLayoutDirection == .rightToLeft
      let menuWidth = min(bounds.width, 32)
    #else
      let rtl = effectiveUserInterfaceLayoutDirection == .rightToLeft
      let menuWidth = min(bounds.width, 44)
    #endif
    let fits = widths.reduce(0,+) <= bounds.width
    let space = fits ? bounds.width : bounds.width - menuWidth
    more.isHidden = fits
    more.frame = CGRect(x: rtl ? 0 : space, y: 0, width: menuWidth, height: bounds.height)
    #if !os(macOS)
      let rect = CGRect(x: rtl && !fits ? menuWidth : 0, y: 0, width: space, height: bounds.height)
      if let tabBar {
        let height = min(rect.height, Self.tabHeight)
        let top = (rect.height - height) / 2
        tabBar.frame = CGRect(x: rect.minX, y: top, width: space, height: height)
        if #available(iOS 26.0, *) {
          more.frame.origin.y = top
          more.frame.size.height = min(height, Self.tabRowHeight)
        }
      }
      toolbar?.frame = rect
    #endif
    var remaining = space - (model.selected.map { widths[$0] } ?? 0)
    var visible = [[Int]](), hidden = [Int]()
    var gap: Int?
    var full = false
    for (index, item) in model.items.enumerated() {
      if !tabs && item.1.isEmpty { gap = index; continue }
      let width = widths[index] + (gap != nil && !visible.isEmpty ? 12 : 0)
      let selected = index == model.selected
      if !fits && (selected ? space < 32 : full || width > remaining) {
        full = true
        if let gap, !hidden.isEmpty { hidden.append(gap) }
        hidden.append(index)
      } else {
        if visible.isEmpty || gap != nil { visible.append([]) }
        visible[visible.count - 1].append(index)
        if !selected { remaining -= width }
      }
      gap = nil
    }
    overflow = hidden
    #if os(macOS)
      while groups.count > visible.count { groups.removeLast().removeFromSuperview() }
      var x: CGFloat = 0
      for (slot, indices) in visible.enumerated() {
        if slot == groups.count {
          let group = NSSegmentedControl()
          group.trackingMode = .selectOne
          group.segmentStyle = tabs ? .rounded : .texturedRounded
          group.target = self
          group.action = #selector(activate)
          group.isEnabled = isEnabled
          addSubview(group)
          groups.append(group)
        }
        let group = groups[slot]
        if group.segmentCount != indices.count { group.segmentCount = indices.count }
        for (segment, index) in indices.enumerated() {
          let title = model.items[index].1
          if group.label(forSegment: segment) != title { group.setLabel(title, forSegment: segment) }
          group.setTag(index, forSegment: segment)
        }
        if tabs { group.selectedSegment = indices.firstIndex { $0 == model.selected } ?? -1 }
        let width = min(space - x, indices.reduce(CGFloat.zero) { $0 + widths[$1] })
        let height = min(bounds.height, group.intrinsicContentSize.height)
        group.frame = CGRect(x: rtl ? bounds.width - x - width : x, y: (bounds.height-height)/2, width: width, height: height)
        x += width + 12
      }
    #else
      refreshMenu(model)
      if let tabBar {
        var retained = [Data: UITabBarItem]()
        let items = visible.flatMap { $0 }.map { index -> UITabBarItem in
          let entry = model.items[index], key = Data(entry.0.utf8)
          let item = tabItems[key] ?? UITabBarItem(title: entry.1, image: nil, tag: index)
          item.title = entry.1
          item.tag = index
          item.isEnabled = isEnabled
          retained[key] = item
          return item
        }
        tabItems = retained
        if tabBar.items != items { tabBar.items = items }
        tabBar.selectedItem = items.first { $0.tag == model.selected }
      } else if let toolbar {
        var retained = [Data: UIBarButtonItem]()
        var items = [UIBarButtonItem]()
        for indices in visible {
          if !items.isEmpty {
            let space = UIBarButtonItem(barButtonSystemItem: .fixedSpace, target: nil, action: nil)
            space.width = 12
            items.append(space)
          }
          for index in indices {
            let entry = model.items[index], key = Data(entry.0.utf8)
            let item = commands[key] ?? UIBarButtonItem(title: entry.1, style: .plain, target: self, action: #selector(activate))
            item.title = entry.1
            item.tag = index
            item.isEnabled = isEnabled
            retained[key] = item
            items.append(item)
          }
        }
        commands = retained
        toolbar.items = items
      }
    #endif
  }
  func focusButton() -> Bool {
    guard isEnabled else { return false }
    #if os(macOS)
      if let group = groups.first { return requestNativeFocus(group) }
    #else
      if let bar = tabBar, let item = bar.selectedItem ?? bar.items?.first {
        UIAccessibility.post(notification: .layoutChanged, argument: item)
        return requestNativeFocus(bar)
      }
      if let toolbar, let item = toolbar.items?.first {
        UIAccessibility.post(notification: .layoutChanged, argument: item)
        return requestNativeFocus(toolbar)
      }
    #endif
    return requestNativeFocus(more)
  }
}
#if !os(macOS)
extension NativeBar: UITabBarDelegate {
  func tabBar(_ tabBar: UITabBar, didSelect item: UITabBarItem) {
    guard isEnabled, let model, tabBar.items?.contains(item) == true else { return }
    tabBar.selectedItem = tabBar.items?.first { $0.tag == model.selected }
    if item.tag != model.selected { emit(model.event(item.tag)) }
  }
  @objc private func activate(_ sender: UIBarButtonItem) {
    guard isEnabled, let model, toolbar?.items?.contains(sender) == true else { return }
    emit(model.event(sender.tag))
  }
}
#endif

#if !os(macOS)
extension NativeButton {
  func installBackBar() {
    let bar = UINavigationBar(frame: bounds)
    bar.autoresizingMask = [.flexibleWidth, .flexibleHeight]
    let item = UINavigationItem()
    var config = UIButton.Configuration.plain()
    config.image = UIImage(systemName: "chevron.backward")
    config.imagePadding = 5
    config.title = accessibilityLabel
    config.titleLineBreakMode = .byTruncatingTail
    let back = UIButton(configuration: config)
    back.accessibilityLabel = accessibilityLabel
    back.isEnabled = isEnabled
    back.addTarget(self, action: #selector(activateBack), for: .touchUpInside)
    item.leftBarButtonItem = UIBarButtonItem(customView: back)
    bar.items = [item]
    decoration?.isHidden = true
    isAccessibilityElement = false
    addSubview(bar)
    backControl = back
  }
  @objc private func activateBack() {
    if isEnabled { sendActions(for: .touchUpInside) }
  }
}
#endif

final class NativeNavigation: NSObject {
  private weak var host: EidosHost?
  private var targets = [UInt32]()
  #if !os(macOS)
    private weak var swipe: UIScreenEdgePanGestureRecognizer?
    private weak var started: NativeButton?
  #endif

  func register(_ id: UInt32, _ host: EidosHost) {
    self.host = host
    guard !targets.contains(id) else { return }
    targets.append(id)
    #if !os(macOS)
      if let button = host.views[id] as? NativeButton {
        button.installBackBar()
      }
      if swipe == nil {
        let gesture = UIScreenEdgePanGestureRecognizer(target: self, action: #selector(back))
        gesture.edges = host.root.effectiveUserInterfaceLayoutDirection == .rightToLeft ? .right : .left
        gesture.delegate = self
        host.root.addGestureRecognizer(gesture)
        swipe = gesture
      }
    #endif
  }
  func remove(_ id: UInt32) {
    targets.removeAll { $0 == id }
    #if !os(macOS)
      if targets.isEmpty, let swipe { swipe.view?.removeGestureRecognizer(swipe); self.swipe = nil }
    #endif
  }
  func target() -> NativeButton? {
    guard let host, !host.overlays.hasModal else { return nil }
    var result: NativeButton?
    var deepest = 0
    for id in targets {
      guard let button = host.views[id] as? NativeButton, button.window != nil else { continue }
      var depth = 0, inRoot = false
      var node: NativeView? = button
      while let view = node {
        #if os(macOS)
          if view.isHidden || view.alphaValue == 0 || (view as? NSControl)?.isEnabled == false { break }
        #else
          if view.isHidden || view.alpha == 0 || !view.isUserInteractionEnabled || (view as? UIControl)?.isEnabled == false { break }
        #endif
        depth += 1
        if view === host.root { inRoot = true }
        node = view.superview
      }
      if node == nil && inRoot && depth >= deepest { deepest = depth; result = button }
    }
    return result
  }
  #if os(macOS)
    func handle(_ event: NSEvent) -> Bool {
      guard event.type == .keyDown, !event.isARepeat,
        event.modifierFlags.intersection(.deviceIndependentFlagsMask).subtracting(.capsLock) == .command,
        event.charactersIgnoringModifiers == "[", let button = target(), event.window === button.window
      else { return false }
      button.performClick(nil)
      return true
    }
  #endif
  func show(_ view: NativeView, _ command: EidosCommand) {
    let visible = command.checked != 0
    // Retained visibility uses native hiding only. Preserve the control's own
    // accessibility policy and never play a page transition on reveal.
    let animate = command.index == 1 || command.index == 2
    guard view.isHidden == visible || (visible && animate) else { return }
    #if os(macOS)
      if !visible, let window = view.window, let focus = window.firstResponder as? NSView,
        focus === view || focus.isDescendant(of: view) ||
          ((focus as? NSTextView)?.delegate as? NSControl)?.isDescendant(of: view) == true {
        window.makeFirstResponder(nil)
      }
      view.isHidden = !visible
      guard visible, animate, !NSWorkspace.shared.accessibilityDisplayShouldReduceMotion else { return }
      view.wantsLayer = true
      let layer = view.layer
      let rtl = view.userInterfaceLayoutDirection == .rightToLeft
    #else
      if !visible { view.endEditing(true) }
      view.isHidden = !visible
      if command.index != 3 { view.accessibilityElementsHidden = !visible }
      guard visible, animate, !UIAccessibility.isReduceMotionEnabled else { return }
      let layer: CALayer? = view.layer
      let rtl = view.effectiveUserInterfaceLayoutDirection == .rightToLeft
    #endif
    let transition = CATransition()
    transition.type = .moveIn
    transition.subtype = (command.index == 1) != rtl ? .fromRight : .fromLeft
    transition.duration = 0.22
    transition.timingFunction = CAMediaTimingFunction(name: .easeOut)
    layer?.add(transition, forKey: "eidos.navigation")
  }
}
#if !os(macOS)
extension NativeNavigation: UIGestureRecognizerDelegate {
  func gestureRecognizerShouldBegin(_ gestureRecognizer: UIGestureRecognizer) -> Bool {
    started = target()
    return started != nil
  }
  @objc private func back(_ gesture: UIScreenEdgePanGestureRecognizer) {
    guard gesture.state == .ended, let view = gesture.view, let button = started, target() === button else { return }
    let sign: CGFloat = gesture.edges == .right ? -1 : 1
    let distance = sign * gesture.translation(in: view).x
    let speed = sign * gesture.velocity(in: view).x
    if distance > min(120, view.bounds.width / 3) || (distance > 20 && speed > 500) {
      button.sendActions(for: .touchUpInside)
    }
  }
}
#endif
