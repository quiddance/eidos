import Foundation
#if os(macOS)
  import AppKit
#else
  import UIKit
#endif

@MainActor func checkSpecialized(_ host: EidosHost) async {
  func label(_ view: NativeView) -> String {
    #if os(macOS)
      if let field = view as? NSTextField { return field.stringValue }
      if let button = view as? NSButton { return button.title }
    #else
      if let field = view as? UILabel { return field.text ?? "" }
      if let button = view as? UIButton { return button.currentTitle ?? "" }
    #endif
    return ""
  }
  func name(_ view: NativeView) -> String {
    #if os(macOS)
      return view.accessibilityLabel() ?? ""
    #else
      return view.accessibilityLabel ?? ""
    #endif
  }
  func has(_ text: String) -> Bool { host.views.values.contains { label($0) == text } }
  func button(_ text: String) -> NativeButton? {
    host.views.values.compactMap { $0 as? NativeButton }.first {
      label($0) == text || name($0) == text
    }
  }
  func press(_ button: NativeButton) {
    #if os(macOS)
      _ = button.sendAction(button.action, to: button.target)
    #else
      button.sendActions(for: .touchUpInside)
    #endif
  }
  func require(_ ok: Bool, _ message: String) throws {
    if !ok { throw NSError(domain: "Specialized", code: 1, userInfo: [NSLocalizedDescriptionKey: message]) }
  }
  func wait(_ message: String, _ ready: () -> Bool) async throws {
    for _ in 0..<100 {
      if ready() { return }
      try await Task.sleep(nanoseconds: 20_000_000)
    }
    try require(false, message)
  }
  func checkRange() async throws {
    let pickers = host.views.values.compactMap { $0 as? NativeDatePicker }
    try require(pickers.count == 2, "Expected two date pickers")
    guard let start = pickers.first(where: { name($0) == "Stay Start" }),
          let end = pickers.first(where: { name($0) == "Stay End" })
    else { return try require(false, "Missing date labels") }
    let date = NativePickerModel.calendar.date(from: DateComponents(year: 2028, month: 2, day: 14))!
    #if os(macOS)
      try require(start.maxDate == end.dateValue && end.minDate == start.dateValue, "Initial bounds")
      start.dateValue = date
      start.changed()
      try await wait("End lower bound") { end.minDate == date }
    #else
      try require(start.maximumDate == end.date && end.minimumDate == start.date, "Initial bounds")
      start.setDate(date, animated: false)
      start.changed()
      try await wait("End lower bound") { end.minimumDate == date }
    #endif
  }
  func checkHistory() async throws {
    guard let first = button("Show 1"), let second = button("Show 2")
    else { return try require(false, "Missing collection buttons") }
    let a = first.convert(first.bounds, to: host.root)
    let b = second.convert(second.bounds, to: host.root)
    try require(a.width > 0 && a.maxX < b.minX && a.minY == b.minY, "Collection tracks")
    try require(has("12:01") && has("Event 1") && has("12:02") && has("Event 2"), "Timeline content")
    press(second)
    try await wait("Filter timeline") { !has("12:01") && !has("Event 1") && has("Event 2") }
    press(first)
    try await wait("Replace timeline") { has("Event 1") && !has("Event 2") }
  }
  func checkGrid() async throws {
    guard let sort = button("Size") else { return try require(false, "Missing sort button") }
    press(sort)
    try await wait("Numeric sort") {
      guard let a = button("Name: Alpha"), let b = button("Name: Beta") else { return false }
      return b.convert(b.bounds, to: host.root).minY < a.convert(a.bounds, to: host.root).minY
    }
    guard let cell = button("Name: Beta") else { return try require(false, "Missing Beta") }
    press(cell)
    #if os(macOS)
      typealias Editor = NativeInput
    #else
      typealias Editor = UITextField
    #endif
    func editor() -> Editor? { host.views.values.compactMap { $0 as? Editor }.first }
    try await wait("Missing cell editor") { editor() != nil }
    guard let input = editor() else { return try require(false, "Editor disappeared") }
    #if os(macOS)
      try require(input.stringValue == "Beta", "Initial cell value")
      input.stringValue = "Bravo"
      host.controlTextDidChange(Notification(name: NSControl.textDidChangeNotification, object: input))
      try require(host.control(input, textView: NSTextView(), doCommandBy: #selector(NSResponder.insertNewline(_:))), "Return")
    #else
      try require(input.text == "Beta", "Initial cell value")
      input.text = "Bravo"
      input.sendActions(for: .editingChanged)
      try require(host.textFieldShouldReturn(input), "Return")
    #endif
    try await wait("Commit cell") { editor() == nil && button("Name: Bravo") != nil && button("Name: Alpha") != nil }
  }

  let result: String
  do {
    try await wait("Mount") { has("Event 2") && button("Show 1") != nil }
    let names = host.views.values.compactMap { $0 as? NativeVirtualList }.map(name)
    try require(["Tiles", "History", "Items"].allSatisfy(names.contains), "List labels")
    try await checkRange()
    try await checkHistory()
    try await checkGrid()
    result = "PASS: native specialized"
  } catch {
    let labels = host.views.values.map { "\(name($0)) \(label($0))" }.filter { $0 != " " }
    result = "FAIL: \(error.localizedDescription) \(labels)"
  }
  #if os(macOS)
    print(result)
  #else
    let status = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
    try! result.write(to: status.appendingPathComponent("result"), atomically: true, encoding: .utf8)
  #endif
  exit(result.hasPrefix("PASS") ? 0 : 1)
}
