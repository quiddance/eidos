import Foundation
#if os(macOS)
import AppKit
  final class HostWindow: NSWindow {
    weak var host: EidosHost?
    override func performKeyEquivalent(with event: NSEvent) -> Bool {
      if event.modifierFlags.contains(.command), host?.handleKeyEvent(event) == true { return true }
      return super.performKeyEquivalent(with: event)
    }
    override func sendEvent(_ event: NSEvent) {
      if event.type == .keyDown, event.keyCode == 53, host?.handleKeyEvent(event) == true { return }
      super.sendEvent(event)
    }
  }
  final class AppDelegate: NSObject, NSApplicationDelegate, NSWindowDelegate {
    var host: EidosHost!
    var window: NSWindow!
    #if EIDOS_STORY_WATCH
    var storyTimer: Timer?
    func reloadStory() {
      guard !host.closed, !host.pumping, !host.applying, !window.inLiveResize,
            window.attachedSheet == nil, NativeWindows.canReloadStory,
            let app = eidos_story_poll() else { return }
      func scrolls(_ host: EidosHost) -> [NSScrollView] {
        host.views.keys.sorted().compactMap { id in
          host.kinds[id] == 6 ? host.views[id] as? NSScrollView : nil
        }
      }
      let offsets = scrolls(host).prefix(2).map { $0.contentView.bounds.origin }
      let registry = EidosNativeRegistry()
      registerApplicationExtensions(registry)
      let next = EidosHost(application: app, registry: registry)
      next.ownsMenuBar = true
      next.managesWindows = true
      next.resize(host.root.bounds.size)
      NativeWindows.closed(host)
      host = next
      (window as? HostWindow)?.host = next
      window.contentView = next.root
      window.title = string(eidos_ui_title(app))
      next.lifecycle(UInt32(EIDOS_LAUNCH))
      attachHost()
      if window.isKeyWindow {
        next.menus.refreshBar(nil)
        next.lifecycle(UInt32(EIDOS_ACTIVATE))
      }
      next.layout()
      for (scroll, origin) in zip(scrolls(next), offsets) {
        let clip = scroll.contentView
        clip.scroll(to: clip.constrainBoundsRect(NSRect(origin: origin, size: clip.bounds.size)).origin)
        scroll.reflectScrolledClipView(clip)
      }
    }
    #endif
    func attachHost() {
      NativeWindows.attach(host, activate: { [weak self] in self?.window.makeKeyAndOrderFront(nil) }, close: { [weak self] in self?.window.performClose(nil) })
    }
    func applicationDidFinishLaunching(_ notification: Notification) {
      NativeWindows.standaloneTermination = true
      NativeWindows.create = { EidosWindowOwner.open($0) }
      host = EidosHost()
      host.ownsMenuBar = true; host.managesWindows = true
      host.lifecycle(UInt32(EIDOS_LAUNCH))
      let size = eidos_ui_initial_size(host.app)
      window = HostWindow(
        contentRect: NSRect(x: 0, y: 0, width: CGFloat(size.width), height: CGFloat(size.height)),
        styleMask: [.titled, .closable, .resizable, .miniaturizable], backing: .buffered,
        defer: false)
      (window as? HostWindow)?.host = host
      window.title = string(eidos_ui_title(host.app))
      window.contentView = host.root
      window.delegate = self
      window.center()
      window.makeKeyAndOrderFront(nil)
      host.layout()
      attachHost()
      #if EIDOS_STORY_WATCH
      storyTimer = Timer.scheduledTimer(withTimeInterval: 0.2, repeats: true) { [weak self] _ in
        MainActor.assumeIsolated { self?.reloadStory() }
      }
      #endif
      NSApp.activate(ignoringOtherApps: true)
    }
    func applicationDidBecomeActive(_ notification: Notification) { NativeWindows.lifecycle(UInt32(EIDOS_ACTIVATE)) }
    func applicationDidResignActive(_ notification: Notification) { NativeWindows.lifecycle(UInt32(EIDOS_DEACTIVATE)) }
    func applicationWillTerminate(_ notification: Notification) { NativeWindows.shutdown() }
    func windowWillClose(_ notification: Notification) {
      #if EIDOS_STORY_WATCH
      storyTimer?.invalidate()
      #endif
      NativeWindows.closed(host)
    }
    func windowDidBecomeKey(_ notification: Notification) { host?.menus.refreshBar(nil); host?.lifecycle(UInt32(EIDOS_ACTIVATE)) }
    func windowDidResignKey(_ notification: Notification) { host?.lifecycle(UInt32(EIDOS_DEACTIVATE)) }
    func windowDidResize(_ notification: Notification) { host.layout() }
    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { NativeWindows.mayTerminateAfterLastWindowClosed }
  }
  let application = NSApplication.shared
  let delegate = AppDelegate()
  application.delegate = delegate
  application.setActivationPolicy(.regular)
  application.run()
#else
  import UIKit
  final class ViewController: UIViewController {
    let host: EidosHost
    init(host: EidosHost = EidosHost()) { self.host = host; super.init(nibName: nil, bundle: nil); host.ownsMenuBar = true; host.managesWindows = true }
    required init?(coder: NSCoder) { fatalError("init(coder:) unsupported") }
    override func buildMenu(with builder: UIMenuBuilder) { super.buildMenu(with: builder); host.buildMenu(builder) }
    override var keyCommands: [UIKeyCommand]? {
      if host.overlays.hasModal {
        return [UIKeyCommand(input: UIKeyCommand.inputEscape, modifierFlags: [], action: #selector(closeOverlay))]
      }
      return host.shortcutKeyCommands + (super.keyCommands ?? [])
    }
    @objc func closeOverlay() { _ = host.overlays.escape() }
    override func accessibilityPerformEscape() -> Bool {
      host.overlays.escape() || super.accessibilityPerformEscape()
    }
    @objc func performShortcut(_ command: UIKeyCommand) { host.performShortcut(command) }
    override func canPerformAction(_ action: Selector, withSender sender: Any?) -> Bool {
      if action == #selector(performShortcut(_:)), let command = sender as? UIKeyCommand { return host.canPerformShortcut(command) }
      return super.canPerformAction(action, withSender: sender)
    }
    override func loadView() {
      view = UIView()
      view.backgroundColor = .systemBackground
      view.addSubview(host.root)
      host.root.translatesAutoresizingMaskIntoConstraints = false
      NSLayoutConstraint.activate([
        host.root.leadingAnchor.constraint(equalTo: view.safeAreaLayoutGuide.leadingAnchor),
        host.root.trailingAnchor.constraint(equalTo: view.safeAreaLayoutGuide.trailingAnchor),
        host.root.topAnchor.constraint(equalTo: view.safeAreaLayoutGuide.topAnchor),
        host.root.bottomAnchor.constraint(equalTo: view.keyboardLayoutGuide.topAnchor),
      ])
    }
    override func viewDidLayoutSubviews() {
      super.viewDidLayoutSubviews()
      host.layout()
    }
  }
  final class EidosSceneDelegate: UIResponder, UIWindowSceneDelegate {
    private static var roots: [String: ViewController] = [:]
    private static var closing = Set<String>()
    static var activeHost: EidosHost? { roots.values.first { $0.viewIfLoaded?.window?.isKeyWindow == true && $0.viewIfLoaded?.window?.windowScene?.activationState == .foregroundActive }?.host }
    static func requestClose(_ scene: UIWindowScene) {
      closing.insert(scene.session.persistentIdentifier)
      UIApplication.shared.requestSceneSessionDestruction(scene.session, options: nil) { _ in
        if roots[scene.session.persistentIdentifier] != nil { closing.remove(scene.session.persistentIdentifier) }
      }
      if scene.activationState == .background {
        DispatchQueue.main.async { [weak scene] in
          guard let scene, scene.activationState == .background, closing.contains(scene.session.persistentIdentifier) else { return }
          (scene.delegate as? EidosSceneDelegate)?.retireClosedRoot(scene)
        }
      }
    }
    private func retireClosedRoot(_ scene: UIScene) {
      guard Self.closing.contains(scene.session.persistentIdentifier) else { return }
      window?.isHidden = true
      if let owned = Self.roots.removeValue(forKey: scene.session.persistentIdentifier) { NativeWindows.closed(owned.host) }
      window?.rootViewController = nil; controller = nil
    }
    var window: UIWindow?
    private var controller: ViewController?
    func scene(_ scene: UIScene, willConnectTo session: UISceneSession, options connectionOptions: UIScene.ConnectionOptions) {
      guard let scene = scene as? UIWindowScene else { return }
      if Self.closing.contains(session.persistentIdentifier) {
        UIApplication.shared.requestSceneSessionDestruction(session, options: nil, errorHandler: nil); return
      }
      let controller: ViewController
      if let retained = Self.roots[session.persistentIdentifier] { controller = retained }
      else {
        let activity = connectionOptions.userActivities.first ?? session.stateRestorationActivity
        let encoded = activity?.userInfo?["eidos.window.token"] as? String
        if activity?.userInfo?["eidos.window.process"] as? String == NativeWindows.process, let encoded, let token = UInt64(encoded), let app = eidos_window_claim(token) {
          let registry = EidosNativeRegistry(); registerApplicationExtensions(registry)
          controller = ViewController(host: EidosHost(application: app, registry: registry))
        } else {
          if encoded != nil, activity?.userInfo?["eidos.window.process"] as? String == NativeWindows.process {
            UIApplication.shared.requestSceneSessionDestruction(session, options: nil, errorHandler: nil); return
          }
          controller = ViewController()
        }
        Self.roots[session.persistentIdentifier] = controller
        controller.host.lifecycle(UInt32(EIDOS_LAUNCH))
      }
      self.controller = controller
      let window = UIWindow(windowScene: scene); window.rootViewController = controller
      self.window = window; window.makeKeyAndVisible()
      NativeWindows.attach(controller.host, activate: { [weak scene] in
        guard let scene else { return }; UIApplication.shared.requestSceneSessionActivation(scene.session, userActivity: nil, options: nil, errorHandler: nil)
      }, close: { [weak scene] in
        guard let scene else { return }; Self.requestClose(scene)
      })
    }
    func sceneDidBecomeActive(_ scene: UIScene) { controller?.host.lifecycle(UInt32(EIDOS_ACTIVATE)); UIMenuSystem.main.setNeedsRebuild() }
    func sceneWillResignActive(_ scene: UIScene) { controller?.host.lifecycle(UInt32(EIDOS_DEACTIVATE)) }
    func sceneWillEnterForeground(_ scene: UIScene) { controller?.host.lifecycle(UInt32(EIDOS_FOREGROUND)) }
    func sceneDidEnterBackground(_ scene: UIScene) {
      controller?.host.lifecycle(UInt32(EIDOS_BACKGROUND))
      if Self.closing.contains(scene.session.persistentIdentifier) { retireClosedRoot(scene) }
    }
    func sceneDidDisconnect(_ scene: UIScene) {
      if Self.closing.contains(scene.session.persistentIdentifier) { retireClosedRoot(scene) }
      else { controller?.host.detachPresentationOwner() }
      window?.rootViewController = nil; window = nil; controller = nil
    }
    func stateRestorationActivity(for scene: UIScene) -> NSUserActivity? {
      guard let controller else { return nil }
      let activity = NSUserActivity(activityType: "dev.eidos.window")
      activity.userInfo = ["eidos.window.token": String(eidos_ui_window_token(controller.host.app)), "eidos.window.process": NativeWindows.process]; return activity
    }
    static func discard(_ sessions: Set<UISceneSession>) {
      for session in sessions {
        let id = session.persistentIdentifier
        // UIKit can discard an old session after its identifier has been reused by a live scene.
        guard closing.contains(id) || roots[id]?.viewIfLoaded?.window?.windowScene == nil else { continue }
        closing.remove(id)
        if let controller = roots.removeValue(forKey: id) { NativeWindows.closed(controller.host) }
      }
    }
  }
  final class AppDelegate: UIResponder, UIApplicationDelegate {
    override func buildMenu(with builder: UIMenuBuilder) { super.buildMenu(with: builder); EidosSceneDelegate.activeHost?.buildMenu(builder) }
    func application(_ application: UIApplication, didFinishLaunchingWithOptions options: [UIApplication.LaunchOptionsKey: Any]?) -> Bool {
      NativeWindows.create = { token in
        let activity = NSUserActivity(activityType: "dev.eidos.window")
        activity.userInfo = ["eidos.window.token": String(token), "eidos.window.process": NativeWindows.process]
        application.requestSceneSessionActivation(nil, userActivity: activity, options: nil) { _ in _ = eidos_window_event(token, 5) }
      }
      return true
    }
    func application(_ application: UIApplication, didDiscardSceneSessions sessions: Set<UISceneSession>) { EidosSceneDelegate.discard(sessions) }
    func applicationWillTerminate(_ application: UIApplication) { NativeWindows.shutdown() }
  }
  UIApplicationMain(
    CommandLine.argc, CommandLine.unsafeArgv, nil, NSStringFromClass(AppDelegate.self))
#endif
