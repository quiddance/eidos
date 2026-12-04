import AppKit
import ApplicationServices

// This driver observes and operates only the browser process it launches.
func attribute(_ element: AXUIElement, _ name: String) -> CFTypeRef? {
    var value: CFTypeRef?
    return AXUIElementCopyAttributeValue(element, name as CFString, &value) == .success ? value : nil
}
func role(_ element: AXUIElement) -> String { attribute(element, kAXRoleAttribute) as? String ?? "" }
func label(_ element: AXUIElement) -> String {
    (attribute(element, kAXDescriptionAttribute) as? String) ?? (attribute(element, kAXTitleAttribute) as? String) ?? ""
}
func value(_ element: AXUIElement) -> String { attribute(element, kAXValueAttribute) as? String ?? "" }
func descendants(_ element: AXUIElement, depth: Int = 0) -> [AXUIElement] {
    guard depth < 40 else { return [] }
    return [element] + (attribute(element, kAXChildrenAttribute) as? [AXUIElement] ?? [])
        .filter { role($0) != kAXMenuBarRole }.flatMap { descendants($0, depth: depth + 1) }
}
func wait(_ seconds: Double = 10, _ test: () -> Bool) -> Bool {
    let deadline = Date().addingTimeInterval(seconds)
    while Date() < deadline {
        if test() { return true }
        Thread.sleep(forTimeInterval: 0.04)
    }
    return false
}
func geometry<T>(_ element: AXUIElement, _ name: String, _ type: AXValueType, _ initial: T) -> T? {
    guard let raw = attribute(element, name), CFGetTypeID(raw) == AXValueGetTypeID() else { return nil }
    var result = initial
    let success = withUnsafeMutableBytes(of: &result) { AXValueGetValue(unsafeBitCast(raw, to: AXValue.self), type, $0.baseAddress!) }
    return success ? result : nil
}
struct Failure: Error { let message: String }
func check(_ success: Bool, _ message: String) throws { if !success { throw Failure(message: message) } }
func set(_ element: AXUIElement, _ name: String, _ value: CFTypeRef) throws {
    try check(AXUIElementSetAttributeValue(element, name as CFString, value) == .success, "Set \(name)")
}
func press(_ element: AXUIElement) throws {
    try check(AXUIElementPerformAction(element, kAXPressAction as CFString) == .success, "Press \(label(element))")
}
func key(_ pid: pid_t, code: CGKeyCode, flags: CGEventFlags = [], text: String? = nil) {
    for down in [true, false] {
        let event = CGEvent(keyboardEventSource: nil, virtualKey: code, keyDown: down)!
        event.flags = flags
        if let text {
            let units = Array(text.utf16)
            event.keyboardSetUnicodeString(stringLength: units.count, unicodeString: units)
        }
        event.postToPid(pid)
    }
}

@main enum SmokeTests {
    static func main() throws {
        if CommandLine.arguments.count == 3, CommandLine.arguments[1] == "--quit", let pid = Int32(CommandLine.arguments[2]) {
            key(pid, code: 12, flags: .maskCommand)
            try check(wait(25) { NSRunningApplication(processIdentifier: pid)?.isTerminated != false }, "Owned app did not quit")
            print("Owned app retired")
            return
        }
        if CommandLine.arguments.count == 4, CommandLine.arguments[1] == "--inspect", let pid = Int32(CommandLine.arguments[2]) {
            let app = AXUIElementCreateApplication(pid)
            _ = wait(3) { descendants(app).contains { role($0) == "AXWebArea" } }
            let rows = descendants(app).map { element -> [String: Any] in
                let point = geometry(element, kAXPositionAttribute, .cgPoint, CGPoint.zero) ?? .zero
                let size = geometry(element, kAXSizeAttribute, .cgSize, CGSize.zero) ?? .zero
                return ["role": role(element), "label": label(element), "value": value(element), "position": [point.x, point.y], "size": [size.width, size.height]]
            }
            let windows = CGWindowListCopyWindowInfo([.optionOnScreenOnly, .excludeDesktopElements], kCGNullWindowID) as? [[String: Any]] ?? []
            let owned = windows.filter { ($0[kCGWindowOwnerPID as String] as? Int32) == pid }
            let result: [String: Any] = ["elements": rows, "windows": owned]
            try JSONSerialization.data(withJSONObject: result, options: [.prettyPrinted, .sortedKeys]).write(to: URL(fileURLWithPath: CommandLine.arguments[3]))
            print("Captured per-app accessibility and window metadata")
            return
        }
        guard CommandLine.arguments.count == 4 else {
            throw Failure(message: "usage: smoke EidosLauncher result.json slow-url")
        }
        try check(AXIsProcessTrusted(), "macOS Accessibility permission unavailable")
        let executable = URL(fileURLWithPath: CommandLine.arguments[1])
        let output = URL(fileURLWithPath: CommandLine.arguments[2])
        let slowURL = CommandLine.arguments[3]
        var evidence: [String: Any] = [:]
        var active: Process?
        func save() throws {
            try JSONSerialization.data(withJSONObject: evidence, options: [.prettyPrinted, .sortedKeys]).write(to: output)
        }
        do {
            for launch in 1...2 {
                let process = Process()
                process.executableURL = executable
                var environment = ProcessInfo.processInfo.environment
                environment.removeValue(forKey: "EIDOS_BROWSER_HOME")
                process.environment = environment
                let log = output.deletingLastPathComponent().appendingPathComponent("smoke-engine-\(launch).log")
                _ = FileManager.default.createFile(atPath: log.path, contents: nil)
                let handle = try FileHandle(forWritingTo: log)
                process.standardOutput = handle
                process.standardError = handle
                try process.run()
                active = process
                let app = AXUIElementCreateApplication(process.processIdentifier)
                func elements() -> [AXUIElement] { descendants(app) }
                func text(_ string: String) -> Bool { elements().contains { value($0) == string } }
                func find(_ requiredRole: String, _ name: String) throws -> AXUIElement {
                    guard let element = elements().first(where: { role($0) == requiredRole && (label($0) == name || (attribute($0, kAXTitleAttribute) as? String) == name) }) else {
                        throw Failure(message: "Missing \(requiredRole): \(name)")
                    }
                    return element
                }
                func button(_ name: String) throws -> AXUIElement { try find(kAXButtonRole, name) }
                func field(_ name: String) throws -> AXUIElement { try find(kAXTextFieldRole, name) }
                func webArea() -> AXUIElement? { elements().first { role($0) == "AXWebArea" } }
                func viewport() -> AXUIElement? { elements().first { role($0) == kAXGroupRole && label($0) == "Browser page" } }
                @discardableResult func navigate(_ url: String, waitUntilReady: Bool = true) throws -> String {
                    var components = URLComponents(string: url)!
                    components.queryItems = (components.queryItems ?? []) + [URLQueryItem(name: "eidos_smoke", value: UUID().uuidString)]
                    let destination = components.url!.absoluteString
                    try set(field("Address"), kAXValueAttribute, destination as CFString)
                    try press(button("Go"))
                    if waitUntilReady { try check(wait { text("Ready: " + destination) }, "Unique navigation committed: " + destination) }
                    return destination
                }
                try check(wait { text("Eidos Chromium One") && webArea() != nil }, "Initial Chromium page on launch \(launch)")
                evidence["launch_\(launch)_pid"] = process.processIdentifier
                if launch == 1 {
                    let windows = CGWindowListCopyWindowInfo([.optionOnScreenOnly, .excludeDesktopElements], kCGNullWindowID) as? [[String: Any]] ?? []
                    if let number = windows.first(where: { ($0[kCGWindowOwnerPID as String] as? Int32) == process.processIdentifier && ($0[kCGWindowLayer as String] as? Int) == 0 })?[kCGWindowNumber as String] as? Int {
                        let capture = Process()
                        capture.executableURL = URL(fileURLWithPath: "/usr/sbin/screencapture")
                        let path = output.deletingLastPathComponent().appendingPathComponent("browser-window.png").path
                        capture.arguments = ["-x", "-l", String(number), path]
                        try capture.run()
                        if !wait(5, { !capture.isRunning }) { capture.terminate() }
                        capture.waitUntilExit()
                        evidence["window_capture_exit"] = Int(capture.terminationStatus)
                        evidence["window_id"] = number
                    }
                }
                if launch == 1 {
                    let firstURL = value(try field("Address"))
                    func step(_ name: String, _ body: () throws -> Void) {
                        NSRunningApplication(processIdentifier: process.processIdentifier)?.activate(options: [])
                        var previous = ""
                        var stableSince = Date()
                        let stable = wait(3) {
                            guard let window = (attribute(app, kAXWindowsAttribute) as? [AXUIElement])?.first else { return false }
                            let point = geometry(window, kAXPositionAttribute, .cgPoint, CGPoint.zero) ?? .zero
                            let size = geometry(window, kAXSizeAttribute, .cgSize, CGSize.zero) ?? .zero
                            let next = "\(point)-\(size)"
                            if next != previous { previous = next; stableSince = Date() }
                            return NSRunningApplication(processIdentifier: process.processIdentifier)?.isActive == true && Date().timeIntervalSince(stableSince) >= 0.3
                        }
                        evidence[name + "_window_stable"] = stable
                        do { try check(stable, "Window geometry did not settle"); try body(); evidence[name] = true }
                        catch { evidence[name] = false; evidence[name + "_error"] = String(describing: error) }
                        evidence[name + "_state"] = elements().filter { role($0) == kAXTextFieldRole || role($0) == kAXStaticTextRole }.map { ["label": label($0), "value": value($0)] }
                        try? save()
                    }
                    step("renderer_keyboard_input") {
                    let input = try field("Chromium input")
                    try set(input, kAXFocusedAttribute, kCFBooleanTrue)
                    key(process.processIdentifier, code: 0, text: "Eidos typed")
                    try check(wait { value(input) == "Eidos typed" }, "Native renderer keyboard input")
                    }
                    step("renderer_scroll") {
                    let input = try field("Chromium input")
                    guard let web = viewport(), let start = geometry(input, kAXPositionAttribute, .cgPoint, CGPoint.zero),
                          let origin = geometry(web, kAXPositionAttribute, .cgPoint, CGPoint.zero),
                          let size = geometry(web, kAXSizeAttribute, .cgSize, CGSize.zero) else {
                        throw Failure(message: "Missing renderer geometry")
                    }
                    func scroll(_ delta: Int32) {
                        let event = CGEvent(scrollWheelEvent2Source: nil, units: .pixel, wheelCount: 1, wheel1: delta, wheel2: 0, wheel3: 0)!
                        let currentOrigin = geometry(web, kAXPositionAttribute, .cgPoint, CGPoint.zero) ?? origin
                        let currentSize = geometry(web, kAXSizeAttribute, .cgSize, CGSize.zero) ?? size
                        var target = CGRect(origin: currentOrigin, size: currentSize)
                        if let window = (attribute(app, kAXWindowsAttribute) as? [AXUIElement])?.first,
                           let position = geometry(window, kAXPositionAttribute, .cgPoint, CGPoint.zero),
                           let size = geometry(window, kAXSizeAttribute, .cgSize, CGSize.zero) { target = target.intersection(CGRect(origin: position, size: size)) }
                        event.location = CGPoint(x: target.midX, y: target.midY)
                        event.flags = []
                        let windows = CGWindowListCopyWindowInfo([.optionOnScreenOnly, .excludeDesktopElements], kCGNullWindowID) as? [[String: Any]] ?? []
                        if let number = windows.first(where: { ($0[kCGWindowOwnerPID as String] as? Int32) == process.processIdentifier && ($0[kCGWindowLayer as String] as? Int) == 0 })?[kCGWindowNumber as String] as? Int64 {
                            event.setIntegerValueField(.mouseEventWindowUnderMousePointer, value: number)
                            event.setIntegerValueField(.mouseEventWindowUnderMousePointerThatCanHandleThisEvent, value: number)
                        }
                        event.postToPid(process.processIdentifier)
                    }
                    scroll(-700)
                    let scrolled = wait(3) {
                        guard let inputPoint = geometry(input, kAXPositionAttribute, .cgPoint, CGPoint.zero), let webPoint = geometry(web, kAXPositionAttribute, .cgPoint, CGPoint.zero) else { return false }
                        return inputPoint.y - webPoint.y < start.y - origin.y - 100
                    }
                    evidence["scroll_input_before"] = [start.x, start.y]
                    if let after = geometry(input, kAXPositionAttribute, .cgPoint, CGPoint.zero) { evidence["scroll_input_after"] = [after.x, after.y] }
                    evidence["scrollbars"] = descendants(web).filter { role($0) == kAXScrollBarRole }.map { ["label": label($0), "value": String(describing: attribute($0, kAXValueAttribute))] }
                    scroll(700)
                    _ = wait(3) { abs((geometry(input, kAXPositionAttribute, .cgPoint, CGPoint.zero)?.y ?? 0) - start.y) < 5 }
                    evidence["renderer_wheel_scroll"] = scrolled
                    guard let bottom = elements().first(where: { value($0).hasPrefix("Bottom marker.") }) else { throw Failure(message: "Missing scroll destination") }
                    try check(AXUIElementPerformAction(bottom, "AXScrollToVisible" as CFString) == .success, "Accessible scroll action")
                    func inputIsScrolled() -> Bool {
                        guard let point = geometry(input, kAXPositionAttribute, .cgPoint, CGPoint.zero), let viewportPoint = geometry(web, kAXPositionAttribute, .cgPoint, CGPoint.zero) else { return false }
                        return point.y - viewportPoint.y < start.y - origin.y - 100
                    }
                    try check(wait { inputIsScrolled() }, "Accessible renderer scrolling")
                    evidence["renderer_accessible_scroll"] = true
                    try check(AXUIElementPerformAction(input, "AXScrollToVisible" as CFString) == .success, "Restore scroll destination")
                    try check(wait { !inputIsScrolled() }, "Restore renderer scroll")
                    try set(button("Submit local form"), kAXFocusedAttribute, kCFBooleanTrue)
                    key(process.processIdentifier, code: 121)
                    try check(wait { inputIsScrolled() }, "Native PageDown scrolling")
                    evidence["renderer_page_down_scroll"] = true
                    }
                    step("form_submission") {
                    try navigate(firstURL)
                    try check(wait { text("Eidos Chromium One") }, "Form page ready")
                    let input = try field("Chromium input")
                    try set(input, kAXFocusedAttribute, kCFBooleanTrue)
                    key(process.processIdentifier, code: 0, flags: .maskCommand)
                    key(process.processIdentifier, code: 0, text: "Eidos typed")
                    try check(wait { value(input) == "Eidos typed" }, "Form text ready")
                    try press(button("Submit local form"))
                    let axSubmitted = wait(1) { text("Eidos Chromium Two") }
                    evidence["form_ax_press_navigated"] = axSubmitted
                    if !axSubmitted {
                        try set(input, kAXFocusedAttribute, kCFBooleanTrue)
                        key(process.processIdentifier, code: 36)
                    }
                    let submitted = wait { text("Eidos Chromium Two") }
                    evidence["form_keyboard_submit_navigated"] = !axSubmitted && submitted
                    evidence["form_address_after_press"] = (try? field("Address")).map(value) ?? ""
                    evidence["form_controls_after_press"] = elements().filter { [kAXButtonRole, "AXLink", kAXTextFieldRole, kAXStaticTextRole].contains(role($0)) }.map { ["role": role($0), "label": label($0), "value": value($0)] }
                    try check(submitted, "Native form navigation to second page")
                    try check(value(try field("Address")).contains("name=Eidos"), "Native form query contains entered data")
                    }
                    step("history_reload_title_events") {
                    try navigate(firstURL)
                    try check(wait { text("Eidos Chromium One") }, "History first page")
                    try navigate(URL(string: firstURL)!.deletingLastPathComponent().appendingPathComponent("second.html").absoluteString)
                    try check(wait { text("Eidos Chromium Two") }, "History second page")
                    try press(button("Back"))
                    try check(wait { text("Eidos Chromium One") }, "History back")
                    try press(button("Forward"))
                    try check(wait { text("Eidos Chromium Two") }, "History forward")
                    let changeTitle = try button("Change title")
                    try press(changeTitle)
                    let axChanged = wait(1) { text("Eidos title updated") }
                    evidence["title_ax_press_changed"] = axChanged
                    if !axChanged {
                        try set(changeTitle, kAXFocusedAttribute, kCFBooleanTrue)
                        key(process.processIdentifier, code: 49)
                    }
                    try check(wait { text("Eidos title updated") }, "Renderer title event")
                    evidence["title_keyboard_changed"] = !axChanged
                    try press(button("Reload"))
                    try check(wait { text("Eidos Chromium Two") }, "Actual renderer reload resets title")
                    }
                    step("resize_minimize_restore_no_overlap") {
                    guard let window = (attribute(app, kAXWindowsAttribute) as? [AXUIElement])?.first else { throw Failure(message: "Missing browser window") }
                    let oldSize = geometry(viewport()!, kAXSizeAttribute, .cgSize, CGSize.zero)!
                    let oldWindowSize = geometry(window, kAXSizeAttribute, .cgSize, CGSize.zero)!
                    var newSize = CGSize(width: max(600, oldWindowSize.width - 150), height: max(450, oldWindowSize.height - 150))
                    evidence["resize_original_window"] = [oldWindowSize.width, oldWindowSize.height]
                    evidence["resize_requested_window"] = [newSize.width, newSize.height]
                    try set(window, kAXSizeAttribute, AXValueCreate(.cgSize, &newSize)!)
                    try check(wait { guard let web = viewport(), let size = geometry(web, kAXSizeAttribute, .cgSize, CGSize.zero) else { return false }; return size.width < oldSize.width - 100 && size.height < oldSize.height }, "Renderer resize")
                    let go = try button("Go")
                    let goPoint = geometry(go, kAXPositionAttribute, .cgPoint, CGPoint.zero)!
                    let goSize = geometry(go, kAXSizeAttribute, .cgSize, CGSize.zero)!
                    let pagePoint = geometry(viewport()!, kAXPositionAttribute, .cgPoint, CGPoint.zero)!
                    try check(goPoint.y + goSize.height <= pagePoint.y + 2, "Renderer overlaps native toolbar")
                    try set(window, kAXMinimizedAttribute, kCFBooleanTrue)
                    try check(wait { (attribute(window, kAXMinimizedAttribute) as? Bool) == true }, "Minimize")
                    try set(window, kAXMinimizedAttribute, kCFBooleanFalse)
                    try check(wait { (attribute(window, kAXMinimizedAttribute) as? Bool) == false && webArea() != nil }, "Restore")
                    }
                    step("stop_loading") {
                    let destination = try navigate(slowURL, waitUntilReady: false)
                    try check(wait { text("Loading " + destination) }, "Slow request enters loading state")
                    try press(button("Stop"))
                    try check(wait { !text("Loading " + destination) }, "Stop loading")
                    }
                    step("navigation_error_persists") {
                    try navigate("http://127.0.0.1:1/", waitUntilReady: false)
                    try check(wait { elements().contains { value($0).hasPrefix("Error: ") } }, "Navigation error event")
                    Thread.sleep(forTimeInterval: 0.3)
                    try check(elements().contains { value($0).hasPrefix("Error: ") }, "Error persists after loading stops")
                    }
                    step("close_reopen") {
                    try navigate(firstURL)
                    try check(wait { text("Eidos Chromium One") }, "Local recovery after navigation error")
                    try press(button("Close / open tab"))
                    try check(wait { text("Tab closed") && webArea() == nil }, "Native page disposal")
                    try press(button("Close / open tab"))
                    try check(wait { text("Eidos Chromium One") && webArea() != nil }, "Native page remount")
                    }
                }
                key(process.processIdentifier, code: 12, flags: .maskCommand)
                try check(wait(25) { !process.isRunning }, "Graceful Cmd+Q termination")
                try check(process.terminationReason == .exit && process.terminationStatus == 0, "Clean engine exit on launch \(launch): \(process.terminationStatus)")
                evidence["launch_\(launch)_exit"] = Int(process.terminationStatus)
                try handle.close()
                active = nil
                try save()
            }
            evidence["success"] = ["renderer_keyboard_input", "renderer_scroll", "form_submission", "history_reload_title_events", "resize_minimize_restore_no_overlap", "stop_loading", "navigation_error_persists", "close_reopen"].allSatisfy { evidence[$0] as? Bool == true }
            evidence["acceptance_scope"] = "Native keyboard, supported accessibility actions, navigation, layout, lifecycle and graceful shutdown"
            evidence["limitations"] = ["Scoped CGEvent wheel delivery is not verified when renderer_wheel_scroll is false", "Chromium web-button AXPress did not activate; native Enter and Space were used and recorded separately"]
            try save()
            try check((evidence["success"] as? Bool) == true, "One or more native browser checks failed; see the receipt")
            print("PASS: Chromium native input, scroll, form, resize, navigation, disposal, and two clean exits")
        } catch {
            evidence["success"] = false
            evidence["error"] = String(describing: error)
            if let active, active.isRunning {
                key(active.processIdentifier, code: 12, flags: .maskCommand)
                evidence["failure_cleanup_terminal"] = wait(25) { !active.isRunning }
                if !active.isRunning { evidence["failure_cleanup_exit"] = Int(active.terminationStatus) }
            }
            try save()
            throw error
        }
    }
}
