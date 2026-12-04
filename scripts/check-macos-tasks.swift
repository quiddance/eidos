import AppKit
import ApplicationServices

var child: Process?
func fail(_ message: String) -> Never {
  if let p = child, p.isRunning {
    p.terminate()
    p.waitUntilExit()
  }
  fputs("FAIL: \(message)\n", stderr)
  exit(1)
}
func attr(_ e: AXUIElement, _ name: String) -> CFTypeRef? {
  var value: CFTypeRef?
  return AXUIElementCopyAttributeValue(e, name as CFString, &value) == .success ? value : nil
}
func all(_ e: AXUIElement) -> [AXUIElement] {
  [e] + ((attr(e, kAXChildrenAttribute) as? [AXUIElement] ?? []).filter { (attr($0, kAXRoleAttribute) as? String) != kAXMenuBarRole }.flatMap(all))
}
func wait(_ test: () -> Bool) -> Bool {
  let end = Date().addingTimeInterval(5)
  while Date() < end {
    if test() { return true }
    Thread.sleep(forTimeInterval: 0.03)
  }
  return false
}
guard CommandLine.arguments.count == 2 else { fail("usage: check-macos-tasks executable") }
guard AXIsProcessTrusted() else { fail("macOS Accessibility permission unavailable") }
let p = Process()
p.executableURL = URL(fileURLWithPath: CommandLine.arguments[1])
try p.run()
child = p
defer {
  if p.isRunning {
    p.terminate()
    p.waitUntilExit()
  }
}
let app = AXUIElementCreateApplication(p.processIdentifier)
func role(_ e: AXUIElement) -> String { attr(e, kAXRoleAttribute) as? String ?? "" }
func label(_ e: AXUIElement) -> String {
  (attr(e, kAXDescriptionAttribute) as? String) ?? (attr(e, kAXTitleAttribute) as? String) ?? ""
}
func value(_ e: AXUIElement) -> String { attr(e, kAXValueAttribute) as? String ?? "" }
func fields(_ name: String) -> [AXUIElement] {
  all(app).filter { role($0) == kAXTextFieldRole && label($0) == name }
}
func button(_ name: String) -> AXUIElement {
  guard
    let e = all(app).first(where: {
      role($0) == kAXButtonRole && (attr($0, kAXTitleAttribute) as? String) == name
    })
  else { fail("Missing button \(name)") }
  return e
}
func press(_ e: AXUIElement) {
  guard AXUIElementPerformAction(e, kAXPressAction as CFString) == .success else {
    fail("Native press failed")
  }
}
func edit(_ field: AXUIElement, _ value: String) {
  guard
    AXUIElementSetAttributeValue(field, kAXValueAttribute as CFString, value as CFString)
      == .success
  else { fail("Native edit failed") }
}
func hasText(_ text: String) -> Bool { all(app).contains { value($0) == text } }
guard wait({ fields("Task title").count == 3 }) else {
  fail("Initial task controls: \(all(app).map{[role($0),label($0),value($0)]})")
}
let initial = fields("Task title")
let ids = initial.map { attr($0, kAXIdentifierAttribute) as? String ?? "" }
press(button("Reverse order"))
guard
  wait({
    fields("Task title").map { attr($0, kAXIdentifierAttribute) as? String ?? "" }
      == Array(ids.reversed())
  })
else { fail("Keyed reverse replaced nodes or failed native order") }
edit(fields("New task")[0], "Ship 🦀 release")
press(button("Add task"))
guard wait({ fields("Task title").count == 4 && hasText("4 remaining") }) else {
  fail("Dynamic task creation: \(all(app).map{[role($0),label($0),value($0)]})")
}
guard value(fields("New task")[0]).isEmpty else { fail("Batched draft reset") }
edit(fields("Filter tasks")[0], "🦀")
guard
  wait({ fields("Task title").count == 1 && value(fields("Task title")[0]) == "Ship 🦀 release" })
else { fail("Typed Unicode filter/removal") }
press(button("Delete"))
guard wait({ fields("Task title").isEmpty && hasText("No tasks match your filter.") }) else {
  fail("Delete and conditional empty state")
}
edit(fields("Filter tasks")[0], "")
guard wait({ fields("Task title").count == 3 }) else { fail("Conditional disposal/remount") }
for i in 0..<18 {
  edit(fields("New task")[0], "Scroll task \(i)")
  press(button("Add task"))
}
guard wait({ all(app).contains { role($0) == kAXScrollBarRole } }) else {
  fail("Native scroll bar missing for overflowing dynamic list")
}
print(
  "PASS: AppKit typed add/delete/filter, Unicode, conditional disposal, retained keyed reorder, native scrolling"
)
