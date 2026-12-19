#if os(macOS)
import AppKit
private final class OverlayShield: NSView {
  var dismiss: (() -> Void)?
  override func mouseDown(with event: NSEvent) { dismiss?() }
  override func rightMouseDown(with event: NSEvent) { dismiss?() }
  override func scrollWheel(with event: NSEvent) {}
}
private typealias ContextGesture = NSClickGestureRecognizer
#else
import UIKit
private final class OverlayShield: UIControl {
  var dismiss: (() -> Void)?
  @objc func tap() { dismiss?() }
}
#endif

#if os(macOS)
private final class OverlayPanel: NSPanel {
  var escape: (() -> Void)?
  override func cancelOperation(_ sender: Any?) { escape?() }
}

private final class OverlayPresentation: NSObject, NSPopoverDelegate {
  var dismiss: (() -> Void)?
  private var popover: NSPopover?
  private var sheet: OverlayPanel?
  private var lease: PresentationLease?
  private let content = NSViewController()

  func updateAppearance(_ appearance: NSAppearance?) {
    popover?.appearance = appearance
    sheet?.appearance = appearance
  }

  func open(_ panel: NSView, owner: NSWindow, anchor: NSView?, label: String,
            outside: Bool, kind: UInt32) -> Bool {
    guard owner.isVisible, owner.attachedSheet == nil,
          let claim = PresentationLease.acquire(owner) else { return false }
    lease = claim
    let size = panel.bounds.size
    content.view = NSView(frame: panel.bounds)
    content.view.addSubview(panel)
    panel.frame.origin = .zero
    content.preferredContentSize = size
    if let anchor, kind == 1 {
      let popup = NSPopover()
      popup.appearance = owner.appearance
      popup.contentViewController = content
      popup.behavior = outside ? .transient : .applicationDefined
      popup.delegate = self
      popover = popup
      popup.show(relativeTo: anchor.bounds, of: anchor, preferredEdge: .maxY)
    } else {
      let window = OverlayPanel(contentRect: panel.bounds, styleMask: [.titled], backing: .buffered, defer: false)
      sheet = window
      window.appearance = owner.appearance
      window.title = label
      window.titleVisibility = .hidden
      window.isReleasedWhenClosed = false
      window.contentViewController = content
      window.escape = { [weak self] in self?.dismiss?() }
      owner.beginSheet(window) { [weak self] _ in self?.dismiss?() }
    }
    return true
  }

  func popoverDidClose(_ notification: Notification) { dismiss?() }
  func layout(_ panel: NSView) {
    panel.frame.origin = .zero
    let size = panel.bounds.size
    guard size != content.preferredContentSize else { return }
    content.preferredContentSize = size
    popover?.contentSize = size
    sheet?.setContentSize(size)
  }
  func close() {
    dismiss = nil
    popover?.delegate = nil
    popover?.close()
    if let sheet { sheet.sheetParent?.endSheet(sheet) }
    lease?.release()
  }
}
#else
private final class OverlayPresentation: UIViewController, UIPopoverPresentationControllerDelegate {
  var dismissAction: (() -> Void)?
  var outside = true
  private var lease: PresentationLease?
  private weak var panel: UIView?
  private var height: CGFloat { preferredContentSize.height + 16 }

  func open(_ panel: UIView, owner: UIViewController, anchor: UIView?, label: String,
            outside: Bool, kind: UInt32) -> Bool {
    guard owner.viewIfLoaded?.window != nil, owner.presentedViewController == nil,
          !owner.isBeingDismissed, let claim = PresentationLease.acquire(owner) else { return false }
    lease = claim
    self.panel = panel
    self.outside = outside
    title = label
    preferredContentSize = panel.bounds.size
    isModalInPresentation = !outside
    view.backgroundColor = .systemBackground
    view.addSubview(panel)
    if kind == 1, let anchor {
      modalPresentationStyle = .popover
      popoverPresentationController?.sourceView = anchor
      popoverPresentationController?.sourceRect = anchor.bounds
      popoverPresentationController?.delegate = self
    } else {
      modalPresentationStyle = .formSheet
      presentationController?.delegate = self
    }
    let sheet = popoverPresentationController?.adaptiveSheetPresentationController ?? sheetPresentationController
    if let sheet {
      sheet.detents = [.custom { [weak self] context in
        min(context.maximumDetentValue, self?.height ?? context.maximumDetentValue)
      }]
      sheet.prefersGrabberVisible = outside
      sheet.prefersEdgeAttachedInCompactHeight = true
    }
    owner.present(self, animated: false)
    return true
  }
  func presentationControllerShouldDismiss(_ controller: UIPresentationController) -> Bool { outside }
  func presentationControllerDidDismiss(_ controller: UIPresentationController) { dismissAction?() }
  override func accessibilityPerformEscape() -> Bool {
    dismissAction?()
    return true
  }
  override var keyCommands: [UIKeyCommand]? {
    [UIKeyCommand(input: UIKeyCommand.inputEscape, modifierFlags: [], action: #selector(escape))]
  }
  @objc private func escape() { dismissAction?() }
  override func viewDidLayoutSubviews() {
    super.viewDidLayoutSubviews()
    if let panel { place(panel) }
  }
  private func place(_ panel: UIView) {
    let size = preferredContentSize
    let frame = view.safeAreaLayoutGuide.layoutFrame
    let inset: CGFloat = popoverPresentationController != nil && traitCollection.horizontalSizeClass == .regular ? 0 : 12
    panel.frame = CGRect(x: frame.midX - size.width / 2, y: frame.minY + inset,
                         width: size.width, height: size.height)
    // Keep the Eidos scroll view usable if the keyboard reduces the available height.
    if let scroll = panel.subviews.first(where: { $0 is UIScrollView }) as? UIScrollView {
      let bottom = min(frame.maxY, view.keyboardLayoutGuide.layoutFrame.minY)
      scroll.frame.size.height = min(size.height, max(0, bottom - panel.frame.minY))
    }
  }
  func layout(_ panel: UIView) {
    if preferredContentSize != panel.bounds.size {
      preferredContentSize = panel.bounds.size
      (popoverPresentationController?.adaptiveSheetPresentationController ?? sheetPresentationController)?.invalidateDetents()
    }
    place(panel)
  }
  func close() {
    dismissAction = nil
    if presentingViewController != nil { dismiss(animated: false) }
    lease?.release()
  }
}
#endif

// Each surface is a Taffy column. The native shield sits immediately below it
// and has no layout identity or focus stop of its own.
final class NativeOverlays: NSObject {
  private static let drawer: UInt32 = 5
  private final class Surface {
    let id: UInt32
    let kind: UInt32
    let anchor: Int32
    let shield = OverlayShield()
    let material: NativeView
    let label: String
    let outside: Bool
    var presentation: OverlayPresentation?
    var attempted = false
    weak var restore: NativeView?
    var timer: Timer?
    init(_ command: EidosCommand) {
      label = string(command.label)
      outside = command.checked != 0
      id = command.id
      kind = command.kind
      anchor = command.parent
      #if os(macOS)
        let effect = NSVisualEffectView()
        effect.material = kind == 1 ? .popover : kind == 3 ? .sheet : .windowBackground
        effect.blendingMode = .withinWindow
        effect.autoresizingMask = [.width, .height]
        effect.wantsLayer = true
      #else
        let effect = UIVisualEffectView(effect: UIBlurEffect(style: .systemThickMaterial))
        effect.isUserInteractionEnabled = false
        effect.autoresizingMask = [.flexibleWidth, .flexibleHeight]
      #endif
      material = effect
    }
  }
  private weak var host: EidosHost?
  private var surfaces = [Surface]()
  #if os(macOS)
    func updateAppearance(_ appearance: NSAppearance?) {
      for item in surfaces { item.presentation?.updateAppearance(appearance) }
    }
  #endif
  #if os(macOS)
    private var contexts = [UInt32: ContextGesture]()
  #endif
  private var top: Surface? { surfaces.last { $0.kind != 4 } }
  var hasModal: Bool { top != nil }

  func blocks(_ id: UInt32) -> Bool {
    guard !surfaces.isEmpty, let host else { return false }
    let active = top?.id
    var node = id
    while let parent = host.parents[node], parent > 0 { node = UInt32(parent) }
    if let active, node != 0 { return node != active }
    return surfaces.contains { $0.id == node && $0.kind == 4 }
  }
  private func send(_ id: UInt32, _ kind: UInt32) {
    guard let original = host?.views[id] else { return }
    DispatchQueue.main.async { [weak self, weak original] in
      guard let self, let original, let host = self.host, !host.closed,
        host.views[id] === original else { return }
      if kind == 5 {
        guard self.top?.id == id || self.surfaces.contains(where: { $0.id == id && $0.kind == 4 }) else { return }
      } else if self.blocks(id) { return }
      host.check(eidos_ui_event(host.app, id, kind, EidosBytes(), 0))
      host.flush()
    }
  }
  func escape() -> Bool {
    guard let surface = top else { return false }
    send(surface.id, 5)
    return true
  }
  func bind(_ id: UInt32, _ host: EidosHost) {
    #if os(macOS)
    guard let view = host.views[id], contexts[id] == nil else { return }
    self.host = host
    let gesture = ContextGesture(target: self, action: #selector(context(_:)))
    gesture.buttonMask = 2
    view.addGestureRecognizer(gesture)
    contexts[id] = gesture
    #else
    if let view = host.views[id] { host.menus.bindContext(view, id) }
    #endif
  }
  #if os(macOS)
  @objc private func context(_ gesture: ContextGesture) {
    if let id = contexts.first(where: { $0.value === gesture })?.key { send(id, 6) }
  }
  #endif
  func present(_ command: EidosCommand, _ host: EidosHost) {
    let id = command.id
    guard let panel = host.views[id], let parent = panel.superview else { return }
    self.host = host
    let item = Surface(command)
    let label = string(command.label)
    let toast = item.kind == 4
    let dim = item.kind == 2 || item.kind == 3 || item.kind == Self.drawer
    let shield = item.shield
    if !toast {
      if item.anchor >= 0 { item.restore = host.views[UInt32(item.anchor)] }
      else if let origin = host.shortcutOrigin() { item.restore = host.views[origin.owner] ?? origin.view }
      if command.checked != 0 { shield.dismiss = { [weak self] in self?.send(id, 5) } }
      shield.frame = parent.bounds
    }
    #if os(macOS)
      panel.wantsLayer = true
      (panel as? FlippedView)?.ignoresPointer = toast
      panel.setAccessibilityLabel(label)
      panel.setAccessibilityElement(true)
      panel.setAccessibilityRole(.group)
      panel.addSubview(item.material, positioned: .below, relativeTo: panel.subviews.first)
      if !toast {
        shield.wantsLayer = true
        shield.layer?.backgroundColor = NSColor.black.withAlphaComponent(dim ? 0.24 : 0).cgColor
        shield.setAccessibilityElement(false)
        parent.addSubview(shield, positioned: .below, relativeTo: panel)
        parent.setAccessibilityChildren([panel])
        _ = panel.window?.makeFirstResponder(nil)
      }
    #else
      panel.accessibilityLabel = label
      panel.accessibilityViewIsModal = !toast
      panel.accessibilityElementsHidden = toast
      panel.insertSubview(item.material, at: 0)
      if !toast {
        shield.backgroundColor = UIColor.black.withAlphaComponent(dim ? 0.3 : 0)
        shield.isAccessibilityElement = false
        shield.addTarget(shield, action: #selector(OverlayShield.tap), for: .touchUpInside)
        parent.insertSubview(shield, belowSubview: panel)
        parent.endEditing(true)
      }
    #endif
    surfaces.append(item)
    host.enabledDirty = true
    if toast && command.index > 0 {
      item.timer = Timer.scheduledTimer(withTimeInterval: Double(command.index) / 1000, repeats: false) {
        [weak self] _ in self?.send(id, 5)
      }
    }
    DispatchQueue.main.async { [weak self, weak panel] in
      guard let self, let panel, let host = self.host, !host.closed, host.views[id] === panel else { return }
      if toast {
        #if os(macOS)
          NSAccessibility.post(element: panel, notification: .announcementRequested, userInfo: [.announcement: label, .priority: NSAccessibilityPriorityLevel.medium.rawValue])
        #else
          UIAccessibility.post(notification: .announcement, argument: label)
        #endif
        return
      }
      guard self.top?.id == id else { return }
      // A drawer opens for browsing. Let the user focus search explicitly
      // so the keyboard doesn't obscure the list on phones.
      #if !os(macOS)
        if item.kind == Self.drawer {
          UIAccessibility.post(notification: .screenChanged, argument: panel)
          return
        }
      #endif
      for child in host.views.keys.sorted() where child > id {
        guard let view = host.views[child], view.isDescendant(of: panel) else { continue }
        switch host.kinds[child] {
        case 3, 4, 5, 9, 11, 12, 13, 15, 17, 18: break
        default: continue
        }
        if let component = host.components[child], component.requestFocus() { break }
        let target: NativeView = (view as? NativeOTP)?.field ?? view
        if requestNativeFocus(target) { break }
      }
      #if !os(macOS)
        UIAccessibility.post(notification: .screenChanged, argument: panel)
      #endif
    }
  }
  private func presentNative(_ item: Surface, _ panel: NativeView, _ host: EidosHost) {
    guard !item.attempted, host.managesWindows, item.kind != 4, item.kind != Self.drawer,
      !panel.bounds.isEmpty, let window = host.root.window else { return }
    item.attempted = true
    // An explicitly styled surface retains its own background and clipping.
    guard (host.appearances[item.id]?.mask ?? 0) & 53 == 0 else { return }
    let anchor = item.anchor < 0 ? nil : host.views[UInt32(item.anchor)]
    if item.kind == 1 && anchor?.window == nil { return }
    let presentation = OverlayPresentation()
    let dismiss: () -> Void = { [weak self, weak item] in
      if let item { self?.send(item.id, 5) }
    }
    #if os(macOS)
      let owner = anchor?.window ?? surfaces.last(where: { $0.id < item.id && $0.presentation != nil })
        .flatMap { host.views[$0.id]?.window } ?? window
      presentation.dismiss = dismiss
    #else
      guard let owner = surfaces.last(where: { $0.id < item.id && $0.presentation != nil })?.presentation
        ?? window.rootViewController else { return }
      presentation.dismissAction = dismiss
    #endif
    guard presentation.open(panel, owner: owner, anchor: anchor, label: item.label,
                            outside: item.outside, kind: item.kind) else { return }
    item.presentation = presentation
    item.material.removeFromSuperview()
    item.shield.removeFromSuperview()
    #if os(macOS)
      host.views[0]?.setAccessibilityChildren(nil)
    #endif
  }
  func layout() {
    guard !surfaces.isEmpty, let host else { return }
    // A later keyed insert can append another root child above a modal.
    if let last = surfaces.last(where: { $0.presentation == nil }), let panel = host.views[last.id],
      let parent = panel.superview, parent.subviews.last !== panel {
      for item in surfaces where item.presentation == nil {
        guard let surface = host.views[item.id] else { continue }
        #if os(macOS)
          if item.kind != 4 { parent.addSubview(item.shield, positioned: .above, relativeTo: nil) }
          parent.addSubview(surface, positioned: .above, relativeTo: nil)
        #else
          if item.kind != 4 { parent.bringSubviewToFront(item.shield) }
          parent.bringSubviewToFront(surface)
        #endif
      }
    }
    for item in surfaces {
      if let panel = host.views[item.id] {
        presentNative(item, panel, host)
        if let presentation = item.presentation {
          presentation.layout(panel)
          continue
        }
      }
      guard let panel = host.views[item.id], let parent = panel.superview else { continue }
      item.shield.frame = parent.bounds
      let mask = host.appearances[item.id]?.mask ?? 0
      item.material.isHidden = mask & 1 != 0
      item.material.frame = panel.bounds
      #if os(macOS)
        let layer = panel.layer
        let fill = item.material.layer
        let radius: CGFloat = 12
      #else
        let layer: CALayer? = panel.layer
        let fill: CALayer? = item.material.layer
        let radius: CGFloat = item.kind == 3 ? 28 : 18
      #endif
      if mask & 32 == 0 { layer?.cornerRadius = radius }
      fill?.cornerRadius = layer?.cornerRadius ?? radius
      fill?.masksToBounds = true
      layer?.shadowOpacity = 0.19
      layer?.shadowRadius = 12
      layer?.shadowOffset = CGSize(width: 0, height: 4)
      if item.kind == Self.drawer && !item.attempted && !panel.bounds.isEmpty {
        item.attempted = true
        #if os(macOS)
          let reduceMotion = NSWorkspace.shared.accessibilityDisplayShouldReduceMotion
          let shade = item.shield.layer
        #else
          let reduceMotion = UIAccessibility.isReduceMotionEnabled
          let shade: CALayer? = item.shield.layer
        #endif
        if !reduceMotion {
          let slide = CABasicAnimation(keyPath: "transform.translation.x")
          slide.fromValue = panel.bounds.width
          slide.toValue = 0
          slide.duration = 0.22
          slide.timingFunction = CAMediaTimingFunction(name: .easeOut)
          layer?.add(slide, forKey: "eidos.drawer")
          let fade = CABasicAnimation(keyPath: "opacity")
          fade.fromValue = 0
          fade.toValue = 1
          fade.duration = 0.18
          shade?.add(fade, forKey: "eidos.scrim")
        }
      }
      guard item.kind == 1, item.anchor >= 0,
        let anchor = host.views[UInt32(item.anchor)], let rect = host.frames[item.id],
        let expected = host.frames[UInt32(item.anchor)] else { continue }
      let actual = anchor.convert(anchor.bounds, to: parent)
      let bounds = parent.bounds
      var x = CGFloat(rect.x - expected.x) + actual.minX
      var y = CGFloat(rect.y - expected.y) + actual.minY
      if y < 0 { y = actual.maxY + 8 }
      if y + panel.bounds.height > bounds.height { y = actual.minY - 8 - panel.bounds.height }
      x = max(0, min(x, bounds.width - panel.bounds.width))
      y = max(0, min(y, bounds.height - panel.bounds.height))
      panel.frame.origin = CGPoint(x: x, y: y)
    }
  }
  func remove(_ id: UInt32) {
    #if os(macOS)
      if let gesture = contexts.removeValue(forKey: id) { gesture.view?.removeGestureRecognizer(gesture) }
    #endif
    guard let i = surfaces.firstIndex(where: { $0.id == id }) else { return }
    let restore = top?.id == id
    let item = surfaces.remove(at: i)
    item.presentation?.close()
    item.timer?.invalidate()
    item.shield.removeFromSuperview()
    host?.enabledDirty = true
    guard restore, let host else { return }
    #if os(macOS)
      let children = top.flatMap { host.views[$0.id] }.map { [$0] }
      if item.presentation == nil { host.views[id]?.superview?.setAccessibilityChildren(children) }
    #endif
    let previous = top
    DispatchQueue.main.async { [weak self, weak target = item.restore] in
      guard let self, self.top === previous, let host = self.host, !host.closed,
        let target, target.window != nil else { return }
      _ = requestNativeFocus(target)
      #if !os(macOS)
        UIAccessibility.post(notification: .screenChanged, argument: target)
      #endif
    }
  }
  func close() {
    #if os(macOS)
      for id in Array(contexts.keys) { remove(id) }
    #endif
    for id in surfaces.reversed().map({ $0.id }) { remove(id) }
    host = nil
  }
}
