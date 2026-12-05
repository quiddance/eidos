import Foundation
#if os(macOS)
import AppKit
#else
import UIKit
#endif

// Called by an owned native fixture after its normal host has attached.
@MainActor
func editingNativeCheck(_ host: EidosHost) throws {
  func require(_ condition: @autoclosure () -> Bool, _ message: String) throws {
    if !condition() { throw NSError(domain: "EditingCheck", code: 1, userInfo: [NSLocalizedDescriptionKey: message]) }
  }
  func document(_ revision: UInt64, _ text: String, _ start: UInt32, _ end: UInt32, bold: Bool = false) -> Data {
    var result = Data()
    editingAppend(revision, to: &result); editingAppend(UInt64(0), to: &result)
    editingAppend(UInt32(0), to: &result); editingAppend(start, to: &result); editingAppend(end, to: &result)
    editingAppend(UInt32.max, to: &result); editingAppend(UInt32.max, to: &result)
    editingAppend(UInt32(text.utf8.count), to: &result); editingAppend(UInt32(bold ? 1 : 0), to: &result)
    result.append(contentsOf: text.utf8)
    if bold {
      editingAppend(UInt32(0), to: &result); editingAppend(UInt32(text.utf16.count), to: &result)
      editingAppend(UInt32(1), to: &result); editingAppend(UInt32(0), to: &result)
    }
    return result
  }
  var events: [Data] = []
  let initial = document(1, "A😀B", 1, 3, bold: true)
  let editor = NativeEditor(label: "Native editor qualification", bytes: initial) { events.append($0) }
  host.root.addSubview(editor.view)
  editor.view.frame = CGRect(x: 0, y: 0, width: 240, height: 160)
  defer { editor.close(); editor.view.removeFromSuperview() }
  try require(editor.selection == NSRange(location: 1, length: 2), "UTF-16 emoji selection")
  #if os(macOS)
  host.root.window?.makeFirstResponder(editor.text)
  editor.text.insertText("é", replacementRange: editor.selection)
  #else
  editor.text.becomeFirstResponder()
  editor.text.insertText("é")
  #endif
  editor.changed()
  try require(editor.storage.string == "AéB" && !events.isEmpty, "Native insertion reaches the binary event")
  let edited = NSAttributedString(attributedString: editor.storage)
  editor.update(initial)
  try require(editor.storage.isEqual(to: edited), "Same-generation echo does not restore stale text")
  editor.update(document(2, "AéB", 0, 0, bold: true))
  try require(editor.selection.location == 0, "External selection generation applied")
  #if os(macOS)
  editor.text.setMarkedText("に", selectedRange: NSRange(location: 1, length: 0), replacementRange: NSRange(location: 0, length: 0))
  #else
  editor.text.setMarkedText("に", selectedRange: NSRange(location: 1, length: 0))
  #endif
  editor.changed()
  try require(editor.marked != nil && editor.keyboardState == .composing, "Native marked-text ownership")
  let composing = editor.storage.string
  editor.update(document(2, "stale", 0, 0))
  try require(editor.storage.string == composing && editor.marked != nil, "Echo preserves IME composition")
  editor.update(document(3, "external", 8, 8))
  try require(editor.marked == nil && editor.storage.string == "external", "Explicit replacement ends composition; marked=\(String(describing: editor.marked)), text=\(String(reflecting: editor.storage.string)), revision=\(editor.revision)")
  #if os(macOS)
  try require(!editor.text.hasMarkedText(), "Native composition ownership ends after replacement")
  #endif
  editor.changed()
  guard let replacementEvent = events.last else { throw NSError(domain: "EditingCheck", code: 1, userInfo: [NSLocalizedDescriptionKey: "Replacement snapshot missing"]) }
  try require(replacementEvent.subdata(in: 28..<36) == Data(repeating: 255, count: 8), "Replacement snapshot has no composition")
  try require(!editor.allowsChange(NSRange(location: 0, length: 0), String(repeating: "x", count: 1_048_576)), "Oversized insertion rejected before mutation")
  editor.setEnabled(false)
  try require(!editor.text.isEditable, "Ancestor disable reaches inner editor")
  editor.setEnabled(true)
  var readOnly = document(4, "abcd", 0, 0)
  readOnly.replaceSubrange(16..<20, with: [1, 0, 0, 0])
  readOnly.replaceSubrange(40..<44, with: [3, 0, 0, 0])
  var originalRuns = Data()
  for value in [0, 1, 1, 0, 1, 2, 1, 0, 2, 4, 0, 0] as [UInt32] {
    editingAppend(value, to: &originalRuns)
  }
  readOnly.append(originalRuns)
  editor.update(readOnly)
  events.removeAll()
  #if os(macOS)
  editor.text.setSelectedRange(NSRange(location: 1, length: 2))
  #else
  editor.text.selectedRange = NSRange(location: 1, length: 2)
  #endif
  editor.changed()
  guard let selectionEvent = events.last else { throw NSError(domain: "EditingCheck", code: 1, userInfo: [NSLocalizedDescriptionKey: "Read-only selection event missing"]) }
  var expectedSelectionEvent = readOnly
  expectedSelectionEvent.replaceSubrange(20..<28, with: [1, 0, 0, 0, 3, 0, 0, 0])
  try require(selectionEvent.prefix(8) == expectedSelectionEvent.prefix(8) && selectionEvent.dropFirst(16) == expectedSelectionEvent.dropFirst(16), "Read-only selection retains adjacent identical and explicit default runs exactly")
  try require(editor.storage.string == "abcd", "Read-only snapshot preserves native text")
  editor.update(document(5, "abcd", 0, 0))
  editor.update(document(6, "abcd", 0, 0, bold: true))
  var lockedStyle = document(7, "abcd", 0, 0, bold: true)
  lockedStyle.replaceSubrange(16..<20, with: [1, 0, 0, 0])
  editor.update(lockedStyle)
  let lockedDocument = NSAttributedString(attributedString: editor.storage)
  let lockedEvents = events.count
  try require(editor.text.undoManager?.canUndo == true, "Read-only preserves existing undo history")
  editor.text.undoManager?.undo()
  try require(editor.storage.isEqual(to: lockedDocument) && events.count == lockedEvents, "Read-only refuses style undo before mutation or emission")
  editor.update(document(8, "abcd", 0, 0, bold: true))
  try require(editor.text.isEditable, "Editor resumes editing after read-only undo refusal")
  let beforeClose = events.count; editor.close(); editor.changed()
  try require(events.count == beforeClose, "Disposed editor does not emit")

  var date = Data(); editingAppend(UInt64(1), to: &date)
  for value in [2024,2,29,1601,1,1,9999,12,31] as [UInt32] { editingAppend(value, to: &date) }
  let picker = NativeDatePicker(kind: "date", label: "Date")
  var selectedDate = Data(); picker.emit = { selectedDate = $0 }; picker.update(date); picker.changed()
  try require(selectedDate.count == 20, "Civil date native action")
  for (index, year) in [1601, 9999, 1601].enumerated() {
    var boundedDate = Data(); editingAppend(UInt64(index + 2), to: &boundedDate)
    for _ in 0..<3 {
      for value in [UInt32(year), 1, 1] { editingAppend(value, to: &boundedDate) }
    }
    picker.update(boundedDate)
    let expectedDate = NativePickerModel.calendar.date(from: DateComponents(year: year, month: 1, day: 1))!
    #if os(macOS)
    try require(picker.minDate == expectedDate && picker.maxDate == expectedDate && picker.dateValue == expectedDate, "Disjoint native date bounds and value at year \(year)")
    #else
    try require(picker.minimumDate == expectedDate && picker.maximumDate == expectedDate && picker.date == expectedDate, "Disjoint native date bounds and value at year \(year)")
    #endif
    picker.changed()
    var expectedEvent = Data(); editingAppend(UInt64(index + 2), to: &expectedEvent)
    for value in [UInt32(year), 1, 1] { editingAppend(value, to: &expectedEvent) }
    try require(selectedDate == expectedEvent, "Native civil date endpoint emits exact Gregorian UTC fields")
  }

  var split = Data(); editingAppend(UInt64(1), to: &split)
  editingAppend(UInt32(0), to: &split); editingAppend(UInt32(0), to: &split)
  for value in [0.5,100.0,100.0] { editingAppend(value.bitPattern, to: &split) }
  let divider = NativeSplitDivider(label: "Resize panes"); divider.update(split)
  host.root.addSubview(divider); defer { divider.removeFromSuperview() }
  var positions: [Double] = []; divider.emit = { positions.append(Double(bitPattern: UInt64(littleEndian: $0.withUnsafeBytes { $0.loadUnaligned(fromByteOffset: 8, as: UInt64.self) }))) }
  divider.edit(0.75)
  try require(positions.last == 0.75, "Divider native semantic value")
  divider.editingEnabled(false); divider.edit(0.25)
  try require(positions.count == 1, "Disabled divider rejects input")
  print("PASS Apple editing, pickers and split native checks")
}

@MainActor
func editingCheckCandidate(_ host: EidosHost) async {
  do { try await editingLabCheck(host); exit(0) }
  catch { print("EDITING FAIL: \(error)"); exit(1) }
}

@MainActor
func editingLabCheck(_ host: EidosHost) async throws {
  func label(_ view: NativeView) -> String {
    #if os(macOS)
    if let value = view as? NSTextField { return value.stringValue }
    if let value = view as? NSButton { return value.title }
    #else
    if let value = view as? UILabel { return value.text ?? "" }
    if let value = view as? UIButton { return value.title(for: .normal) ?? "" }
    #endif
    return ""
  }
  func failure(_ message: String) -> NSError {
    NSError(domain: "EditingLab", code: 1, userInfo: [NSLocalizedDescriptionKey: message + " labels=" + host.views.values.map(label).filter { !$0.isEmpty }.joined(separator: " | ")])
  }
  func require(_ condition: Bool, _ message: String) throws { if !condition { throw failure(message) } }
  func wait(_ message: String, _ condition: () -> Bool) async throws {
    for _ in 0..<100 {
      if condition() { return }
      try await Task.sleep(nanoseconds: 20_000_000)
    }
    throw failure(message)
  }
  func has(_ value: String) -> Bool { host.views.values.contains { label($0) == value } }
  func click(_ value: String) throws {
    guard let view = host.views.values.first(where: { label($0) == value }) else { throw failure("Missing button \(value)") }
    #if os(macOS)
    (view as? NSButton)?.performClick(nil)
    #else
    (view as? UIButton)?.sendActions(for: .touchUpInside)
    #endif
  }
  func editors() -> [NativeEditor] {
    host.views.values.compactMap {
      #if os(macOS)
      ($0 as? NativeEditorContainer)?.editorOwner
      #else
      ($0 as? NativeEditorTextView)?.editorOwner
      #endif
    }
  }
  try await wait("Lab mounted") { has("Editor Lab") || has("Picker Lab") || has("Split Lab") }
  if has("Editor Lab") {
    guard let editor = editors().first else { throw failure("No real editor") }
    try click("Select all")
    try await wait("Selection applied") { editor.selection.length == editor.storage.length }
    #if os(macOS)
    host.root.window?.makeFirstResponder(editor.text)
    editor.text.insertText("A😀B\r\nC\rD", replacementRange: editor.selection)
    #else
    editor.text.becomeFirstResponder(); editor.text.insertText("A😀B\r\nC\rD")
    #endif
    editor.changed()
    try await wait("Native text and newline mapping reach Rust") { has("Document text: A😀B\nC\nD") }
    try click("Select all")
    try await wait("UTF-16 normalized selection") { has("Selection: 0..8") }
    try click("Bold")
    try await wait("Formatting reaches native storage") {
      #if os(macOS)
      guard let font = editor.storage.attribute(.font, at: 0, effectiveRange: nil) as? NSFont else { return false }
      return NSFontManager.shared.traits(of: font).contains(.boldFontMask)
      #else
      return (editor.storage.attribute(.font, at: 0, effectiveRange: nil) as? UIFont)?.fontDescriptor.symbolicTraits.contains(.traitBold) == true
      #endif
    }
    try require(editor.text.undoManager?.canUndo == true, "Toolbar style has native undo")
    editor.text.undoManager?.undo()
    try await wait("Undo removes supported bold style") {
      #if os(macOS)
      guard let font = editor.storage.attribute(.font, at: 0, effectiveRange: nil) as? NSFont else { return false }
      return !NSFontManager.shared.traits(of: font).contains(.boldFontMask)
      #else
      return (editor.storage.attribute(.font, at: 0, effectiveRange: nil) as? UIFont)?.fontDescriptor.symbolicTraits.contains(.traitBold) == false
      #endif
    }
    try click("Replace document")
    try await wait("External replacement") { editor.storage.string.hasPrefix("Replaced from Rust.") }
    try require(editor.text.undoManager?.canUndo == false, "Old-document undo cannot target replacement ranges")
    try click("Toggle read only")
    try await wait("Read-only propagation") { !editor.text.isEditable && has("Read only: true") }
    try click("Toggle read only")
    try await wait("Editable again") { editor.text.isEditable }
    try editingNativeCheck(host)
  } else if has("Picker Lab") {
    guard let date = host.views.values.compactMap({ $0 as? NativeDatePicker }).first(where: { $0.kind == "date" }),
      let time = host.views.values.compactMap({ $0 as? NativeDatePicker }).first(where: { $0.kind == "time" }),
      let color = host.views.values.compactMap({ $0 as? NativeColorPicker }).first else { throw failure("Missing native pickers") }
    let selected = NativePickerModel.calendar.date(from: DateComponents(year: 2026, month: 12, day: 12))!
    #if os(macOS)
    date.dateValue = selected
    #else
    date.setDate(selected, animated: false)
    #endif
    date.changed()
    try await wait("Native civil date reaches Rust") { has("Date: 2026-12-12") }
    try click("Working hours")
    try await wait("Reactive time bounds") { time.model?.values[1] == 540 }
    let midnight = NativePickerModel.calendar.date(from: DateComponents(year: 2001, month: 1, day: 1))!
    #if os(macOS)
    time.dateValue = midnight
    #else
    time.setDate(midnight, animated: false)
    #endif
    time.changed()
    try await wait("Time bounds enforced") { has("Time: 09:00") }
    #if os(macOS)
    color.color = NSColor(srgbRed: 1, green: 0, blue: 0, alpha: 0.25); color.changed()
    try require(color.color.alphaComponent == 1, "Native color alpha normalized")
    #else
    color.sendActions(for: .touchUpInside)
    var responder: UIResponder? = host.root
    while responder != nil && !(responder is UIViewController) { responder = responder?.next }
    guard let owner = responder as? UIViewController else { throw failure("Missing picker owner") }
    try await wait("Native color presentation") { owner.presentedViewController is UIColorPickerViewController }
    let controller = owner.presentedViewController as! UIColorPickerViewController
    controller.selectedColor = .red; color.colorPickerViewControllerDidSelectColor(controller)
    #endif
    try await wait("Native color reaches Rust") { has("Color: #FF0000") }
    #if !os(macOS)
    color.colorPickerViewControllerDidFinish(controller)
    try await wait("Native color dismissed") { owner.presentedViewController == nil }
    #endif
  } else {
    guard let divider = host.views.values.compactMap({ $0 as? NativeSplitDivider }).first(where: { $0.model?.axis == 0 }), let parent = divider.superview, let model = divider.model else { throw failure("Missing real split divider") }
    let before = editors()
    let available = Double(parent.bounds.width) - 8 - model.first - model.second
    try require(available > 0, "Split has extra layout extent")
    divider.editOrigin(model.first + available * 0.75)
    try await wait("Native divider reaches Rust") { has("Split: 75 percent") }
    try click("Collapse first")
    try await wait("Collapsed pane disables editor") { before.contains { !$0.text.isEditable } }
    try click("Restore panes")
    try await wait("Restored pane remains mounted") { before.allSatisfy { $0.text.isEditable } }
    try require(before.count == editors().count && before.allSatisfy { old in editors().contains { $0 === old } }, "Pane editors retain identity")
  }
  print("PASS: native editing fixture")
}
