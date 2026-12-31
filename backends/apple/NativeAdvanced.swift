#if os(macOS)
import AppKit
final class NativeSearch: NSSearchField {
  weak var suggestions: NativeSuggestions?
  override func viewDidMoveToWindow() {
    super.viewDidMoveToWindow()
    suggestions?.attach()
  }
  var arrows: NativeArrows?
}
#else
import UIKit
final class NativeSearch: UISearchTextField {
  var arrows: NativeArrows?
  override var keyCommands: [UIKeyCommand]? {
    (arrows?.commands() ?? []) + (super.keyCommands ?? [])
  }
  @objc func navigateResult(_ command: UIKeyCommand) { arrows?.perform(command) }
}
#endif

// Keep arrow handling local to the first responder. An unbound search field
// keeps the platform's editing commands, including cursor navigation.
final class NativeArrows {
  private weak var host: EidosHost?
  private weak var view: NativeView?
  let id: UInt32
  let mask: UInt32
  init(_ host: EidosHost, _ command: EidosCommand) {
    self.host = host
    id = command.id
    view = host.views[id]
    mask = command.index
    (view as? NativeSearch)?.arrows = self
    (view as? NativeButton)?.arrows = self
  }

  private var active: Bool {
    guard let host, !host.closed, let view, host.views[id] === view,
      view.window != nil, !host.overlays.blocks(id) else { return false }
    #if os(macOS)
      guard !view.isHiddenOrHasHiddenAncestor, (view as? NSControl)?.isEnabled == true else { return false }
      if let search = view as? NativeSearch {
        guard let editor = search.currentEditor() as? NSTextView else { return false }
        return editor === view.window?.firstResponder && !editor.hasMarkedText()
      }
      return view.window?.firstResponder === view
    #else
      guard view.isUserInteractionEnabled, (view as? UIControl)?.isEnabled == true else { return false }
      if let search = view as? NativeSearch {
        return search.isFirstResponder && search.markedTextRange == nil
      }
      return view.isFirstResponder || view.isFocused
    #endif
  }

  func send(_ direction: UInt8) -> Bool {
    guard mask & UInt32(direction) != 0, active, let host,
      !host.applying, !host.pumping else { return false }
    host.check(eidos_ui_event(host.app, id, 7, EidosBytes(), direction))
    host.flush()
    return true
  }
  #if os(macOS)
    func handle(_ event: NSEvent) -> Bool {
      guard event.type == .keyDown, event.modifierFlags.intersection([.command, .control, .option, .shift]).isEmpty else { return false }
      switch event.keyCode {
      case 126: return send(1)
      case 125: return send(2)
      case 123: return send(4)
      case 124: return send(8)
      default: return false
      }
    }
  #else
    private static let directions: [(String, UInt8)] = [
      (UIKeyCommand.inputUpArrow, 1), (UIKeyCommand.inputDownArrow, 2),
      (UIKeyCommand.inputLeftArrow, 4), (UIKeyCommand.inputRightArrow, 8)
    ]
    func commands() -> [UIKeyCommand] {
      guard active else { return [] }
      return Self.directions.compactMap { input, bit in
        guard mask & UInt32(bit) != 0 else { return nil }
        let command = UIKeyCommand(input: input, modifierFlags: [], action: #selector(NativeSearch.navigateResult(_:)))
        command.wantsPriorityOverSystemBehavior = true
        return command
      }
    }
    func perform(_ command: UIKeyCommand) {
      guard command.modifierFlags.isEmpty, let item = Self.directions.first(where: { $0.0 == command.input }) else { return }
      _ = send(item.1)
    }
  #endif
}

extension NativeButton {
  func applyItemInfo(_ command: EidosCommand) {
    let name = string(command.label)
    #if os(macOS)
      setAccessibilityLabel(name)
      if command.index == 2 { setAccessibilityExpanded(command.checked != 0) }
    #else
      accessibilityLabel = name
      if #available(iOS 18.0, *) {
        accessibilityExpandedStatus = command.index == 2 ? (command.checked != 0 ? .expanded : .collapsed) : .unsupported
      } else {
        accessibilityValue = command.index == 2 ? (command.checked != 0 ? "Expanded" : "Collapsed") : nil
      }
    #endif
  }
}
