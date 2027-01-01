import Foundation
#if os(macOS)
import AppKit
#else
import UIKit
#endif

final class NativeFocus {
  private weak var host: EidosHost?
  private var owners: [ObjectIdentifier: UInt32] = [:]
  private var pending: (id: UInt32, selectAll: Bool)?
  #if os(macOS)
  var pendingTarget: UInt32? { pending?.id }
  #endif
  private var queued = false
  private var dirty = false
  private var last: [UInt32] = []
  private weak var inputView: NativeView?
  private var customInput: UInt32 = 0
  private var needsDiscovery = true
  private var notifications: [NSObjectProtocol] = []
  #if os(macOS)
  private weak var window: NSWindow?
  private var responderObservation: NSKeyValueObservation?
  #endif
  init(host: EidosHost) {
    self.host = host
    for (id, view) in host.views { owners[ObjectIdentifier(view)] = id }
    for (id, component) in host.components where component.iosInputFocused { customInput = id }
    #if os(macOS)
    let names: [Notification.Name] = [NSControl.textDidBeginEditingNotification,
      NSControl.textDidEndEditingNotification, NSWindow.didBecomeKeyNotification,
      NSWindow.didResignKeyNotification, NSApplication.didBecomeActiveNotification,
      NSApplication.didResignActiveNotification]
    #else
    let names: [Notification.Name] = [UITextField.textDidBeginEditingNotification,
      UITextField.textDidEndEditingNotification, UITextView.textDidBeginEditingNotification,
      UITextView.textDidEndEditingNotification, UIFocusSystem.didUpdateNotification,
      UIWindow.didBecomeKeyNotification, UIWindow.didResignKeyNotification,
      UIApplication.didBecomeActiveNotification, UIApplication.willResignActiveNotification]
    #endif
    for name in names {
      notifications.append(NotificationCenter.default.addObserver(forName: name, object: nil, queue: .main) {
        [weak self] note in self?.notified(note)
      })
    }
    attach()
  }
  func added(_ id: UInt32, _ view: NativeView) { owners[ObjectIdentifier(view)] = id; refresh() }
  func removed(_ id: UInt32, _ view: NativeView) {
    owners.removeValue(forKey: ObjectIdentifier(view))
    cancelPending(id)
    if customInput == id { customInput = 0 }
    refresh()
  }
  func customChanged(_ id: UInt32, _ focused: Bool) {
    if focused { customInput = id } else if customInput == id { customInput = 0 }
    refresh()
  }
  private func notified(_ note: Notification) {
    #if os(macOS)
    host?.projectedInput?.resigned(note)
    #endif
    if let view = note.object as? NativeView, owner(view) != 0 {
      #if os(macOS)
      if note.name == NSControl.textDidBeginEditingNotification { inputView = view }
      #else
      if note.name == UITextField.textDidBeginEditingNotification || note.name == UITextView.textDidBeginEditingNotification { inputView = view }
      else if (note.name == UITextField.textDidEndEditingNotification || note.name == UITextView.textDidEndEditingNotification) && inputView === view { inputView = nil }
      #endif
    }
    refresh()
  }
  func attach() {
    needsDiscovery = true
    #if os(macOS)
    if window !== host?.root.window {
      responderObservation?.invalidate()
      window = host?.root.window
      responderObservation = window?.observe(\.firstResponder, options: [.new]) { [weak self] window, _ in
        // Selecting a label can borrow the field editor without beginning an edit.
        if let editor = window.firstResponder as? NSTextView, editor.isFieldEditor, !editor.isEditable {
          self?.needsDiscovery = true
        }
        self?.refresh()
      }
    }
    #endif
    refresh()
  }
  func command(_ command: EidosCommand) {
    if command.op == 13 {
      if let pending { cancelPending(pending.id) }
      pending = (command.id, command.index == 1)
    }
    refresh()
  }
  func cancelPending(_ id: UInt32) {
    guard pending?.id == id else { return }
    #if os(macOS)
    host?.projectedInput?.cancelInitialFocus()
    #endif
    pending = nil
  }
  func hidden(_ view: NativeView) {
    if let host, let pending, let target = host.views[pending.id] {
      if target === view || target.isDescendant(of: view) { cancelPending(pending.id) }
      #if os(macOS)
      // A projected field is a sibling of the root, outside its logical ancestors.
      if target === host.projectedInput?.field {
        var node: UInt32? = pending.id
        while let id = node {
          if host.views[id] === view { cancelPending(pending.id); break }
          node = host.parents[id].flatMap { UInt32(exactly: $0) }
        }
      }
      #endif
    }
    refresh()
  }
  func refresh() { guard host?.closed == false else { return }; dirty = true; resume() }
  func resume() {
    guard dirty, !queued, let host, !host.closed, !host.applying, !host.pumping else { return }
    queued = true
    DispatchQueue.main.async { [weak self] in
      guard let self else { return }
      self.queued = false
      self.deliver()
    }
  }
  private func owner(_ view: NativeView?) -> UInt32 {
    guard let host else { return 0 }
    var current = view
    while let item = current, item !== host.root {
      if let id = owners[ObjectIdentifier(item)] {
        let kind = host.kinds[id] ?? 0
        return [0, 1, 6, 7, 10].contains(kind) ? 0 : id
      }
      current = item.superview
    }
    return 0
  }
  private func enabled(_ id: UInt32) -> Bool {
    guard let host, host.views[id] != nil else { return false }
    #if os(macOS)
    let projected = host.views[id] === host.projectedInput?.field
    #endif
    var current = Int32(id)
    while current >= 0 {
      #if os(macOS)
      if projected && host.views[UInt32(current)]?.isHiddenOrHasHiddenAncestor == true { return false }
      #endif
      if let style = host.appearances[UInt32(current)], style.mask & 128 != 0, style.enabled == 0 { return false }
      current = host.parents[UInt32(current)] ?? -1
    }
    return true
  }
  private func active() -> Bool {
    guard let host else { return false }
    #if os(macOS)
    return NSApp.isActive && host.root.window?.isKeyWindow == true
    #else
    guard let window = host.root.window, window.isKeyWindow else { return false }
    if let scene = window.windowScene { return scene.activationState == .foregroundActive }
    return UIApplication.shared.applicationState == .active
    #endif
  }
  private func request(_ id: UInt32, selectAll: Bool) {
    guard let host, active(), enabled(id), let view = host.views[id], owner(view) == id else { return }
    if selectAll {
      guard host.kinds[id] == 4 || host.kinds[id] == 17, let window = view.window,
            window === host.root.window else { return }
      // Re-check composition on the delivery turn, including another host's
      // active editor. Repeated requests must select even when focus is unchanged.
      #if os(macOS)
      guard let field = view as? NSTextField, field.isEditable,
            (window.firstResponder as? NSTextInputClient)?.hasMarkedText() != true,
            (field.currentEditor() as? NSTextView)?.hasMarkedText() != true,
            field.currentEditor() != nil || requestNativeFocus(field),
            !host.closed, host.views[id] === field, !field.isHiddenOrHasHiddenAncestor,
            let editor = field.currentEditor() as? NSTextView,
            window.firstResponder === editor, !editor.hasMarkedText() else { return }
      editor.setSelectedRange(NSRange(location: 0, length: editor.string.utf16.count))
      #else
      func composing(_ item: UIView) -> Bool {
        if item.isFirstResponder { return (item as? UITextInput)?.markedTextRange != nil }
        return item.subviews.contains(where: composing)
      }
      guard let field = view as? UITextField, field.markedTextRange == nil,
            !composing(window), requestNativeFocus(field),
            !host.closed, host.views[id] === field, field.isFirstResponder,
            field.markedTextRange == nil else { return }
      field.selectedTextRange = field.textRange(from: field.beginningOfDocument, to: field.endOfDocument)
      #endif
      return
    }
    if let otp = view as? NativeOTP { _ = requestNativeFocus(otp.field); return }
    #if os(macOS)
    guard view.window != nil, !view.isHiddenOrHasHiddenAncestor else { return }
    if view === host.projectedInput?.field && view.window !== host.root.window { return }
    var ancestor: NSView? = view
    while let item = ancestor {
      if let control = item as? NSControl, !control.isEnabled { return }
      ancestor = item.superview
    }
    if let component = host.components[id] { _ = component.requestFocus(); return }
    guard view.acceptsFirstResponder else { return }
    _ = view.window?.makeFirstResponder(view)
    #else
    var ancestor: UIView? = view
    while let item = ancestor {
      if item.isHidden || item.alpha == 0 || !item.isUserInteractionEnabled { return }
      if let control = item as? UIControl, !control.isEnabled { return }
      ancestor = item.superview
    }
    if let component = host.components[id] { _ = component.requestFocus(); return }
    _ = requestNativeFocus(view is NativeToggle ? (view as! NativeToggle).control : view)
    #endif
  }
  private func snapshot() -> [UInt32] {
    guard let host, host.root.window != nil else { return [1, 0, 0] }
    if needsDiscovery {
      needsDiscovery = false
      #if os(macOS)
      let editor = host.root.window?.firstResponder as? NSText
      func discover(_ view: NSView) -> NSView? {
        if let editor, let control = view as? NSControl, control.currentEditor() === editor { return control }
        for child in view.subviews { if let found = discover(child) { return found } }
        return nil
      }
      inputView = discover(host.root)
      if let editor, let field = host.projectedInput?.field, field.currentEditor() === editor,
         field.window === host.root.window, owner(field) != 0 {
        inputView = field
      }
      #else
      func discover(_ view: UIView) -> UIView? {
        if view.isFirstResponder { return view }
        for child in view.subviews { if let found = discover(child) { return found } }
        return nil
      }
      inputView = discover(host.root)
      #endif
    }
    #if os(macOS)
    guard let responder = host.root.window?.firstResponder else { return [1, 0, 0] }
    if let editor = responder as? NSText, editor.isFieldEditor {
      if let field = (editor as? NSTextView)?.delegate as? NSControl,
         field.currentEditor() === editor, owner(field) != 0 { inputView = field }
      let control = inputView as? NSControl
      return [1, control?.currentEditor() === editor ? owner(control) : 0, 0]
    }
    return [1, owner(responder as? NSView), 0]
    #else
    let primary = inputView?.isFirstResponder == true ? owner(inputView)
      : (host.components[customInput]?.iosInputFocused == true ? customInput : 0)
    let navigation = owner(UIFocusSystem.focusSystem(for: host.root)?.focusedItem as? UIView)
    return [1, primary, navigation]
    #endif
  }

  func keyboardOrigin() -> (view: NativeView, owner: UInt32)? {
    guard let host, !host.closed else { return nil }
    let state = snapshot()
    #if os(macOS)
    guard let view = host.root.window?.firstResponder as? NSView else { return nil }
    if let editor = view as? NSText, editor.isFieldEditor {
      return state[1] == 0 ? nil : (view, state[1])
    }
    if let field = host.projectedInput?.field, view === field, owner(field) != 0 {
      return (view, owner(field))
    }
    #else
    let view: UIView?
    if inputView?.isFirstResponder == true { view = inputView }
    else if host.components[customInput]?.iosInputFocused == true { view = host.components[customInput]?.view }
    else { view = UIFocusSystem.focusSystem(for: host.root)?.focusedItem as? UIView }
    guard let view else { return nil }
    #endif
    guard view === host.root || view.isDescendant(of: host.root) else { return nil }
    var current: NativeView? = view
    while let item = current, item !== host.root {
      if let id = owners[ObjectIdentifier(item)] { return (view, id) }
      current = item.superview
    }
    return (view, 0)
  }

  private func deliver() {
    guard dirty, let host, !host.closed, !host.applying, !host.pumping else { return }
    dirty = false
    if let target = pending {
      #if os(macOS)
      if let projection = host.projectedInput, let field = projection.field, host.views[target.id] === field {
        switch projection.initialFocusDecision(enabled: enabled(target.id), selectAll: target.selectAll) {
        case .wait: break
        case .cancel: cancelPending(target.id)
        case .deliver:
          pending = nil
          request(target.id, selectAll: target.selectAll)
          projection.didAttemptFocus()
        }
      } else {
        pending = nil
        request(target.id, selectAll: target.selectAll)
      }
      #else
      pending = nil
      request(target.id, selectAll: target.selectAll)
      #endif
    }
    guard !host.closed, self.host === host else { return }
    let value = snapshot()
    guard !host.closed, self.host === host else { return }
    guard value != last else { return }
    last = value
    var words = value.map { $0.littleEndian }
    words.withUnsafeMutableBytes { bytes in
      host.check(eidos_ui_focus(host.app, EidosBytes(data: bytes.baseAddress!.assumingMemoryBound(to: UInt8.self), len: bytes.count)))
    }
    host.flush()
  }
  func close() {
    #if os(macOS)
    host?.projectedInput?.cancelInitialFocus()
    responderObservation?.invalidate(); responderObservation = nil; window = nil
    #endif
    for token in notifications { NotificationCenter.default.removeObserver(token) }
    notifications.removeAll(); owners.removeAll(); inputView = nil; customInput = 0; pending = nil; host = nil; dirty = false
  }
}

func requestNativeFocus(_ view: NativeView) -> Bool {
  var ancestor: NativeView? = view
  while let item = ancestor {
    #if os(macOS)
    if item.isHidden || (item as? NSControl)?.isEnabled == false { return false }
    #else
    if item.isHidden || item.alpha == 0 || !item.isUserInteractionEnabled || (item as? UIControl)?.isEnabled == false { return false }
    #endif
    ancestor = item.superview
  }
  #if os(macOS)
  guard view.acceptsFirstResponder else { return false }
  return view.window?.makeFirstResponder(view) ?? false
  #else
  if view.canBecomeFirstResponder { return view.becomeFirstResponder() }
  guard view.canBecomeFocused, let system = UIFocusSystem.focusSystem(for: view) else { return false }
  system.requestFocusUpdate(to: view)
  system.updateFocusIfNeeded()
  return view.isFocused
  #endif
}
