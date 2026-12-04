import AppKit
import AvenBridge
import EidosHost

@MainActor private var controller: Experiment?
@MainActor private final class PageView: NSView {
    var page: AVPage?
    override var isFlipped: Bool { true }
    override func layout() {
        super.layout()
        page?.nativeView.frame = bounds
        page?.resize(to: bounds.size)
    }
}
@MainActor private final class Experiment {
    let engine: AVEngine
    let window: NSWindow
    var host: EidosHost!
    var page: AVPage?
    var timer: Timer?
    var stage = 0
    var ticks = 0
    init(_ engine: AVEngine) {
        self.engine = engine
        precondition(engine.bridgeVersion == AVBridgeVersion, "Aven bridge version mismatch")
        window = NSWindow(contentRect: NSRect(x:0,y:0,width:900,height:700), styleMask:[.titled,.closable,.resizable], backing:.buffered, defer:false)
        let registry = EidosNativeRegistry()
        registry.register("dev.eidos.experimental.chromium.page", version:1) { [weak self] label, properties, emit, _ in
            let view = PageView()
            view.setAccessibilityLabel(label)
            var url = String(decoding:properties,as:UTF8.self)
            var disposed = false
            engine.createPage("F7B3B28E-0D0C-4DA4-B280-4176D5AA13FA", profile:"8BFA877E-F952-4450-B479-EF47EF01FB04") { page, error in
                if disposed { if page != nil { engine.closePage("F7B3B28E-0D0C-4DA4-B280-4176D5AA13FA") }; return }
                guard let page else { NSLog("Eidos page creation failed: %@", error ?? "disposed"); return }
                self?.page = page
                view.page = page
                view.addSubview(page.nativeView)
                page.nativeView.frame = view.bounds
                page.resize(to:view.bounds.size)
                page.setVisible(true)
                page.load(URL(fileURLWithPath:ProcessInfo.processInfo.environment["EIDOS_EXPERIMENT_PAGES"]!).appendingPathComponent(url))
            }
            // Experiment-only title observation; a browser integration should use engine events.
            let poll = Timer.scheduledTimer(withTimeInterval:0.1,repeats:true) { _ in
                MainActor.assumeIsolated { if let page = view.page { emit(Data(page.title.utf8)) } }
            }
            return EidosNativeComponent(view:view, update:{ bytes in
                let next = String(decoding:bytes,as:UTF8.self)
                if next != url { url = next; view.page?.load(URL(fileURLWithPath:ProcessInfo.processInfo.environment["EIDOS_EXPERIMENT_PAGES"]!).appendingPathComponent(next)) }
            }, measure:{ _ in CGSize(width:640,height:480) }, dispose:{
                disposed = true
                poll.invalidate()
                view.page?.setVisible(false)
                engine.closePage("F7B3B28E-0D0C-4DA4-B280-4176D5AA13FA")
                view.page = nil
            })
        }
        host = EidosHost(application:eidos_app_create()!,registry:registry)
        host.lifecycle(UInt32(EIDOS_LAUNCH))
        window.contentView = host.root
        window.title = "Eidos + Chromium isolated experiment"
        host.resize(CGSize(width:900,height:700))
        window.center(); window.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps:true)
        timer = Timer.scheduledTimer(withTimeInterval:0.1,repeats:true) { [weak self] _ in MainActor.assumeIsolated { self?.check() } }
    }
    func check() {
        ticks += 1
        if stage == 0, page?.title == "Eidos Chromium One", page?.loading == false {
            func button(_ view:NSView)->NSButton? {
                if let b = view as? NSButton, b.title == "Navigate to second page" { return b }
                return view.subviews.compactMap(button).first
            }
            guard let action = button(host.root) else { fatalError("Eidos navigation button missing") }
            action.performClick(nil)
            stage = 1
        }
        if stage == 1, page?.title == "Eidos Chromium Two", page?.loading == false {
            finish(success:true)
        } else if ticks > 200 { finish(success:false) }
    }
    func finish(success:Bool) {
        timer?.invalidate()
        let result:[String:Any] = ["success":success,"bridge_version":engine.bridgeVersion,"chromium_version":engine.chromiumVersion,"page_title":page?.title ?? "", "native_page_attached":page?.nativeView.window === window,"eidos_navigation_button_invoked":stage == 1]
        if let path = ProcessInfo.processInfo.environment["EIDOS_EXPERIMENT_RESULT"] {
            try! JSONSerialization.data(withJSONObject:result,options:[.prettyPrinted,.sortedKeys]).write(to:URL(fileURLWithPath:path))
        }
        host.close(); page = nil; window.close()
        DispatchQueue.main.async { NSApp.terminate(nil) }
    }
}
@_cdecl("AvenUIStart") public func start(_ pointer:UnsafeMutableRawPointer) {
    MainActor.assumeIsolated {
        let engine = Unmanaged<AnyObject>.fromOpaque(pointer).takeUnretainedValue() as! AVEngine
        controller = Experiment(engine)
    }
}
@_cdecl("AvenUIRequestQuit") public func quit(_ completion:@escaping @convention(block)(Bool)->Void) { completion(true) }
@_cdecl("AvenUIReopen") public func reopen() { MainActor.assumeIsolated { controller?.window.makeKeyAndOrderFront(nil) } }
@_cdecl("AvenUIOpenURL") public func openURL(_ url:NSURL,_ modifiers:UInt) {}
@_cdecl("AvenUIShutdown") public func shutdown() { MainActor.assumeIsolated { controller?.host.close(); controller = nil } }
