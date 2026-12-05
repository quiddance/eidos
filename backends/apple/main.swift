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
    func applicationDidFinishLaunching(_ notification: Notification) {
      host = EidosHost()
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
      NSApp.activate(ignoringOtherApps: true)
    }
    func applicationDidBecomeActive(_ notification: Notification) { host?.lifecycle(UInt32(EIDOS_ACTIVATE)) }
    func applicationDidResignActive(_ notification: Notification) { host?.lifecycle(UInt32(EIDOS_DEACTIVATE)) }
    func applicationWillTerminate(_ notification: Notification) { host?.close() }
    func windowDidResize(_ notification: Notification) { host.layout() }
    func windowDidChangeBackingProperties(_ notification: Notification) { host.invalidate() }
    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }
  }
  let application = NSApplication.shared
  let delegate = AppDelegate()
  application.delegate = delegate
  application.setActivationPolicy(.regular)
  application.run()
#else
  import UIKit
  final class ViewController: UIViewController {
    let host = EidosHost()
    override var keyCommands: [UIKeyCommand]? { host.shortcutKeyCommands + (super.keyCommands ?? []) }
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
    override func traitCollectionDidChange(_ previousTraitCollection: UITraitCollection?) {
      super.traitCollectionDidChange(previousTraitCollection)
      host.refreshFonts()
    }
  }
  final class AppDelegate: UIResponder, UIApplicationDelegate {
    var window: UIWindow?
    func application(
      _ application: UIApplication,
      didFinishLaunchingWithOptions options: [UIApplication.LaunchOptionsKey: Any]?
    ) -> Bool {
      let window = UIWindow(frame: UIScreen.main.bounds)
      window.rootViewController = ViewController()
      window.makeKeyAndVisible()
      self.window = window
      (window.rootViewController as? ViewController)?.host.lifecycle(UInt32(EIDOS_LAUNCH))
      return true
    }
  }
  extension AppDelegate {
    func applicationDidBecomeActive(_ application: UIApplication) { (window?.rootViewController as? ViewController)?.host.lifecycle(UInt32(EIDOS_ACTIVATE)) }
    func applicationWillResignActive(_ application: UIApplication) { (window?.rootViewController as? ViewController)?.host.lifecycle(UInt32(EIDOS_DEACTIVATE)) }
    func applicationWillEnterForeground(_ application: UIApplication) { (window?.rootViewController as? ViewController)?.host.lifecycle(UInt32(EIDOS_FOREGROUND)) }
    func applicationDidEnterBackground(_ application: UIApplication) { (window?.rootViewController as? ViewController)?.host.lifecycle(UInt32(EIDOS_BACKGROUND)) }
    func applicationWillTerminate(_ application: UIApplication) { (window?.rootViewController as? ViewController)?.host.close() }
  }
  UIApplicationMain(
    CommandLine.argc, CommandLine.unsafeArgv, nil, NSStringFromClass(AppDelegate.self))
#endif
