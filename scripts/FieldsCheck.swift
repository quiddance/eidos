import Foundation

#if os(macOS)
  import AppKit
#else
  import UIKit
#endif
@MainActor func checkFields(_ host: EidosHost) async {
  func node(_ kind: UInt32) -> NativeView {
    host.views[host.kinds.first { $0.value == kind }!.key]!
  }
  var failures = [UInt]()
  func check(_ t: Bool, _ l: UInt = #line) { if !t { failures.append(l) } }
  let badge = node(19) as! NativeBadge
  let segments = node(9) as! NativeSegments
  let icon = node(15)
  try? await Task.sleep(nanoseconds: 100_000_000)
  check(badge.bounds.height > 0 && badge.badgeSize.width > 0)
  #if os(macOS)
    let search = node(17) as! NSSearchField
    let number = host.views.values.compactMap { $0 as? NSTextField }.first {
      $0.accessibilityLabel() == "Count"
    }!
    check(node(4).isAccessibilityRequired())
    check(icon.toolTip == "Add a task")
    check(node(4).accessibilityHelp()?.contains("Bad address") == true)
    search.stringValue = "tea"
    host.changed(search)
    number.stringValue = "-4"
    host.changed(number)
    check(segments.segmentCount == 2 && segments.selectedSegment == 0)
    segments.selectedSegment = 1
    _ = segments.sendAction(segments.action, to: segments.target)
  #else
    let search = node(17) as! UISearchTextField
    let numbers = host.views.values.compactMap { $0 as? UITextField }
    let number = numbers.first { $0.accessibilityLabel == "Count" }!
    let unsigned = numbers.first { $0.accessibilityLabel == "Unsigned" }!
    check(unsigned.keyboardType == .numberPad && unsigned.inputAccessoryView is UIToolbar)
    check(icon.interactions.contains { $0 is UIToolTipInteraction })
    check(node(4).accessibilityHint?.contains("Bad address") == true)
    check(number.keyboardType == .numbersAndPunctuation)
    check(search.returnKeyType == .search)
    search.text = "tea"
    search.sendActions(for: .editingChanged)
    number.text = "-4"
    number.sendActions(for: .editingChanged)
    check(segments.numberOfSegments == 2 && segments.selectedSegmentIndex == 0)
    segments.selectedSegmentIndex = 1
    segments.sendActions(for: .valueChanged)
  #endif
  try? await Task.sleep(nanoseconds: 100_000_000)
  #if os(macOS)
    check(badge.stringValue == "-4 tea b")
    let buttons = host.views.values.compactMap { $0 as? NSButton }
    check(search.accessibilityLabel() == "Find")
    buttons.first { $0.title == "Update" }!.performClick(nil)
    check(search.stringValue == "office")
    search.stringValue = ""
    _ = search.sendAction(search.action, to: search.target)
    check(badge.stringValue == "-4  b")
    buttons.first { $0.title == "Empty" }!.performClick(nil)
    check(segments.segmentCount == 0)
  #else
    check(badge.text == "-4 tea b")
    let buttons = host.views.values.compactMap { $0 as? UIButton }
    check(search.accessibilityLabel == "Find")
    buttons.first { $0.currentTitle == "Update" }!.sendActions(for: .touchUpInside)
    check(search.text == "office")
    search.text = ""
    search.sendActions(for: .editingChanged)
    check(badge.text == "-4  b")
    buttons.first { $0.currentTitle == "Empty" }!.sendActions(for: .touchUpInside)
    check(segments.numberOfSegments == 0)
  #endif
  let result = failures.isEmpty ? "PASS: native fields" : "FAIL: \(failures)"
  #if os(macOS)
    print(result)
  #else
    let status = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
    try! result.write(
      to: status.appendingPathComponent("result"), atomically: true, encoding: .utf8)
  #endif
  exit(failures.isEmpty ? 0 : 1)
}
