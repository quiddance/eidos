import Foundation
#if os(macOS)
  import AppKit
#else
  import UIKit
#endif

@MainActor func checkNavigation(_ host: EidosHost) async {
  var failures = [UInt]()
  func check(_ t: Bool, _ l: UInt = #line) { if !t { failures.append(l) } }
  func resize(_ bar: NativeBar, _ width: CGFloat) {
    let height = bar.measure(CGSize(width: width, height: .greatestFiniteMagnitude)).height
    bar.frame = CGRect(x: 0, y: 0, width: width, height: height)
    #if os(macOS)
      bar.layoutSubtreeIfNeeded()
    #else
      bar.layoutIfNeeded()
    #endif
  }
  func press(_ button: BarButton) {
    #if os(macOS)
      _ = button.sendAction(button.action, to: button.target)
    #else
      button.sendActions(for: .touchUpInside)
    #endif
  }
  try? await Task.sleep(nanoseconds: 150_000_000)
  let bars = host.views.values.compactMap { $0 as? NativeBar }
  let tabs = bars.first { $0.tabs }!
  let actions = bars.first { !$0.tabs }!
  let badge = host.views.values.compactMap { $0 as? NativeBadge }.first!
  resize(tabs, 320)
  resize(actions, 320)
  check(tabs.model?.selected == 0)
  #if os(macOS)
    let chooser = tabs.subviews.compactMap { $0 as? NSSegmentedControl }.first!
    let groups = actions.subviews.compactMap { $0 as? NSSegmentedControl }
    check(groups.count == 2)
    let add = groups.first { $0.label(forSegment: 0) == "Add" }!
    chooser.selectedSegment = 1
    _ = chooser.sendAction(chooser.action, to: chooser.target)
    for _ in 0..<2 {
      add.selectedSegment = 0
      _ = add.sendAction(add.action, to: add.target)
    }
  #else
    let chooser = tabs.subviews.compactMap { $0 as? UITabBar }.first!
    func checkTabTitles() {
      guard #available(iOS 26.0, *) else { return }
      chooser.layoutIfNeeded()
      var titles = Set<String>()
      func inspect(_ view: UIView) {
        if let label = view as? UILabel, let title = label.text, ["One", "Two"].contains(title) {
          let rect = label.convert(label.bounds, to: chooser)
          let hits = (0..<Int(chooser.bounds.height)).filter { y in
            guard let hit = chooser.hitTest(CGPoint(x: rect.midX, y: CGFloat(y) + 0.5), with: nil) else { return false }
            return hit !== chooser
          }
          check(hits.count >= 44)
          if let first = hits.first, let last = hits.last {
            check(abs(rect.midY - CGFloat(first + last + 1) / 2) <= 1)
          }
          titles.insert(title)
        }
        for child in view.subviews { inspect(child) }
      }
      inspect(chooser)
      check(titles == ["One", "Two"])
    }
    checkTabTitles()
    let toolbar = actions.subviews.compactMap { $0 as? UIToolbar }.first!
    let two = chooser.items![1]
    let add = toolbar.items!.first { $0.title == "Add" }!
    chooser.delegate?.tabBar?(chooser, didSelect: two)
    for _ in 0..<2 { UIApplication.shared.sendAction(add.action!, to: add.target, from: add, for: nil) }
  #endif
  try? await Task.sleep(nanoseconds: 150_000_000)
  check(tabs.model?.selected == 1)
  resize(tabs, 320)
  #if os(macOS)
    check(chooser.superview === tabs)
    check(chooser.selectedSegment == 1)
    check(badge.stringValue == "b 2")
  #else
    check(chooser.selectedItem === two && badge.text == "b 2")
    checkTabTitles()
  #endif
  resize(actions, 44)
  check(actions.overflow.count == 3)
  #if !os(macOS)
    check(actions.subviews.compactMap { ($0 as? UIButton)?.menu }.first?.children.count == 2)
  #endif
  resize(actions, 320)
  check(actions.overflow.isEmpty)
  let row = host.views.values.compactMap { $0 as? NativeButton }.first { $0.rowSelected == true }!
  #if os(macOS)
    check(row.isAccessibilitySelected() && !row.isBordered)
    check((row.layer?.backgroundColor?.alpha ?? 0) > 0)
  #else
    check(row.accessibilityTraits.contains(.selected))
    check((row.backgroundColor?.cgColor.alpha ?? 0) > 0)
  #endif
  func button(_ title: String) -> NativeButton {
    host.views.values.compactMap { $0 as? NativeButton }.first {
      #if os(macOS)
        return $0.title == title
      #else
        return $0.currentTitle == title
      #endif
    }!
  }
  check(host.navigation.target() == nil)
  let rootPageButton = button("Next 0")
  press(rootPageButton)
  #if os(macOS)
    check(rootPageButton.isHiddenOrHasHiddenAncestor)
  #else
    var pane = rootPageButton.superview
    while pane != nil && pane?.isHidden == false { pane = pane?.superview }
    check(pane?.accessibilityElementsHidden == true)
  #endif
  let back = host.navigation.target()!
  #if !os(macOS)
    back.layoutIfNeeded()
    let bar = back.subviews.compactMap { $0 as? UINavigationBar }.first!
    bar.layoutIfNeeded()
    check(!back.isAccessibilityElement && back.backControl?.accessibilityLabel == "Back")
    check(bar.bounds.width > 200 && bar.bounds.height == 44)
    check(!back.point(inside: CGPoint(x: bar.bounds.maxX - 2, y: bar.bounds.midY), with: nil))
  #endif
  back.isEnabled = false
  check(host.navigation.target() == nil)
  back.isEnabled = true
  back.superview!.isHidden = true
  check(host.navigation.target() == nil)
  back.superview!.isHidden = false
  press(button("Next 1"))
  let nested = host.navigation.target()!
  check(nested !== back)
  #if os(macOS)
    press(nested)
  #else
    nested.backControl!.sendActions(for: .touchUpInside)
  #endif
  check(host.navigation.target() != nil)
  #if os(macOS)
    let event = NSEvent.keyEvent(with: .keyDown, location: .zero, modifierFlags: .command,
      timestamp: 0, windowNumber: host.root.window!.windowNumber, context: nil,
      characters: "[", charactersIgnoringModifiers: "[", isARepeat: false, keyCode: 33)!
    check(host.handleKeyEvent(event))
  #else
    check(host.root.gestureRecognizers?.contains { $0 is UIScreenEdgePanGestureRecognizer } == true)
    press(host.navigation.target()!)
    check(host.root.gestureRecognizers?.contains { $0 is UIScreenEdgePanGestureRecognizer } != true)
  #endif
  check(host.navigation.target() == nil)
  check(rootPageButton === button("Next 0"))
  func visible(_ child: NativeView) -> Bool {
    var node: NativeView? = child
    while let view = node {
      if view.isHidden { return false }
      if view === host.root { return true }
      node = view.superview
    }
    return false
  }
  host.resize(CGSize(width: 360, height: 600))
  let sidebar = button("Open draft")
  let fieldID = host.kinds.first { $0.value == 4 }!.key
  let draft = host.views[fieldID]!
  check(!visible(draft) && visible(sidebar))
  press(sidebar)
  check(visible(draft) && !visible(sidebar))
  #if os(macOS)
    let input = draft as! NSTextField
    input.stringValue = "Unsent"
    NotificationCenter.default.post(name: NSControl.textDidChangeNotification, object: input)
  #else
    let input = draft as! UITextField
    input.text = "Unsent"
    input.sendActions(for: .editingChanged)
  #endif
  host.resize(CGSize(width: 840, height: 600))
  check(visible(draft) && visible(sidebar) && host.navigation.target() == nil)
  check(draft.convert(draft.bounds, to: host.root).minX > sidebar.convert(sidebar.bounds, to: host.root).minX)
  host.resize(CGSize(width: 340, height: 600))
  check(visible(draft) && !visible(sidebar))
  if let back = host.navigation.target() { press(back) } else { check(false) }
  check(!visible(draft) && visible(sidebar))
  press(sidebar)
  check(host.views[fieldID] === draft)
  #if os(macOS)
    check(input.stringValue == "Unsent")
  #else
    check(input.text == "Unsent")
  #endif
  let result = failures.isEmpty ? "PASS: native navigation" : "FAIL: \(failures)"
  #if os(macOS)
    print(result)
  #else
    let status = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
    try! result.write(
      to: status.appendingPathComponent("result"), atomically: true, encoding: .utf8)
  #endif
  exit(failures.isEmpty ? 0 : 1)
}
