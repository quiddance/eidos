import Foundation

#if os(macOS)
  import AppKit
  final class FlippedView: NSView { override var isFlipped: Bool { true } }
  final class NativeInput: NSTextField {
    override func setAccessibilityValue(_ value: Any?) {
      guard let text = value as? String else { return }
      stringValue = text
      if let action = action { sendAction(action, to: target) }
    }
  }
  public typealias NativeView = NSView
#else
  import UIKit
  import CoreText
  final class NativeToggle: UIView {
    let control = UISwitch()
    let label = UILabel()
    override init(frame: CGRect) {
      super.init(frame: frame)
      label.font = .preferredFont(forTextStyle: .body)
      label.adjustsFontForContentSizeCategory = true
      label.numberOfLines = 0
      label.isAccessibilityElement = false
      addSubview(label)
      addSubview(control)
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) unsupported") }
    override func sizeThatFits(_ size: CGSize) -> CGSize {
      let toggle = control.sizeThatFits(size)
      let text = label.sizeThatFits(
        CGSize(width: max(0, size.width - toggle.width - 8), height: size.height))
      return CGSize(width: text.width + 8 + toggle.width, height: max(text.height, toggle.height))
    }
    override func layoutSubviews() {
      super.layoutSubviews()
      let size = control.sizeThatFits(bounds.size)
      control.frame = CGRect(
        x: max(0, bounds.width - size.width), y: max(0, (bounds.height - size.height) / 2),
        width: size.width, height: size.height)
      label.frame = CGRect(
        x: 0, y: 0, width: max(0, bounds.width - size.width - 8), height: bounds.height)
    }
  }
  public typealias NativeView = UIView
#endif

func string(_ bytes: EidosBytes) -> String {
  guard let data = bytes.data, bytes.len > 0 else { return "" }
  return String(decoding: UnsafeBufferPointer(start: data, count: bytes.len), as: UTF8.self)
}
public final class EidosHost: NSObject {
  let app: OpaquePointer
  #if os(macOS)
    public let root: NativeView = HostRootView()
  #else
    public let root: NativeView = HostRootView()
  #endif
  var views: [UInt32: NativeView] = [:]
  var kinds: [UInt32: UInt32] = [:]
  var parents: [UInt32: Int32] = [:]
  var frames: [UInt32: EidosFrame] = [:]
  var appearances: [UInt32: EidosAppearance] = [:]
  #if os(macOS)
    var defaultFonts: [UInt32: NSFont] = [:]
    var defaultBorders: [UInt32: Bool] = [:]
    var defaultBezels: [UInt32: NSButton.BezelStyle] = [:]
  #else
    var defaultFonts: [UInt32: UIFont] = [:]
    var defaultClipping: [UInt32: Bool] = [:]
  #endif
  var enabledDirty = false
  private var environment: NativeEnvironment?
  private var focusCoordinator: NativeFocus?
  var managesWindows = false
  var ownsMenuBar = false
  private var menuCoordinator: NativeMenus?
  var menus: NativeMenus { if menuCoordinator == nil { menuCoordinator = NativeMenus(host:self) }; return menuCoordinator! }
  #if !os(macOS)
  public func buildMenu(_ builder: UIMenuBuilder) { menuCoordinator?.buildMenu(builder) }
  #endif
  private var shortcutCoordinator: NativeShortcuts?
  private var shortcuts: NativeShortcuts {
    if shortcutCoordinator == nil { shortcutCoordinator = NativeShortcuts(host: self) }
    return shortcutCoordinator!
  }
  func shortcutOrigin() -> (view: NativeView, owner: UInt32)? { focus.keyboardOrigin() }
  #if os(macOS)
  public func handleKeyEvent(_ event: NSEvent) -> Bool { shortcutCoordinator?.handle(event) ?? false }
  #else
  public var shortcutKeyCommands: [UIKeyCommand] { shortcutCoordinator?.keyCommands() ?? [] }
  @objc public func performShortcut(_ command: UIKeyCommand) { _ = shortcutCoordinator?.perform(command) }
  public func canPerformShortcut(_ command: UIKeyCommand) -> Bool { shortcutCoordinator?.canPerform(command) ?? false }
  #endif
  private var focus: NativeFocus {
    if focusCoordinator == nil { focusCoordinator = NativeFocus(host: self) }
    return focusCoordinator!
  }
  private var transferCoordinator:NativeTransfers?
  var transfers:NativeTransfers {if transferCoordinator == nil{transferCoordinator=NativeTransfers(self)};return transferCoordinator!}
  func transferEvent(_ id:UInt32,_ bytes:Data,retired:(()->Void)?=nil){interactions.send(2,id,bytes,retired:retired)}
  private var interactionEvents:NativeInteractionEvents?
  var interactions:NativeInteractionEvents{if interactionEvents == nil{interactionEvents=NativeInteractionEvents(self)};return interactionEvents!}
  var applying = false
  var pumping = false
  private var imagePool: NativeImages?
  var images: NativeImages { if imagePool == nil { imagePool = NativeImages(host: self) }; return imagePool! }
  #if os(macOS)
    private var labelMeasurements: [UInt32: (width: Float, size: NSSize)] = [:]
  #else
    let measurements = LabelMeasurements()
    var fontObserver: NSObjectProtocol?
  #endif
  var pendingScroll: [UInt32: (Double, CGFloat, CGFloat)] = [:]
  var scrollScheduled = false
  var reportedViewports: [UInt32: CGSize] = [:]
  let registry: EidosNativeRegistry
  var components: [UInt32: EidosNativeComponent] = [:]
  var closed = false
  private var intrinsicWidth: CGFloat?
  private var preferredSize = CGSize.zero
  private var notifiedSize: CGSize?
  private var sizePending = false
  public var onPreferredSizeChanged: ((CGSize) -> Void)?
  public var onIntent: ((Data) -> Void)?
  var controlsSuspended = false
  private var systemServices: SystemServices?
  var services: SystemServices {
    if let systemServices { return systemServices }
    let services = SystemServices(host: self)
    systemServices = services
    return services
  }
  let ownsApplication: Bool
  private var wake: EidosWakeToken!
  public override convenience init() {
    let registry = EidosNativeRegistry()
    registerApplicationExtensions(registry)
    guard let app = eidos_app_create() else { fatalError("Could not create Eidos application") }
    self.init(application: app, registry: registry)
  }
  public init(
    application: OpaquePointer, registry: EidosNativeRegistry, ownsApplication: Bool = true
  ) {
    precondition(Thread.isMainThread)
    self.app = application
    self.registry = registry
    self.ownsApplication = ownsApplication
    super.init()
    wake = EidosWakeToken(host: self)
    check(
      eidos_ui_set_waker(
        app,
        { context in
          Unmanaged<EidosWakeToken>.fromOpaque(context!).takeUnretainedValue().schedule()
        }, Unmanaged.passUnretained(wake).toOpaque()))
    #if !os(macOS)
      fontObserver = NotificationCenter.default.addObserver(
        forName: Notification.Name(kCTFontManagerRegisteredFontsChangedNotification as String),
        object: nil, queue: .main
      ) { [weak self] _ in
        DispatchQueue.main.async { [weak self] in self?.invalidate() }
      }
    #endif
    environment = NativeEnvironment(host: self)
    (root as? HostRootView)?.metricsChanged = { [weak self] in
      DispatchQueue.main.async { [weak self] in
        #if os(macOS)
          self?.invalidate()
        #else
          self?.refreshFonts()
        #endif
      }
    }
    (root as? HostRootView)?.environmentChanged = { [weak self] in self?.environment?.refresh() }
    (root as? HostRootView)?.focusWindowChanged = { [weak self] in self?.focusCoordinator?.attach(); if let self { DispatchQueue.main.async { [weak self] in if let self, !self.closed { NativeWindows.report(self) } } } }
    environment?.initial()
    flush()
  }
  deinit {
    #if !os(macOS)
      if let fontObserver { NotificationCenter.default.removeObserver(fontObserver) }
    #endif
    close()
  }
  func detachPresentationOwner() {
    guard !closed else { return }
    transferCoordinator?.detach()
    menuCoordinator?.detachOwner()
    let cancelled = systemServices?.detachOwner() ?? []
    systemServices = nil
    if !cancelled.isEmpty { services.cancelledOwnerRequests(cancelled) }
  }
  @discardableResult public func close() -> String? {
    precondition(Thread.isMainThread)
    guard !closed else { return nil }
    let closing = eidos_ui_lifecycle(app, UInt32(EIDOS_CLOSING))
    var error = closing == 1 ? nil : string(eidos_ui_last_error(app))
    if eidos_ui_clear_waker(app) != 1, error == nil { error = string(eidos_ui_last_error(app)) }
    closed = true
    onIntent = nil
    onPreferredSizeChanged = nil
    menuCoordinator?.close()
    shortcutCoordinator?.close()
    focusCoordinator?.close()
    (root as? HostRootView)?.focusWindowChanged = nil
    environment?.close()
    (root as? HostRootView)?.environmentChanged = nil
    (root as? HostRootView)?.metricsChanged = nil
    imagePool?.close()
    systemServices?.close()
    #if !os(macOS)
      if let fontObserver { NotificationCenter.default.removeObserver(fontObserver) }
      fontObserver = nil
    #endif
    wake.cancel()
    transferCoordinator?.close()
    interactionEvents?.close()
    for id in Array(views.keys) { remove(id) }
    root.removeFromSuperview()
    if ownsApplication { eidos_ui_destroy(app) }
    return error
  }
  public func drain() {
    precondition(Thread.isMainThread)
    guard !closed else { return }
    check(eidos_ui_dispatch(app))
    flush()
  }
  public func lifecycle(_ event: UInt32) {
    precondition(Thread.isMainThread)
    guard !closed else { return }
    if event == UInt32(EIDOS_BACKGROUND){transferCoordinator?.detach();for view in views.values{(view as? NativeCanvas)?.input.cancel()}}
    check(eidos_ui_lifecycle(app, event))
    focusCoordinator?.refresh()
    environment?.refresh()
    if event == UInt32(EIDOS_BACKGROUND) || event == UInt32(EIDOS_FOREGROUND) {
      controlsSuspended = event == UInt32(EIDOS_BACKGROUND)
      for component in components.values {
        if let progress = component.view as? BuiltinProgress {
          progress.suspended = controlsSuspended; progress.refresh()
        }
      }
    }
    flush()
  }
  public func resize(_ size: CGSize) {
    precondition(Thread.isMainThread)
    guard !closed else { return }
    if intrinsicWidth != nil {
      intrinsicWidth = nil
      notifiedSize = nil
      (root as? HostRootView)?.preferredHeight = nil
      root.invalidateIntrinsicContentSize()
    }
    root.frame.size = size
    layout()
  }
  /// Lay out at this width until the next explicit resize. The parent owns the root frame.
  public func sizeThatFits(width: CGFloat) -> CGSize {
    precondition(Thread.isMainThread)
    guard !closed, width.isFinite, width > 0, Float(width).isFinite else { return .zero }
    intrinsicWidth = width
    layout()
    return preferredSize
  }
  private func preferredSizeDidChange(_ size: CGSize) {
    preferredSize = size
    (root as? HostRootView)?.preferredHeight = size.height
    guard !sizePending, size != notifiedSize else { return }
    sizePending = true
    DispatchQueue.main.async { [weak self] in
      guard let self else { return }
      self.sizePending = false
      guard !self.closed, self.intrinsicWidth != nil, self.preferredSize != self.notifiedSize else { return }
      self.notifiedSize = self.preferredSize
      self.root.invalidateIntrinsicContentSize()
      self.onPreferredSizeChanged?(self.preferredSize)
    }
  }
  @discardableResult public func updateSnapshot(_ data: Data) -> Bool {
    precondition(Thread.isMainThread)
    guard !closed, !applying, !pumping else { return false }
    let accepted = data.withUnsafeBytes { bytes in
      eidos_ui_snapshot(app, EidosBytes(data: bytes.bindMemory(to: UInt8.self).baseAddress, len: bytes.count))
    }
    guard accepted == 1 else { return false }
    flush()
    return true
  }
  func check(_ status: Int32) { precondition(status == 1, string(eidos_ui_last_error(app))) }
  func create(_ command: EidosCommand) {
    let text = string(command.text)
    let label = string(command.label)
    let view: NativeView
    #if os(macOS)
      switch command.kind {
      case 9: view = makeExtension(command)
      case 2:
        let field = NSTextField(labelWithString: text)
        field.lineBreakMode = .byWordWrapping
        field.maximumNumberOfLines = 0
        view = field
      case 3, 5:
        let button = NSButton(title: text, target: self, action: #selector(changed(_:)))
        if command.kind == 5 {
          button.setButtonType(.switch)
          button.state = command.checked != 0 ? .on : .off
        }
        button.tag = Int(command.id)
        view = button
      case 4:
        let field = NativeInput(string: text)
        field.target = self
        field.action = #selector(changed(_:))
        field.setAccessibilityLabel(label)
        field.tag = Int(command.id)
        field.delegate = self
        view = field
      case 7: view = NativeVirtualList(frame: .zero)
      case 8: view = NativeCanvas(frame: .zero)
      case 6:
        let scroll = NSScrollView()
        scroll.hasVerticalScroller = true
        scroll.drawsBackground = false
        view = scroll
      case 0, 1, 10: view = FlippedView()
      default: preconditionFailure("Unsupported native node kind")
      }
      view.setAccessibilityIdentifier("eidos-\(command.id)")
    #else
      switch command.kind {
      case 9: view = makeExtension(command)
      case 2:
        let field = UILabel()
        field.numberOfLines = 0
        field.font = .preferredFont(forTextStyle: .body)
        field.adjustsFontForContentSizeCategory = true
        field.text = text
        view = field
      case 3:
        let button = UIButton(type: .system)
        button.setTitle(text, for: .normal)
        button.titleLabel?.adjustsFontForContentSizeCategory = true
        button.addTarget(self, action: #selector(changed(_:)), for: .touchUpInside)
        view = button
      case 4:
        let field = UITextField()
        field.borderStyle = .roundedRect
        field.font = .preferredFont(forTextStyle: .body)
        field.adjustsFontForContentSizeCategory = true
        field.text = text
        field.accessibilityLabel = label
        field.addTarget(self, action: #selector(changed(_:)), for: .editingChanged)
        view = field
      case 5:
        let toggle = NativeToggle(frame: .zero)
        toggle.label.text = text
        toggle.control.accessibilityLabel = label.isEmpty ? text : label
        toggle.control.accessibilityIdentifier = "eidos-\(command.id)"
        toggle.control.tag = Int(command.id)
        toggle.control.isOn = command.checked != 0
        toggle.control.addTarget(self, action: #selector(changed(_:)), for: .valueChanged)
        view = toggle
      case 7: view = NativeVirtualList(frame: .zero)
      case 8: view = NativeCanvas(frame: .zero)
      case 6: view = UIScrollView()
      case 0, 1, 10: view = UIView()
      default: preconditionFailure("Unsupported native node kind")
      }
      view.tag = Int(command.id)
      view.accessibilityIdentifier = view is NativeToggle ? nil : "eidos-\(command.id)"
    #endif
    if let canvas = view as? NativeCanvas {
      canvas.input.node=command.id
      canvas.input.pointer={ [weak self] sample in self?.interactions.send(0,command.id,sample.bytes(command.id)) }
      canvas.input.gesture={ [weak self] bytes in self?.interactions.send(1,command.id,bytes) }
      #if os(macOS)
        canvas.setAccessibilityElement(true)
        canvas.setAccessibilityLabel(label.isEmpty ? text : label)
      #else
        canvas.isAccessibilityElement = true
        canvas.accessibilityLabel = label.isEmpty ? text : label
      #endif
      canvas.pointer = { [weak self] phase, pointer, point, buttons, modifiers in
        guard let self, !self.applying, self.views[command.id] != nil else { return }
        self.check(
          eidos_ui_pointer(
            self.app, command.id, phase, pointer, Float(point.x), Float(point.y), buttons, modifiers
          ))
        self.flush()
      }
    }
    if let virtual = view as? NativeVirtualList {
      virtual.changed = { [weak self] offset, width, height in
        self?.queueScroll(command.id, offset, width, height)
      }
    }
    precondition(views[command.id] == nil, "Duplicate native node")
    views[command.id] = view
    kinds[command.id] = command.kind
    components[command.id]?.focusChanged = { [weak self] focused in self?.focusCoordinator?.customChanged(command.id, focused) }
    focusCoordinator?.added(command.id, view)
    if components[command.id]?.iosInputFocused == true { focusCoordinator?.customChanged(command.id, true) }
    #if os(macOS)
      if let control = view as? NSControl {
        defaultFonts[command.id] = control.font ?? .systemFont(ofSize: NSFont.systemFontSize)
      }
      if let field = view as? NSTextField { defaultBorders[command.id] = field.isBezeled }
      if let button = view as? NSButton {
        defaultBorders[command.id] = button.isBordered
        defaultBezels[command.id] = button.bezelStyle
      }
    #else
      defaultClipping[command.id] = view.clipsToBounds
      if let label = view as? UILabel { defaultFonts[command.id] = label.font }
      if let field = view as? UITextField { defaultFonts[command.id] = field.font }
      if let button = view as? UIButton { defaultFonts[command.id] = button.titleLabel?.font }
      if let toggle = view as? NativeToggle { defaultFonts[command.id] = toggle.label.font }
    #endif
    enabledDirty = true
    parents[command.id] = command.parent
    let parent = command.parent < 0 ? root : views[UInt32(command.parent)]!
    #if os(macOS)
      if let virtual = parent as? NativeVirtualList {
        virtual.rows.addSubview(view)
      } else if let scroll = parent as? NSScrollView {
        scroll.documentView = view
      } else {
        parent.addSubview(view)
      }
    #else
      parent.addSubview(view)
    #endif
  }
  func remove(_ id: UInt32) {
    transferCoordinator?.removed(id)
    (views[id] as? NativeCanvas)?.input.remove();interactionEvents?.removed(id)
    guard let view = views.removeValue(forKey: id) else {
      preconditionFailure("Unknown native node")
    }
    menuCoordinator?.removed(id)
    shortcutCoordinator?.removedNode(id)
    focusCoordinator?.removed(id, view)
    components[id]?.focusChanged = nil
    components.removeValue(forKey: id)?.dispose()
    #if os(macOS)
      if let field = view as? NSTextField { field.delegate = nil }
      if let control = view as? NSControl {
        control.target = nil
        control.action = nil
      }
    #else
      if let toggle = view as? NativeToggle {
        toggle.control.removeTarget(self, action: nil, for: .allEvents)
      }
      if let control = view as? UIControl {
        control.removeTarget(self, action: nil, for: .allEvents)
      }
    #endif
    (view as? NativeVirtualList)?.changed = nil
    (view as? NativeCanvas)?.pointer = nil
    reportedViewports.removeValue(forKey: id)
    pendingScroll.removeValue(forKey: id)
    view.removeFromSuperview()
    kinds.removeValue(forKey: id)
    parents.removeValue(forKey: id)
    frames.removeValue(forKey: id)
    appearances.removeValue(forKey: id)
    defaultFonts.removeValue(forKey: id)
    #if os(macOS)
      defaultBorders.removeValue(forKey: id)
      defaultBezels.removeValue(forKey: id)
    #else
      defaultClipping.removeValue(forKey: id)
    #endif
  }
  @objc func changed(_ sender: AnyObject) {
    guard !closed, !applying else { return }
    #if os(macOS)
      let id = UInt32((sender as! NSControl).tag)
    #else
      let id = UInt32((sender as! UIView).tag)
    #endif
    guard let kind = kinds[id] else { return }
    var text = ""
    var checked: UInt8 = 0
    #if os(macOS)
      if let field = sender as? NSTextField { text = field.stringValue }
      if let toggle = sender as? NSButton { checked = toggle.state == .on ? 1 : 0 }
    #else
      if let field = sender as? UITextField { text = field.text ?? "" }
      if let toggle = sender as? UISwitch { checked = toggle.isOn ? 1 : 0 }
    #endif
    let bytes = Array(text.utf8)
    bytes.withUnsafeBufferPointer { buffer in
      check(
        eidos_ui_event(
          app, id, kind == 4 ? 1 : kind == 5 ? 2 : 0,
          EidosBytes(data: buffer.baseAddress, len: buffer.count), checked))
    }
    flush()
  }
  func queueScroll(_ id: UInt32, _ offset: Double, _ width: CGFloat, _ height: CGFloat) {
    guard !closed, !applying else { return }
    pendingScroll[id] = (offset, width, height)
    guard !scrollScheduled else { return }
    scrollScheduled = true
    DispatchQueue.main.async { [weak self] in
      guard let self, !self.closed else { return }
      self.scrollScheduled = false
      let pending = self.pendingScroll
      self.pendingScroll.removeAll()
      for (id, value) in pending where self.views[id] != nil {
        self.check(eidos_ui_scroll(self.app, id, value.0, Float(value.1), Float(value.2)))
        self.flush()
      }
    }
  }
  func flush() {
    guard !closed, !pumping else { return }
    pumping = true
    defer { pumping = false; systemServices?.resume(); imagePool?.resume(); environment?.resume(); focusCoordinator?.resume(); shortcutCoordinator?.resume(); menuCoordinator?.resume(); interactionEvents?.resume(); NativeWindows.resume() }
    var needsLayout = true
    for _ in 0..<64 {
      let count = applyUpdates()
      let viewportChanged = reportViewports()
      if viewportChanged {
        needsLayout = true
        continue
      }
      if count == 0 && !needsLayout { return }
      performLayout()
      needsLayout = false
    }
    DispatchQueue.main.async { [weak self] in self?.flush() }
  }
  @discardableResult func applyUpdates() -> Int {
    applying = true
    defer { applying = false; systemServices?.resume(); imagePool?.resume() }
    var batch = EidosCommands()
    check(eidos_ui_updates(app, &batch))
    if let commands = batch.data {
      for command in UnsafeBufferPointer(start: commands, count: batch.len) {
        switch command.op {
        case 30:
          let payload = data(command.text)
          DispatchQueue.main.async { [weak self] in
            guard let self, !self.closed else { return }
            self.onIntent?(payload)
          }
        case 9, 10: services.command(command)
        case 11, 12: images.command(command)
        case 13, 14: focus.command(command.op, command.id)
        case 15, 16: shortcuts.command(command)
        case 26...29: transfers.command(command)
        case 24:
          precondition(command.index == 1 && command.text.len == 16)
          let bytes=data(command.text);guard let canvas=views[command.id] as? NativeCanvas else{preconditionFailure("Gesture target is not canvas")}
          canvas.input.configure(NativeMenus.word(bytes,0,8),UInt32(NativeMenus.word(bytes,8,4)),UInt32(NativeMenus.word(bytes,12,4)))
        case 25:precondition(command.text.len == 0);(views[command.id] as? NativeCanvas)?.input.remove()
        case 17...20: menus.command(command)
        case 21...23: NativeWindows.command(host:self, command:command)
        case 8:
          guard let component = components[command.id] else {
            preconditionFailure("Unknown extension")
          }
          component.update(data(command.native_extension.properties))
        case 0: create(command)
        case 1: remove(command.id)
        case 2:
          let text = string(command.text)
          #if os(macOS)
            if let field = views[command.id] as? NSTextField, field.stringValue != text {
              field.stringValue = text
            }
            if let button = views[command.id] as? NSButton { button.title = text }
          #else
            if let field = views[command.id] as? UITextField, field.text != text {
              field.text = text
            }
            if let label = views[command.id] as? UILabel { label.text = text }
            if let button = views[command.id] as? UIButton { button.setTitle(text, for: .normal) }
          #endif
        case 6: (views[command.id] as! NativeVirtualList).setMetrics(command.virtual_info)
        case 7:
          let canvas = views[command.id] as! NativeCanvas
          canvas.drawing.replace(command.drawing)
          #if os(macOS)
            canvas.needsDisplay = true
          #else
            canvas.setNeedsDisplay()
          #endif
        case 5: applyAppearance(command.id, command.appearance)
        case 4:
          guard let view = views[command.id], let parent = view.superview else {
            preconditionFailure("Missing move target")
          }
          #if os(macOS)
            let siblings = parent.subviews.filter { $0 !== view }
            let index = min(Int(command.index), siblings.count)
            if index == 0 {
              parent.addSubview(view, positioned: .below, relativeTo: siblings.first)
            } else {
              parent.addSubview(view, positioned: .above, relativeTo: siblings[index - 1])
            }
          #else
            parent.insertSubview(view, at: min(Int(command.index), parent.subviews.count - 1))
          #endif
        case 3:
          #if os(macOS)
            (views[command.id] as? NSButton)?.state = command.checked != 0 ? .on : .off
          #else
            (views[command.id] as? NativeToggle)?.control.isOn = command.checked != 0
          #endif
        default: preconditionFailure("Unknown Eidos command")
        }
      }
    }
    if enabledDirty {
      updateEnabled()
      enabledDirty = false
    }
    return batch.len
  }
  func layout() { flush() }
  func performLayout() {
    let wasApplying = applying
    applying = true
    defer {
      #if os(macOS)
        if !labelMeasurements.isEmpty { labelMeasurements.removeAll(keepingCapacity: true) }
      #endif
      applying = wasApplying
    }
    let width = intrinsicWidth ?? root.bounds.width
    guard width > 0 else { return }
    var frames = EidosFrames()
    let measure: EidosUiMeasure = { context, id, width, height in
      let host = Unmanaged<EidosHost>.fromOpaque(context!).takeUnretainedValue()
      guard let view = host.views[id] else { return EidosUiSize(width: 0, height: 0) }
      if let component = host.components[id] {
        let size = component.measure(
          CGSize(
            width: width < 0 ? .greatestFiniteMagnitude : CGFloat(width),
            height: height < 0 ? .greatestFiniteMagnitude : CGFloat(height)))
        return EidosUiSize(width: Float(size.width), height: Float(size.height))
      }
      #if os(macOS)
        let size: NSSize
        if let field = view as? NSTextField, !field.isEditable, width >= 0 {
          // AppKit measures with unbounded height, so only width affects this label within a pass.
          let isLabel = host.kinds[id] == 2
          if isLabel, let previous = host.labelMeasurements[id], previous.width == width {
            size = previous.size
          } else {
            size = field.cell!.cellSize(
              forBounds: NSRect(
                x: 0, y: 0, width: CGFloat(width), height: .greatestFiniteMagnitude))
            if isLabel { host.labelMeasurements[id] = (width, size) }
          }
        } else {
          size = view.fittingSize
        }
      #else
        let proposal = CGSize(
          width: width < 0 ? CGFloat.greatestFiniteMagnitude : CGFloat(width),
          height: height < 0 ? CGFloat.greatestFiniteMagnitude : CGFloat(height))
        let size: CGSize
        if host.kinds[id] == 2, let label = view as? UILabel {
          size = host.measurements.size(ofPlainLabel: label, fitting: proposal)
        } else {
          size = view.sizeThatFits(proposal)
        }
      #endif
      return EidosUiSize(width: Float(size.width), height: Float(size.height))
    }
    let context = Unmanaged.passUnretained(self).toOpaque()
    if intrinsicWidth != nil {
      var preferred = EidosUiSize()
      check(eidos_ui_layout_intrinsic(app, Float(width), measure, context, &frames, &preferred))
      guard preferred.height >= 0 else { return }
      preferredSizeDidChange(CGSize(width: width, height: CGFloat(preferred.height)))
    } else {
      check(eidos_ui_layout(app, Float(width), Float(root.bounds.height), measure, context, &frames))
    }
    if let data = frames.data {
      let changes = UnsafeBufferPointer(start: data, count: frames.len)
      for frame in changes { self.frames[frame.id] = frame }
      for frame in changes {
        let parentID = parents[frame.id] ?? -1
        let parentFrame = parentID < 0 ? nil : self.frames[UInt32(parentID)]
        var rect = CGRect(
          x: CGFloat(frame.x - (parentFrame?.x ?? 0)), y: CGFloat(frame.y - (parentFrame?.y ?? 0)),
          width: CGFloat(frame.width), height: CGFloat(frame.height))
        if parentID >= 0, let virtual = views[UInt32(parentID)] as? NativeVirtualList {
          rect.origin.y += virtual.physicalOffset
        }
        views[frame.id]?.frame = rect
        #if !os(macOS)
          if parentID >= 0, kinds[UInt32(parentID)] != 7,
            let scroll = views[UInt32(parentID)] as? UIScrollView
          {
            scroll.contentSize = CGSize(width: rect.maxX, height: rect.maxY)
          }
        #endif
      }
    }
  }
  func reportViewports() -> Bool {
    for (id, view) in views where kinds[id] == 7 {
      let virtual = view as! NativeVirtualList
      #if os(macOS)
        let size = virtual.contentView.bounds.size
      #else
        let size = virtual.bounds.size
      #endif
      if size.width > 0 && size.height > 0 && reportedViewports[id] != size {
        reportedViewports[id] = size
        check(
          eidos_ui_scroll(app, id, virtual.logicalOffset, Float(size.width), Float(size.height)))
        return true
      }
    }
    return false
  }
  func applyAppearance(_ id: UInt32, _ style: EidosAppearance) {
    guard let view = views[id] else { preconditionFailure("Missing appearance target") }
    let previous = appearances[id]
    let wasEnabled = previous == nil || previous!.mask & 128 == 0 || previous!.enabled != 0
    let nowEnabled = style.mask & 128 == 0 || style.enabled != 0
    if wasEnabled != nowEnabled { enabledDirty = true }
    appearances[id] = style
    func has(_ bit: UInt32) -> Bool { style.mask & (1 << bit) != 0 }
    #if os(macOS)
      func color(_ rgba: UInt32) -> NSColor {
        NSColor(
          srgbRed: CGFloat((rgba >> 24) & 255) / 255, green: CGFloat((rgba >> 16) & 255) / 255,
          blue: CGFloat((rgba >> 8) & 255) / 255, alpha: CGFloat(rgba & 255) / 255)
      }
      view.wantsLayer = true
      view.layer?.backgroundColor = has(0) ? color(style.background_rgba).cgColor : nil
      view.layer?.borderColor = has(2) ? color(style.border_rgba).cgColor : NSColor.clear.cgColor
      view.layer?.borderWidth = has(4) ? CGFloat(style.border_width) : 0
      view.layer?.cornerRadius = has(5) ? CGFloat(style.corner_radius) : 0
      view.layer?.masksToBounds = has(5)
      view.alphaValue = has(6) ? CGFloat(style.opacity) : 1
      if let scroll = view as? NSScrollView {
        scroll.drawsBackground = has(0)
        scroll.contentView.drawsBackground = has(0)
        scroll.backgroundColor = has(0) ? color(style.background_rgba) : .controlBackgroundColor
        scroll.contentView.backgroundColor = scroll.backgroundColor
      }
      if let editor = (view as? NativeEditorContainer)?.editorOwner {
        editor.appearance(fontSize: has(3) ? CGFloat(style.font_size) : nil, foreground: has(1) ? color(style.foreground_rgba) : nil)
      }
      if let control = view as? NSControl, let base = defaultFonts[id] {
        control.font =
          has(3) ? NSFont(descriptor: base.fontDescriptor, size: CGFloat(style.font_size)) : base
      }
      if let field = view as? NSTextField {
        field.textColor =
          has(1) ? color(style.foreground_rgba) : (field.isEditable ? .textColor : .labelColor)
        field.isBezeled = (style.mask & 53 != 0) ? false : (defaultBorders[id] ?? false)
        field.drawsBackground = field.isEditable && !has(0)
        if field.isEditable { field.backgroundColor = .textBackgroundColor }
      }
      if let button = view as? NSButton {
        button.contentTintColor = has(1) ? color(style.foreground_rgba) : nil
        button.bezelColor = has(0) ? color(style.background_rgba) : nil
        button.isBordered = (style.mask & 53 != 0) ? false : (defaultBorders[id] ?? true)
        button.bezelStyle = defaultBezels[id] ?? .rounded
        if style.mask & 512 != 0,
          let bezel = NSButton.BezelStyle(rawValue: UInt(style.macos_bezel_style))
        {
          button.bezelStyle = bezel
          button.isBordered = true
        }
      }
    #else
      func color(_ rgba: UInt32) -> UIColor {
        UIColor(
          red: CGFloat((rgba >> 24) & 255) / 255, green: CGFloat((rgba >> 16) & 255) / 255,
          blue: CGFloat((rgba >> 8) & 255) / 255, alpha: CGFloat(rgba & 255) / 255)
      }
      view.backgroundColor = has(0) ? color(style.background_rgba) : nil
      view.layer.borderColor = has(2) ? color(style.border_rgba).cgColor : UIColor.clear.cgColor
      view.layer.borderWidth = has(4) ? CGFloat(style.border_width) : 0
      view.layer.cornerRadius = has(5) ? CGFloat(style.corner_radius) : 0
      view.layer.masksToBounds = has(5) || (defaultClipping[id] ?? false)
      view.alpha = has(6) ? CGFloat(style.opacity) : 1
      if let editor = (view as? NativeEditorTextView)?.editorOwner {
        editor.appearance(fontSize: has(3) ? CGFloat(style.font_size) : nil, foreground: has(1) ? color(style.foreground_rgba) : nil)
      }
      if let label = view as? UILabel {
        // UILabel may retain an opaque backing when nil replaces its clear default.
        label.isOpaque = false
        label.backgroundColor = has(0) ? color(style.background_rgba) : .clear
        label.textColor = has(1) ? color(style.foreground_rgba) : .label
        if let base = defaultFonts[id] {
          label.font =
            has(3)
            ? UIFontMetrics(forTextStyle: .body).scaledFont(
              for: base.withSize(CGFloat(style.font_size)), compatibleWith: view.traitCollection)
            : base
        }
      }
      if let field = view as? UITextField {
        field.borderStyle = style.mask & 53 != 0 ? .none : .roundedRect
        field.textColor = has(1) ? color(style.foreground_rgba) : .label
        if let base = defaultFonts[id] {
          field.font =
            has(3)
            ? UIFontMetrics(forTextStyle: .body).scaledFont(
              for: base.withSize(CGFloat(style.font_size)), compatibleWith: view.traitCollection)
            : base
        }
      }
      if let button = view as? UIButton {
        button.setTitleColor(has(1) ? color(style.foreground_rgba) : nil, for: .normal)
        if let base = defaultFonts[id] {
          button.titleLabel?.font =
            has(3)
            ? UIFontMetrics(forTextStyle: .body).scaledFont(
              for: base.withSize(CGFloat(style.font_size)), compatibleWith: view.traitCollection)
            : base
        }
      }
      if let toggle = view as? NativeToggle {
        toggle.control.onTintColor = has(1) ? color(style.foreground_rgba) : nil
        toggle.label.textColor = has(1) ? color(style.foreground_rgba) : .label
        if let base = defaultFonts[id] {
          toggle.label.font =
            has(3)
            ? UIFontMetrics(forTextStyle: .body).scaledFont(
              for: base.withSize(CGFloat(style.font_size)), compatibleWith: view.traitCollection)
            : base
        }
      }
    #endif
  }
  func updateEnabled() {
    for (id, view) in views {
      var enabled = true
      var current: Int32 = Int32(id)
      while current >= 0 {
        if let style = appearances[UInt32(current)], style.mask & 128 != 0, style.enabled == 0 {
          enabled = false
          break
        }
        current = parents[UInt32(current)] ?? -1
      }
      (view as? NativeEditingEnabled)?.editingEnabled(enabled)
      #if os(macOS)
        (view as? NativeCanvas)?.enabled = enabled
        (view as? BuiltinProgress)?.setAccessibilityEnabled(enabled)
        if let control = view as? NSControl, control.isEnabled != enabled {
          control.isEnabled = enabled
        }
      #else
        if view.isUserInteractionEnabled != enabled { view.isUserInteractionEnabled = enabled }
        if let control = view as? UIControl, control.isEnabled != enabled {
          control.isEnabled = enabled
        }
        if let toggle = view as? NativeToggle, toggle.control.isEnabled != enabled {
          toggle.control.isEnabled = enabled
        }
      #endif
    }
  }
  #if !os(macOS)
    func refreshFonts() {
      guard !closed else { return }
      let preferred = UIFont.preferredFont(
        forTextStyle: .body, compatibleWith: root.traitCollection)
      for (id, view) in views {
        if let label = view as? UILabel {
          defaultFonts[id] = preferred
          label.font = preferred
        }
        if let input = view as? UITextField {
          defaultFonts[id] = preferred
          input.font = preferred
        }
        if let button = view as? UIButton {
          defaultFonts[id] = preferred
          button.titleLabel?.font = preferred
        }
        if let toggle = view as? NativeToggle {
          defaultFonts[id] = preferred
          toggle.label.font = preferred
        }
        if let style = appearances[id] { applyAppearance(id, style) }
      }
      invalidate()
    }
  #endif
  public func invalidate() {
    guard !closed else { return }
    #if !os(macOS)
      measurements.clear()
    #endif
    check(eidos_ui_invalidate_measurements(app))
    layout()
  }
}
#if os(macOS)
  extension EidosHost: NSTextFieldDelegate {
    public func controlTextDidChange(_ notification: Notification) {
      changed(notification.object as AnyObject)
    }
  }
#endif
