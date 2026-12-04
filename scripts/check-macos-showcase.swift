import AppKit
import ApplicationServices

var launchedProcess: Process?
func fail(_ message: String) -> Never {
  if let process = launchedProcess, process.isRunning {
    process.terminate()
    process.waitUntilExit()
  }
  fputs("FAIL: \(message)\n", stderr)
  exit(1)
}
func attribute(_ element: AXUIElement, _ name: String) -> CFTypeRef? {
  var result: CFTypeRef?
  let status = AXUIElementCopyAttributeValue(element, name as CFString, &result)
  return status == .success ? result : nil
}
func children(_ element: AXUIElement) -> [AXUIElement] {
  attribute(element, kAXChildrenAttribute) as? [AXUIElement] ?? []
}
func find(_ root: AXUIElement, id: String) -> AXUIElement? {
  if attribute(root, kAXIdentifierAttribute) as? String == id { return root }
  for child in children(root) { if let result = find(child, id: id) { return result } }
  return nil
}
func wait(_ condition: () -> Bool) -> Bool {
  let deadline = Date().addingTimeInterval(5)
  while Date() < deadline {
    if condition() { return true }
    Thread.sleep(forTimeInterval: 0.05)
  }
  return false
}
guard CommandLine.arguments.count == 2 else {
  fail("usage: check-macos-showcase /absolute/path/Eidos.app/Eidos")
}
guard AXIsProcessTrusted() else {
  fail("macOS Accessibility permission is unavailable to this process")
}
let executable = URL(fileURLWithPath: CommandLine.arguments[1])
let process = Process()
process.executableURL = executable
try process.run()
launchedProcess = process
defer {
  if process.isRunning {
    process.terminate()
    process.waitUntilExit()
  }
}
let application = AXUIElementCreateApplication(process.processIdentifier)
AXUIElementSetMessagingTimeout(application, 2)
guard wait({ find(application, id: "eidos-5") != nil }) else {
  fail("Showcase accessibility tree not available for child PID \(process.processIdentifier)")
}
func node(_ id: Int) -> AXUIElement {
  guard let element = find(application, id: "eidos-\(id)") else {
    fail("Missing native control \(id)")
  }
  return element
}
func value(_ id: Int) -> String { attribute(node(id), kAXValueAttribute) as? String ?? "" }
func press(_ id: Int) {
  let result = AXUIElementPerformAction(node(id), kAXPressAction as CFString)
  guard result == .success else { fail("AXPress \(id): \(result.rawValue)") }
}
for id in [1, 2, 3, 5, 6, 7, 8, 9] {
  guard let raw = attribute(node(id), kAXSizeAttribute), CFGetTypeID(raw) == AXValueGetTypeID()
  else { fail("Missing size \(id)") }
  var size = CGSize.zero
  AXValueGetValue(unsafeBitCast(raw, to: AXValue.self), .cgSize, &size)
  guard size.width > 0 && size.height > 0 else { fail("Empty native geometry \(id): \(size)") }
}
guard value(7) == "Count: 0", value(3) == "Hello, World!" else { fail("Initial native state") }
press(5)
guard wait({ value(7) == "Count: 1" }) else { fail("Increment did not update native text") }
press(8)
guard wait({ value(9) == "Enabled: false" }) else { fail("Toggle did not update native text") }
press(6)
guard wait({ value(7) == "Count: 0" }) else { fail("Reset did not update native text") }
let input = node(2)
let setResult = AXUIElementSetAttributeValue(
  input, kAXValueAttribute as CFString, "Eidos 🦀" as CFString)
guard setResult == .success else { fail("AX input setter: \(setResult.rawValue)") }
guard wait({ value(3) == "Hello, Eidos 🦀!" }) else {
  fail("AX input value changed without reactive native edit notification")
}
print(
  "PASS: process-scoped AppKit AX controls, geometry, increment, toggle, reset, Unicode input and computed text"
)
