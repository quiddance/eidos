import Foundation

func fileDialogsCheck() throws {
  precondition(FileDialogs.nameValid("report.txt", export: true))
  precondition(FileDialogs.nameValid("unix:name", export: false))
  precondition(FileDialogs.nameValid("binary\nname", export: false))
  for name in ["", ".", "..", "../file", "a\\b", "CON.txt", "com¹.bin", "a:", "a.", "a ", "a\0b", "a\nb"] {
    precondition(!FileDialogs.nameValid(name, export: true), "Invalid export name accepted")
  }
  let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
  try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: false)
  defer { try? FileManager.default.removeItem(at: directory) }
  let url = directory.appendingPathComponent("owned.bin")
  let bytes = Data([0, 255, 1, 2, 0])
  try bytes.write(to: url)
  let payload = try FileDialogs.read(url, maximum: bytes.count)
  precondition(payload.suffix(bytes.count) == bytes)
  do { _ = try FileDialogs.read(url, maximum: bytes.count - 1); preconditionFailure("Oversize read succeeded") }
  catch { }
  do { _ = try FileDialogs.read(url, maximum: bytes.count, active: { false }); preconditionFailure("Cancelled read succeeded") }
  catch { }
  var nameLength = UInt32("owned.bin".utf8.count).littleEndian
  var operand = withUnsafeBytes(of: &nameLength) { Data($0) }
  operand.append(contentsOf: "owned.bin".utf8); operand.append(bytes)
  let decoded = FileDialogs.exportOperand(operand)
  precondition(decoded?.0 == "owned.bin" && decoded?.1 == bytes)
  precondition(FileDialogs.exportOperand(Data([255, 255, 255, 255])) == nil)
  print("PASS: native file payloads and bounded reads")
}

#if !os(macOS)
  import UIKit
  @MainActor func fileDialogDismissalCheck(_ host: EidosHost) async throws {
    let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
    try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: false)
    defer { try? FileManager.default.removeItem(at: directory) }
    let file = directory.appendingPathComponent("owned.bin")
    try Data([0, 255, 42]).write(to: file)
    var statuses: [UInt32] = []
    let dialogs = FileDialogs(host: host) { _, status, _ in statuses.append(status) }
    defer { dialogs.close() }
    var maximum: UInt32 = 1024
    dialogs.start(42, 7, withUnsafeBytes(of: &maximum) { Data($0) })
    var picker: UIDocumentPickerViewController?
    for _ in 0..<150 {
      var responder: UIResponder? = host.root
      while let next = responder {
        if let controller = next as? UIViewController {
          picker = controller.presentedViewController as? UIDocumentPickerViewController
          break
        }
        responder = next.next
      }
      if picker != nil { break }
      try await Task.sleep(nanoseconds: 20_000_000)
    }
    guard let picker, let presentation = picker.presentationController else {
      throw NSError(domain: "EidosFileFixture", code: 1,
        userInfo: [NSLocalizedDescriptionKey: "Owned document picker did not present"])
    }
    dialogs.documentPicker(picker, didPickDocumentsAt: [file])
    dialogs.presentationControllerDidDismiss(presentation)
    for _ in 0..<100 {
      if !statuses.isEmpty { break }
      try await Task.sleep(nanoseconds: 20_000_000)
    }
    precondition(statuses == [0], "Picker dismissal cancelled a selected-file read")
    try await Task.sleep(nanoseconds: 200_000_000)
    precondition(statuses == [0], "Picker delivered a duplicate result")
    picker.dismiss(animated: false)
    print("PASS: UIKit picker delegate ordering with injected owned URL; actual Files selection unverified")
    fflush(stdout)
  }
#endif

#if os(macOS)
  import AppKit
#endif
@MainActor func fileWorkbenchCheck(_ host: EidosHost) async throws {
  try fileDialogsCheck()
  func label(_ view: NativeView) -> String {
    #if os(macOS)
      if let text = view as? NSTextField { return text.stringValue }
      if let button = view as? NSButton { return button.title }
    #else
      if let text = view as? UILabel { return text.text ?? "" }
      if let button = view as? UIButton { return button.title(for: .normal) ?? "" }
    #endif
    return ""
  }
  func has(_ value: String) -> Bool { host.views.values.contains { label($0).contains(value) } }
  func click(_ title: String) {
    let control = host.views.values.first { label($0) == title }!
    #if os(macOS)
      (control as! NSButton).performClick(nil)
    #else
      (control as! UIButton).sendActions(for: .touchUpInside)
    #endif
  }
  func edit(_ value: String) {
    #if os(macOS)
      let input = host.views.values.compactMap { $0 as? NSTextField }.first { $0.accessibilityLabel() == "Export filename" }!
      input.stringValue = value
      host.controlTextDidChange(Notification(name: NSControl.textDidChangeNotification, object: input))
    #else
      let input = host.views.values.compactMap { $0 as? UITextField }.first { $0.accessibilityLabel == "Export filename" }!
      input.text = value; input.sendActions(for: .editingChanged)
    #endif
  }
  func capture(_ title: String, _ kind: UInt32) -> (UInt32, Data) {
    // Capture the real Rust request instead of opening a chooser in this no-focus fixture.
    host.pumping = true
    defer { host.pumping = false }
    click(title)
    var batch = EidosCommands()
    host.check(eidos_ui_updates(host.app, &batch))
    var found: (UInt32, Data)?
    if let pointer = batch.data {
      for command in UnsafeBufferPointer(start: pointer, count: batch.len) where command.op == 9 && command.kind == kind {
        precondition(found == nil)
        found = (command.id, data(command.text))
      }
    }
    return found!
  }
  func inject(_ id: UInt32, _ status: UInt32, _ payload: Data) {
    payload.withUnsafeBytes { bytes in
      host.check(eidos_ui_service_result(host.app, id, status,
        EidosBytes(data: bytes.bindMemory(to: UInt8.self).baseAddress, len: bytes.count)))
    }
    host.flush()
  }
  edit("invalid/name")
  click("Export file")
  precondition(has("export requires a portable file basename"), "Invalid export reached native presentation")
  edit("owned.bin")
  let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
  try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: false)
  defer { try? FileManager.default.removeItem(at: directory) }
  let file = directory.appendingPathComponent("owned.bin")
  try Data([0, 255, 42]).write(to: file)
  let request = capture("Open file", 7)
  precondition(request.1 == Data([0, 0, 16, 0]))
  inject(request.0, 0, try FileDialogs.read(file, maximum: 1024 * 1024))
  precondition(has("Opened 3 bytes.") && has("owned.bin: 3 bytes") && has("00 ff 2a"))
  let export = capture("Export file", 8)
  let decoded = FileDialogs.exportOperand(export.1)
  precondition(decoded?.0 == "owned.bin" && decoded?.1 == Data([0, 255, 42]))
  inject(export.0, 2, Data())
  precondition(has("Cancelled"))
  _ = capture("Open file", 7)
  precondition(host.close() == nil)
  // The native host is closed; no late result is sent into its destroyed Rust pointer.
  print("PASS: File Workbench real Rust UI callbacks; injected native results; owned native I/O. Picker selection unverified.")
  fflush(stdout)
}
