import AppKit
import AvenBridge
import EidosHost

@MainActor private var controller: Browser?

@MainActor private final class PageView: NSView {
    var page: AVPage?
    private var lastSize: NSSize?
    override var isFlipped: Bool { true }
    override func layout() {
        super.layout()
        resizePage()
    }
    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        lastSize = nil
        resizePage()
    }
    override func setFrameSize(_ newSize: NSSize) {
        super.setFrameSize(newSize)
        resizePage()
    }
    private func resizePage() {
        guard let page else { return }
        if page.nativeView.frame != bounds { page.nativeView.frame = bounds }
        if lastSize != bounds.size {
            lastSize = bounds.size
            page.resize(to: bounds.size)
        }
    }
}

@MainActor private final class MountedPage {
    let identifier = UUID().uuidString
    let view = PageView()
    let emit: (Data) -> Void
    var commands = BrowserCommands()
    var disposed = false
    var ready = false
    var commandError: String?
    var lastSnapshot: Data?
    init(emit: @escaping (Data) -> Void) { self.emit = emit }
    func snapshot(error: String? = nil) {
        guard !disposed else { return }
        if let error { commandError = error }
        let page = view.page
        var data = Data([UInt8((page?.loading == true ? 1 : 0) | (page?.canGoBack == true ? 2 : 0) | (page?.canGoForward == true ? 4 : 0))])
        for string in [page?.url?.absoluteString ?? "", page?.title ?? "", commandError ?? page?.failure ?? ""] {
            let bytes = Data(string.utf8)
            var count = UInt32(bytes.count).littleEndian
            withUnsafeBytes(of: &count) { data.append(contentsOf: $0) }
            data.append(bytes)
        }
        guard data != lastSnapshot else { return }
        lastSnapshot = data
        emit(data)
    }
    func update(_ data: Data) {
        guard let command = BrowserCommand(data) else { snapshot(error: "Invalid browser command"); return }
        guard !disposed, commands.accept(command) else { return }
        apply()
    }
    func apply() {
        guard !disposed, ready, let page = view.page, let command = commands.take() else { return }
        if command.opcode != 5 { commandError = nil }
        switch command.opcode {
        case 1:
            guard let url = URL(string: command.url), let scheme = url.scheme,
                  ["https", "http", "file", "about"].contains(scheme.lowercased()) else {
                snapshot(error: "Use an http, https, file, or about URL")
                return
            }
            page.load(url)
        case 2: page.goBack()
        case 3: page.goForward()
        case 4: page.reload()
        case 5: page.stop()
        default: break
        }
        snapshot()
    }
}

@MainActor private final class Browser: NSObject, AVEngineEvents, NSWindowDelegate {
    let engine: AVEngine
    let window: NSWindow
    var host: EidosHost!
    var pages: [String: MountedPage] = [:]
    var closing = false
    var visible = true
    let profile = "8BFA877E-F952-4450-B479-EF47EF01FB04"
    let space = "37E0FF9E-5FC7-44B4-9A80-BD1E7775E499"
    init(_ engine: AVEngine) {
        self.engine = engine
        precondition(engine.bridgeVersion == AVBridgeVersion, "Aven bridge version mismatch")
        window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 1100, height: 780), styleMask: [.titled, .closable, .miniaturizable, .resizable], backing: .buffered, defer: false)
        super.init()
        engine.eventSink = self
        installMenus()
        let registry = EidosNativeRegistry()
        registry.register("dev.eidos.experimental.chromium.page", version: 2) { [weak self] label, properties, emit, _ in
            let mounted = MountedPage(emit: emit)
            mounted.view.setAccessibilityRole(.group)
            mounted.view.setAccessibilityElement(true)
            mounted.view.setAccessibilityLabel(label)
            guard let self else { preconditionFailure("Chromium host was released before mounting its page") }
            self.pages[mounted.identifier] = mounted
            mounted.update(properties)
            engine.createPage(mounted.identifier, profile: self.profile) { [weak self, weak mounted] page, error in
                guard let self, let mounted, !mounted.disposed else {
                    if let page { engine.closePage(page.identifier) }
                    return
                }
                guard let page else { mounted.snapshot(error: error ?? "Page creation failed"); return }
                mounted.view.page = page
                page.nativeView.autoresizingMask = []
                mounted.view.addSubview(page.nativeView)
                page.nativeView.frame = mounted.view.bounds
                page.resize(to: mounted.view.bounds.size)
                page.setVisible(self.visible)
                guard let assignSpace = engine.setNetworkSpace, let configureNetworks = engine.configureNetworks else {
                    mounted.snapshot(error: "This engine cannot configure browser network access")
                    return
                }
                assignSpace(self.space, mounted.identifier)
                configureNetworks(["profiles": [self.profile: [["space": self.space, "mode": "direct"], ["mode": "direct"]]]]) { [weak mounted] applied, error in
                    guard let mounted, !mounted.disposed else { return }
                    guard applied else { mounted.snapshot(error: error ?? "Browser network setup failed"); return }
                    mounted.ready = true
                    mounted.apply()
                    mounted.snapshot()
                }
                self.window.title = "Eidos Chromium Browser"
            }
            return EidosNativeComponent(view: mounted.view, update: { mounted.update($0) }, measure: { _ in .zero }, dispose: { [weak self] in
                mounted.disposed = true
                _ = mounted.commands.take()
                mounted.view.page?.setVisible(false)
                mounted.view.page?.nativeView.removeFromSuperview()
                engine.closePage(mounted.identifier)
                mounted.view.page = nil
                self?.pages.removeValue(forKey: mounted.identifier)
            })
        }
        host = EidosHost(application: eidos_app_create()!, registry: registry)
        host.lifecycle(UInt32(EIDOS_LAUNCH))
        NotificationCenter.default.addObserver(self, selector: #selector(activated), name: NSApplication.didBecomeActiveNotification, object: NSApp)
        NotificationCenter.default.addObserver(self, selector: #selector(deactivated), name: NSApplication.didResignActiveNotification, object: NSApp)
        window.contentView = host.root
        window.delegate = self
        window.title = "Eidos Chromium Browser"
        window.isReleasedWhenClosed = false
        host.resize(window.contentLayoutRect.size)
        window.center()
        window.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
    }
    func installMenus() {
        let menu = NSMenu()
        let application = NSMenuItem()
        let applicationMenu = NSMenu(title: "Eidos Browser")
        applicationMenu.addItem(withTitle: "Quit Eidos Browser", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q")
        application.submenu = applicationMenu
        menu.addItem(application)
        let edit = NSMenuItem()
        let editMenu = NSMenu(title: "Edit")
        for (title, selector, key) in [("Undo", "undo:", "z"), ("Redo", "redo:", "Z"), ("Cut", "cut:", "x"), ("Copy", "copy:", "c"), ("Paste", "paste:", "v"), ("Select All", "selectAll:", "a")] {
            editMenu.addItem(withTitle: title, action: NSSelectorFromString(selector), keyEquivalent: key)
        }
        edit.submenu = editMenu
        menu.addItem(edit)
        NSApp.mainMenu = menu
    }
    func windowDidResize(_ notification: Notification) { host.resize(window.contentLayoutRect.size) }
    @objc func activated() { host.lifecycle(UInt32(EIDOS_ACTIVATE)) }
    @objc func deactivated() { host.lifecycle(UInt32(EIDOS_DEACTIVATE)) }
    func windowDidMiniaturize(_ notification: Notification) { updateVisibility() }
    func windowDidDeminiaturize(_ notification: Notification) { updateVisibility() }
    func windowDidChangeOcclusionState(_ notification: Notification) { updateVisibility() }
    func windowDidChangeBackingProperties(_ notification: Notification) { host.invalidate() }
    func windowDidChangeScreen(_ notification: Notification) { host.invalidate() }
    func updateVisibility() {
        guard !closing else { return }
        let next = window.isVisible && !window.isMiniaturized && !NSApp.isHidden
        guard next != visible else { return }
        visible = next
        for mounted in pages.values { mounted.view.page?.setVisible(next) }
        host.lifecycle(UInt32(next ? EIDOS_FOREGROUND : EIDOS_BACKGROUND))
    }

    func windowShouldClose(_ sender: NSWindow) -> Bool {
        if closing { return true }
        NSApp.terminate(nil)
        return false
    }
    func requestQuit(_ completion: @escaping (Bool) -> Void) {
        let mounted = Array(pages.values)
        func next(_ index: Int) {
            guard index < mounted.count else { completion(true); return }
            guard let page = mounted[index].view.page else { next(index + 1); return }
            page.requestClose { allowed in
                if allowed { next(index + 1) } else { completion(false) }
            }
        }
        next(0)
    }
    func close() {
        guard !closing else { return }
        closing = true
        engine.eventSink = nil
        NotificationCenter.default.removeObserver(self)
        host.close()
        window.close()
    }
    func pageDidChange(_ identifier: String) { pages[identifier]?.snapshot() }
    func pageHoveredLink(_ identifier: String, url: URL?) {}
    func pageDidFocus(_ identifier: String) {}
    func pageRequestedActivation(_ identifier: String) { window.makeKeyAndOrderFront(nil) }
    func pageRequestedClose(_ identifier: String) { pages[identifier]?.snapshot(error: "This page requested to close. Use Close tab.") }
    func didCreatePage(_ page: AVPage, profile: String, opener: String, foreground: Bool) {
        // shortcut: one tab; close unsolicited popup pages until multi-tab ownership is supported.
        engine.closePage(page.identifier)
        pages[opener]?.snapshot(error: "This browser example does not open popup tabs")
    }
    func openLink(_ url: URL, opener: String, modifiers: UInt, screenPoint: NSPoint) -> Bool {
        guard let page = pages[opener]?.view.page else { return false }
        page.load(url)
        return true
    }
    func routeWebsiteNavigation(_ url: URL, page: String, profile: String, canReopen: Bool) -> Bool { false }
    func pageEscapePressed(_ identifier: String) -> Bool { false }
    func pageEscapeUnhandled(_ identifier: String) -> Bool { false }
    func downloadDidChange(_ snapshot: [String: Any]) {}
    func downloadWasRemoved(_ identifier: String) {}
    func downloadDidStart(_ identifier: String, page: String, screenPoint: NSPoint) {}
    func debuggingDidChange() {}
}

@_cdecl("AvenUIStart") public func start(_ pointer: UnsafeMutableRawPointer) {
    MainActor.assumeIsolated {
        let engine = Unmanaged<AnyObject>.fromOpaque(pointer).takeUnretainedValue() as! AVEngine
        controller = Browser(engine)
    }
}
@_cdecl("AvenUIRequestQuit") public func quit(_ completion: @escaping @convention(block) (Bool) -> Void) {
    MainActor.assumeIsolated { if let controller { controller.requestQuit(completion) } else { completion(true) } }
}
@_cdecl("AvenUIReopen") public func reopen() { MainActor.assumeIsolated { controller?.window.makeKeyAndOrderFront(nil) } }
@_cdecl("AvenUIOpenURL") public func openURL(_ url: NSURL, _ modifiers: UInt) {
    MainActor.assumeIsolated { controller?.pages.values.first?.view.page?.load(url as URL) }
}
@_cdecl("AvenUIShutdown") public func shutdown() { MainActor.assumeIsolated { controller?.close(); controller = nil } }
