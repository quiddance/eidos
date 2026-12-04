import Foundation

#if os(macOS)
  import AppKit
  class FlippedView: NSView { override var isFlipped: Bool { true } }
  typealias NativeView = NSView
#else
  import UIKit
  typealias NativeView = UIView
#endif

final class EidosHost: NSObject {
  let app = eidos_create()!
  #if os(macOS)
    let root: NativeView = FlippedView()
  #else
    let root = NativeView()
  #endif
  var views: [UInt32: NativeView] = [:]
  var kinds: [UInt32: Int32] = [:]
  var bindings: [UInt32: String] = [:]
  var actions: [UInt32: (Int32, String, String)] = [:]
  var applying = false
  override init() {
    super.init()
    check(eidos_configure(app))
    buildUI(self)
    flush()
  }
  deinit { eidos_destroy(app) }
  func check(_ status: Int32) {
    precondition(status == 1, String(cString: eidos_last_error(app)))
  }
  func node(
    _ id: Int32, _ parent: Int32, _ kind: Int32, _ text: String, _ binding: String,
    _ actionKind: Int32, _ actionState: String, _ actionArg: String
  ) {
    let key = UInt32(id)
    let view: NativeView
    #if os(macOS)
      switch kind {
      case 2: view = NSTextField(labelWithString: text)
      case 3, 5:
        let button = NSButton(title: text, target: self, action: #selector(changed(_:)))
        if kind == 5 { button.setButtonType(.switch) }
        button.tag = Int(id)
        view = button
      case 4:
        let field = NSTextField(string: text)
        field.setAccessibilityLabel(text.isEmpty ? binding : text)
        field.tag = Int(id)
        field.delegate = self
        view = field
      default: view = FlippedView()
      }
      view.setAccessibilityIdentifier("eidos-\(id)")
    #else
      switch kind {
      case 2:
        let label = UILabel()
        label.numberOfLines = 0
        label.font = .preferredFont(forTextStyle: .body)
        label.adjustsFontForContentSizeCategory = true
        label.text = text
        view = label
      case 3:
        let button = UIButton(type: .system)
        button.setTitle(text, for: .normal)
        button.addTarget(self, action: #selector(changed(_:)), for: .touchUpInside)
        view = button
      case 4:
        let field = UITextField()
        field.borderStyle = .roundedRect
        field.font = .preferredFont(forTextStyle: .body)
        field.adjustsFontForContentSizeCategory = true
        field.text = text
        field.accessibilityLabel = text.isEmpty ? binding : text
        field.addTarget(self, action: #selector(changed(_:)), for: .editingChanged)
        view = field
      case 5:
        let toggle = UISwitch()
        toggle.accessibilityLabel = text
        toggle.addTarget(self, action: #selector(changed(_:)), for: .valueChanged)
        view = toggle
      default: view = UIView()
      }
      view.tag = Int(id)
      view.accessibilityIdentifier = "eidos-\(id)"
    #endif
    views[key] = view
    kinds[key] = kind
    bindings[key] = binding
    actions[key] = (actionKind, actionState, actionArg)
    (parent < 0 ? root : views[UInt32(parent)]!).addSubview(view)
  }
  @objc func changed(_ sender: AnyObject) {
    guard !applying else { return }
    #if os(macOS)
      let id = UInt32((sender as! NSControl).tag)
    #else
      let id = UInt32((sender as! UIView).tag)
    #endif
    let binding = bindings[id] ?? ""
    if !binding.isEmpty {
      var value = ""
      #if os(macOS)
        if let field = sender as? NSTextField { value = field.stringValue }
        if let toggle = sender as? NSButton { value = toggle.state == .on ? "true" : "false" }
      #else
        if let field = sender as? UITextField { value = field.text ?? "" }
        if let toggle = sender as? UISwitch { value = toggle.isOn ? "true" : "false" }
      #endif
      check(eidos_set(app, binding, value))
    } else if let (kind, state, argument) = actions[id], kind >= 0 {
      check(eidos_action(app, UInt32(kind), state, argument))
    }
    flush()
  }
  func flush() {
    applying = true
    defer { applying = false }
    var id: UInt32 = 0
    while eidos_poll_dirty(app, &id) != 0 {
      let text = String(cString: eidos_text(app, id))
      #if os(macOS)
        if let field = views[id] as? NSTextField, field.stringValue != text {
          field.stringValue = text
        }
        if let button = views[id] as? NSButton {
          if kinds[id] == 5 {
            button.state = text == "true" ? .on : .off
          } else {
            button.title = text
          }
        }
      #else
        if let field = views[id] as? UITextField, field.text != text { field.text = text }
        if let label = views[id] as? UILabel { label.text = text }
        if let button = views[id] as? UIButton { button.setTitle(text, for: .normal) }
        if let toggle = views[id] as? UISwitch { toggle.isOn = text == "true" }
      #endif
    }
    layout()
  }
  func layout() {
    guard root.bounds.width > 0 else { return }
    check(
      eidos_layout(
        app, Float(root.bounds.width), Float(root.bounds.height),
        { context, id, width, height in
          let host = Unmanaged<EidosHost>.fromOpaque(context!).takeUnretainedValue()
          let view = host.views[id]!
          #if os(macOS)
            var size = view.fittingSize
            if let field = view as? NSTextField, !field.isEditable, width >= 0 {
              size = field.cell!.cellSize(
                forBounds: NSRect(
                  x: 0, y: 0, width: CGFloat(width), height: .greatestFiniteMagnitude))
            }
          #else
            let size = view.sizeThatFits(
              CGSize(
                width: width < 0 ? CGFloat.greatestFiniteMagnitude : CGFloat(width),
                height: height < 0 ? CGFloat.greatestFiniteMagnitude : CGFloat(height)))
          #endif
          return EidosSize(width: Float(size.width), height: Float(size.height))
        }, Unmanaged.passUnretained(self).toOpaque()))
    for id in views.keys.sorted() {
      let view = views[id]!
      var rect = EidosRect()
      check(eidos_rect(app, id, &rect))
      let frame = CGRect(
        x: CGFloat(rect.x), y: CGFloat(rect.y), width: CGFloat(rect.width),
        height: CGFloat(rect.height))
      if view.frame != frame { view.frame = frame }
    }
  }
}
#if os(macOS)
  extension EidosHost: NSTextFieldDelegate {
    func controlTextDidChange(_ notification: Notification) {
      changed(notification.object as AnyObject)
    }
  }
  final class AppDelegate: NSObject, NSApplicationDelegate, NSWindowDelegate {
    var host: EidosHost!
    var window: NSWindow!
    func applicationDidFinishLaunching(_ notification: Notification) {
      host = EidosHost()
      window = NSWindow(
        contentRect: NSRect(x: 0, y: 0, width: CGFloat(EIDOS_WIDTH), height: CGFloat(EIDOS_HEIGHT)),
        styleMask: [.titled, .closable, .resizable, .miniaturizable], backing: .buffered,
        defer: false)
      window.title = String(cString: eidos_app_title())
      window.contentView = host.root
      window.delegate = self
      window.center()
      window.makeKeyAndOrderFront(nil)
      host.layout()
      NSApp.activate(ignoringOtherApps: true)
    }
    func windowDidResize(_ notification: Notification) { host.layout() }
    func windowDidChangeBackingProperties(_ notification: Notification) {
      host.check(eidos_invalidate_measurements(host.app))
      host.layout()
    }
    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }
  }
  let application = NSApplication.shared
  let delegate = AppDelegate()
  application.delegate = delegate
  application.setActivationPolicy(.regular)
  application.run()
#else
  final class ViewController: UIViewController {
    let host = EidosHost()
    override func loadView() {
      view = UIView()
      view.backgroundColor = .systemBackground
      view.addSubview(host.root)
    }
    override func viewDidLayoutSubviews() {
      super.viewDidLayoutSubviews()
      host.root.frame = view.bounds.inset(by: view.safeAreaInsets)
      host.layout()
    }
    override func traitCollectionDidChange(_ previousTraitCollection: UITraitCollection?) {
      super.traitCollectionDidChange(previousTraitCollection)
      host.check(eidos_invalidate_measurements(host.app))
      host.layout()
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
      return true
    }
  }
  UIApplicationMain(
    CommandLine.argc, CommandLine.unsafeArgv, nil, NSStringFromClass(AppDelegate.self))
#endif
