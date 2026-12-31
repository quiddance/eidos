#if os(macOS)
import AppKit

final class NativeSuggestions {
  private weak var host: EidosHost?
  private weak var field: NativeSearch?
  private let id: UInt32
  private var state: SearchSuggestionState
  private let panel = NativeSuggestionPanel()
  private var lastText: String
  private weak var compositionKey: NSEvent?
  private var visible = false
  private var reported = false
  private var generation: UInt64 = 0
  private var refreshPending = false
  private var observation: NSKeyValueObservation?
  private var notices: [NSObjectProtocol] = []

  init(_ host: EidosHost, _ field: NativeSearch, _ command: EidosCommand) {
    self.host = host
    self.field = field
    lastText = field.stringValue
    id = command.id
    state = SearchSuggestionState(data(command.text), open: command.checked != 0)
    panel.didHide = { [weak self] in self?.schedule() }
    attach()
  }

  func attach() {
    observation?.invalidate()
    for token in notices { NotificationCenter.default.removeObserver(token) }
    notices.removeAll()
    hide()
    schedule()
    guard let window = field?.window else { return }
    observation = window.observe(\.firstResponder, options: [.new]) { [weak self] _, _ in
      self?.schedule()
    }
    for name in [NSWindow.didBecomeKeyNotification, NSWindow.didResignKeyNotification,
                 NSWindow.didChangeOcclusionStateNotification, NSWindow.willCloseNotification] {
      notices.append(NotificationCenter.default.addObserver(forName: name, object: window, queue: .main) {
        [weak self] note in
        if note.name == NSWindow.willCloseNotification { self?.hide() }
        else { self?.schedule() }
      })
    }
  }

  func close() {
    host = nil
    field = nil
    attach()
  }

  func update(_ command: EidosCommand) {
    state = SearchSuggestionState(data(command.text), open: command.checked != 0)
    generation &+= 1
    if !state.requested { hide() }
    else { schedule() }
  }

  func edited(marked: Bool, finishing: Bool = false) {
    // Some input methods commit and deliver a command during the same key event.
    if finishing, let event = NSApp.currentEvent, event.type == .keyDown {
      compositionKey = event
    }
    guard let field, marked || finishing || field.stringValue != lastText else { return }
    lastText = field.stringValue
    state.reset()
    if marked { hide() }
    else if visible { panel.select(nil) }
    schedule()
  }

  private func hide() {
    generation &+= 1
    if visible { panel.hide() }
    visible = false
    state.reset()
  }

  func reconcile() {
    if visible || state.requested || reported { schedule() }
  }

  private func schedule() {
    guard !refreshPending, host != nil else { return }
    refreshPending = true
    DispatchQueue.main.async { [weak self] in
      guard let self else { return }
      self.refreshPending = false
      self.refresh()
    }
  }

  func owns(_ editor: NSTextView) -> Bool {
    guard let field, let window = field.window, let host, !host.closed,
      host.views[id] === field, window.firstResponder === editor, field.currentEditor() === editor,
      field.isEnabled, !field.isHiddenOrHasHiddenAncestor, !host.overlays.blocks(id) else { return false }
    return true
  }

  private var ready: Bool {
    guard let field, field.window?.isKeyWindow == true, field.window?.isVisible == true,
          let editor = field.currentEditor() as? NSTextView, owns(editor),
          !editor.hasMarkedText(), host?.isComposingSearch(id) == false else { return false }
    return true
  }

  // Reconcile only after the complete native batch, including enablement and focus.
  func refresh() {
    guard let host, !host.closed, let field else { return }
    if host.pumping || host.applying { schedule(); return }
    // A scroll or screen change can remove the anchor independently of a batch.
    if visible && !panel.isVisible {
      state.dismiss()
      hide()
    }
    if state.requested && ready {
      if !visible || displayed != generation {
        let token = generation
        panel.show(field, labels: state.labels, emptyLabel: state.emptyLabel,
                   selected: state.selected) { [weak self] row in
          guard let self, token == self.generation, self.visible, self.ready,
                self.state.labels.indices.contains(row) else { return }
          self.accept(row)
        }
        displayed = token
        visible = panel.isVisible
        if !visible { state.dismiss() }
      }
    } else if visible {
      state.dismiss()
      hide()
    }
    if reported != visible {
      reported = visible
      send(10, visible ? 1 : 0)
    }
  }
  private var displayed: UInt64?

  private func send(_ kind: UInt32, _ index: Int) {
    guard let host, !host.closed, !host.pumping, !host.applying,
          let field, host.views[id] === field else { return }
    state.event(index).withUnsafeBytes { bytes in
      host.check(eidos_ui_event(host.app, id, kind,
        EidosBytes(data: bytes.bindMemory(to: UInt8.self).baseAddress, len: bytes.count), 0))
    }
    host.flush()
  }

  private func accept(_ row: Int) {
    dismiss()
    send(9, row)
  }

  func dismiss() {
    state.dismiss()
    hide()
    schedule()
  }

  func escape() -> Bool {
    guard ready else { return false }
    dismiss()
    send(11, 0)
    return true
  }

  func command(_ selector: Selector, editor: NSTextView) -> Bool {
    guard ready, owns(editor) else { return false }
    if let key = compositionKey, key === NSApp.currentEvent { return true }
    if selector == #selector(NSResponder.cancelOperation(_:)) { return escape() }
    guard visible, panel.isVisible, displayed == generation else { return false }
    if selector == #selector(NSResponder.insertNewline(_:)) {
      if let row = state.selected { accept(row); return true }
      dismiss()
      return false
    }
    let delta: Int
    if selector == #selector(NSResponder.moveDown(_:)) { delta = 1 }
    else if selector == #selector(NSResponder.moveUp(_:)) { delta = -1 }
    else { return false }
    if let row = state.move(delta) {
      panel.select(row)
      send(8, row)
    }
    return true
  }
}
#endif
