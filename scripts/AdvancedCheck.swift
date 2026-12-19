import Foundation
#if os(macOS)
  import AppKit
#else
  import UIKit
#endif

@MainActor func checkAdvanced(_ host: EidosHost) async {
  var failures = [UInt]()
  func check(_ t: Bool, _ l: UInt = #line) { if !t { failures.append(l) } }
  func press(_ button: BarButton) {
    #if os(macOS)
      _ = button.sendAction(button.action, to: button.target)
    #else
      button.sendActions(for: .touchUpInside)
    #endif
  }
  func button(_ title: String) -> NativeButton {
    host.views.values.compactMap { $0 as? NativeButton }.first {
      #if os(macOS)
        return $0.title == title
      #else
        return $0.currentTitle == title
      #endif
    }!
  }
  func pause(_ milliseconds: UInt64 = 80) async {
    try? await Task.sleep(nanoseconds: milliseconds * 1_000_000)
  }
  await pause()
  func field() -> NativeSearch {
    host.views.values.compactMap { $0 as? NativeSearch }.first!
  }
  func arrow(_ search: NativeSearch, down: Bool) {
    #if os(macOS)
      guard let editor = search.currentEditor() as? NSTextView else { check(false); return }
      let selector = down ? #selector(NSResponder.moveDown(_:)) : #selector(NSResponder.moveUp(_:))
      check(host.control(search, textView: editor, doCommandBy: selector))
      check(!host.control(search, textView: editor, doCommandBy: #selector(NSResponder.moveLeft(_:))))
    #else
      let commands = search.keyCommands ?? []
      let input = down ? UIKeyCommand.inputDownArrow : UIKeyCommand.inputUpArrow
      guard let command = commands.first(where: { $0.input == input }) else { check(false); return }
      search.navigateResult(command)
    #endif
  }
  func submit(_ search: NativeSearch) {
    #if os(macOS)
      guard let editor = search.currentEditor() as? NSTextView else { check(false); return }
      check(host.control(search, textView: editor, doCommandBy: #selector(NSResponder.insertNewline(_:))))
    #else
      _ = host.textFieldShouldReturn(search)
    #endif
  }
  press(button("City"))
  await pause(220)
  let search = field()
  check(host.overlays.hasModal)
  arrow(search, down: true)
  await pause()
  submit(search)
  await pause(160)
  check(!host.overlays.hasModal)
  let badge = host.views.values.compactMap { $0 as? NativeBadge }.first!
  #if os(macOS)
    check(badge.stringValue == "b")
  #else
    check(badge.text == "b")
  #endif
  press(button("Tags"))
  await pause(160)
  submit(field())
  await pause()
  check(host.overlays.hasModal)
  check(host.overlays.escape())
  await pause(160)
  #if os(macOS)
    press(button("Run"))
  #else
    let editor = host.views.values.compactMap { $0 as? UITextField }.first!
    check(editor.becomeFirstResponder())
    await pause()
    if let command = host.shortcutKeyCommands.first(where: { $0.input == "k" && $0.modifierFlags == [.command] }) {
      check(host.canPerformShortcut(command))
      host.performShortcut(command)
    } else {
      check(false)
      press(button("Run"))
    }
  #endif
  await pause(160)
  check(host.overlays.hasModal)
  submit(field())
  await pause(160)
  check(!host.overlays.hasModal)
  func item(_ label: String) -> NativeButton? {
    host.views.values.compactMap { $0 as? NativeButton }.first {
      #if os(macOS)
        return $0.arrows != nil && $0.accessibilityLabel()?.contains(label) == true
      #else
        return $0.arrows != nil && $0.accessibilityLabel?.contains(label) == true
      #endif
    }
  }
  let listNames = host.views.values.compactMap { view -> String? in
    guard let list = view as? NativeVirtualList else { return nil }
    #if os(macOS)
      return list.accessibilityLabel()
    #else
      return list.accessibilityLabel
    #endif
  }
  check(listNames.contains("Files") && listNames.contains("Items"))
  check(item("Name Alpha, Size 10") != nil)
  press(button("Size"))
  await pause()
  if let alpha = item("Alpha"), let beta = item("Beta") {
    check(beta.convert(beta.bounds, to: host.root).minY < alpha.convert(alpha.bounds, to: host.root).minY)
  } else { check(false) }
  guard let docs = item("Docs") else { fatalError("Missing Docs row") }
  #if os(macOS)
    check(requestNativeFocus(docs))
    check(!docs.isAccessibilityExpanded())
    check(docs.arrows?.send(8) == true)
    await pause()
    check(item("Note") != nil)
    check(item("Docs")?.isAccessibilityExpanded() == true)
    check(docs.arrows?.send(2) == true)
    await pause()
    check(item("Note")?.isAccessibilitySelected() == true)
  #else
    if #available(iOS 18.0, *) { check(docs.accessibilityExpandedStatus == .collapsed) }
  #endif
  let result = failures.isEmpty ? "PASS: native advanced" : "FAIL: \(failures)"
  #if os(macOS)
    print(result)
  #else
    let status = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
    try! result.write(
      to: status.appendingPathComponent("result"), atomically: true, encoding: .utf8)
  #endif
  exit(failures.isEmpty ? 0 : 1)
}
