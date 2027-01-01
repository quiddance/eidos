import Foundation
#if os(macOS)
import AppKit
#else
import UIKit
#endif

final class NativeShortcuts {
  struct Chord: Hashable { let kind: UInt32; let key: UInt32; let modifiers: UInt32 }
  struct Registration {
    let id: UInt32; let parent: UInt32; let revision: UInt64
    let chord: Chord; let enabled: Bool; let editing: Bool; let label: String
  }
  private final class Invocation {
    let registration: Registration
    weak var origin: NativeView?
    let owner: UInt32
    init(_ registration: Registration, _ view: NativeView, _ owner: UInt32) {
      self.registration = registration; origin = view; self.owner = owner
    }
  }
  private weak var host: EidosHost?
  private var registrations: [UInt32: Registration] = [:]
  private var chords: [Chord: [UInt32]] = [:]
  private var pending: [Invocation] = []
  private var scheduled = false
  private var inFlight = 0
  private var delivering = false
  init(host: EidosHost) { self.host = host }
  func command(_ command: EidosCommand) {
    if command.op == 16 {
      precondition(command.id != 0 && command.text.len == 0 && command.label.len == 0, "Invalid shortcut removal")
      remove(command.id); return
    }
    guard command.index == 1, command.id != 0, command.parent >= 0,
      command.text.len == 28, command.text.data != nil,
      command.label.len > 0, command.label.len <= 256, command.label.data != nil else { preconditionFailure("Invalid shortcut command envelope") }
    let bytes = data(command.text)
    func word(_ offset: Int) -> UInt32 { bytes.withUnsafeBytes { UInt32(littleEndian: $0.loadUnaligned(fromByteOffset: offset, as: UInt32.self)) } }
    let revision = bytes.withUnsafeBytes { UInt64(littleEndian: $0.loadUnaligned(as: UInt64.self)) }
    let kind = word(8), key = word(12), modifiers = word(16), enabled = word(20), editing = word(24)
    guard revision != 0, enabled <= 1, editing <= 1,
      (kind == 1 && key == 0 && modifiers == 0) ||
      (kind == 0 && (32...126).contains(key) && !(65...90).contains(key) && (1...2).contains(modifiers)),
      let label = String(data: data(command.label), encoding: .utf8),
      !label.unicodeScalars.contains(where: { $0.value < 32 || (127...159).contains($0.value) || $0.value == 0x2028 || $0.value == 0x2029 }),
      registrations[command.id] != nil || registrations.count < 1024 else { preconditionFailure("Invalid shortcut registration") }
    remove(command.id)
    let chord = Chord(kind: kind, key: key, modifiers: modifiers)
    registrations[command.id] = Registration(id: command.id, parent: UInt32(command.parent), revision: revision,
      chord: chord, enabled: enabled == 1, editing: editing == 1, label: label)
    chords[chord, default: []].append(command.id); chords[chord]?.sort()
  }
  private func remove(_ id: UInt32) {
    if let previous = registrations.removeValue(forKey: id) {
      chords[previous.chord]?.removeAll { $0 == id }
      if chords[previous.chord]?.isEmpty == true { chords.removeValue(forKey: previous.chord) }
    }
    pending.removeAll { $0.registration.id == id }
  }
  func removedNode(_ id: UInt32) {
    for registration in Array(registrations.values) where registration.parent == id { remove(registration.id) }
  }
  private func state(_ view: NativeView, _ owner: UInt32) -> EidosKeyboardState {
    guard let host else { return .unknown }
    #if os(macOS)
    if let input = view as? NSTextInputClient {
      if input.hasMarkedText() { return .composing }
      if view is NSTextView || view is NSTextField { return .textInput }
    }
    #else
    if let input = view as? UITextInput { return input.markedTextRange == nil ? .textInput : .composing }
    #endif
    if let component = host.components[owner] {
      if view is BuiltinSlider || view is BuiltinChoice { return .navigation }
      return component.keyboardState?() ?? .unknown
    }
    return view === host.root || [3, 5, 11, 15].contains(host.kinds[owner] ?? 0) ? .navigation : .unknown
  }
  private func context() -> (NativeView, UInt32, EidosKeyboardState, [UInt32])? {
    guard let host, !host.closed, !host.applying, !host.pumping else { return nil }
    #if os(macOS)
    guard NSApp.isActive, host.root.window?.isKeyWindow == true else { return nil }
    #else
    guard let window = host.root.window, window.isKeyWindow,
      window.windowScene.map({ $0.activationState == .foregroundActive }) ?? (UIApplication.shared.applicationState == .active) else { return nil }
    #endif
    guard let origin = host.shortcutOrigin() else { return nil }
    let keyboard = state(origin.view, origin.owner)
    guard !host.closed, keyboard != .unknown, keyboard != .composing,
      let currentOrigin = host.shortcutOrigin(), currentOrigin.view === origin.view, currentOrigin.owner == origin.owner else { return nil }
    var path: [UInt32] = []; var current = Int32(origin.owner)
    while current >= 0 {
      let id = UInt32(current)
      guard let view = host.views[id] else { return nil }
      if let style = host.appearances[id], style.mask & 128 != 0, style.enabled == 0 { return nil }
      #if os(macOS)
      if view.isHiddenOrHasHiddenAncestor || view.alphaValue == 0 || (view as? NSControl)?.isEnabled == false { return nil }
      #else
      if view.isHidden || view.alpha == 0 || !view.isUserInteractionEnabled || (view as? UIControl)?.isEnabled == false { return nil }
      #endif
      path.append(id); current = host.parents[id] ?? -1
    }
    var native: NativeView? = origin.view
    while let view = native {
      #if os(macOS)
      if view.isHidden || view.alphaValue == 0 || (view as? NSControl)?.isEnabled == false { return nil }
      #else
      if view.isHidden || view.alpha == 0 || !view.isUserInteractionEnabled || (view as? UIControl)?.isEnabled == false { return nil }
      #endif
      native = view.superview
    }
    return (origin.view, origin.owner, keyboard, path)
  }
  private func winner(_ chord: Chord, _ context: (NativeView, UInt32, EidosKeyboardState, [UInt32])) -> Registration? {
    #if !os(macOS)
    if context.0 is NativeSelectableText, chord.kind == 0, chord.modifiers == 1,
       let key = UnicodeScalar(chord.key), "acvx".unicodeScalars.contains(key) { return nil }
    #endif
    for parent in context.3 {
      for id in chords[chord] ?? [] {
        if let item = registrations[id], item.parent == parent, item.enabled,
          item.editing || context.2 != .textInput { return item }
      }
    }
    return nil
  }
  private func accept(_ chord: Chord, expected: (UInt32, UInt64)? = nil) -> Bool {
    guard pending.count + inFlight < 64, let context = context(), let item = winner(chord, context),
      expected == nil || (expected!.0 == item.id && expected!.1 == item.revision) else { return false }
    pending.append(Invocation(item, context.0, context.1)); resume(); return true
  }
  func resume() {
    guard !pending.isEmpty, !scheduled, !delivering, let host, !host.closed, !host.applying, !host.pumping else { return }
    scheduled = true
    DispatchQueue.main.async { [weak self] in self?.deliver() }
  }
  private func deliver() {
    scheduled = false
    guard let host, !host.closed, !host.applying, !host.pumping else { return }
    delivering = true
    defer { delivering = false; resume() }
    let batch = pending; pending.removeAll(keepingCapacity: true); inFlight = batch.count
    for call in batch {
      inFlight -= 1
      guard !host.closed else { return }
      guard let context = context(), context.0 === call.origin, context.1 == call.owner,
        let current = winner(call.registration.chord, context), current.id == call.registration.id,
        current.revision == call.registration.revision, !host.closed else { continue }
      var bytes = Data()
      for word in [UInt32(1), current.id] { var little = word.littleEndian; bytes.append(withUnsafeBytes(of: &little) { Data($0) }) }
      var revision = current.revision.littleEndian; bytes.append(withUnsafeBytes(of: &revision) { Data($0) })
      bytes.withUnsafeBytes { host.check(eidos_ui_shortcut(host.app, EidosBytes(data: $0.baseAddress!.assumingMemoryBound(to: UInt8.self), len: $0.count))) }
      if !host.closed { host.flush() }
    }
    resume()
  }
  #if os(macOS)
  func handle(_ event: NSEvent) -> Bool {
    guard event.type == .keyDown else { return false }
    let flags = event.modifierFlags.intersection(.deviceIndependentFlagsMask).subtracting([.capsLock, .numericPad])
    if event.keyCode == 53 { return flags.isEmpty && accept(Chord(kind: 1, key: 0, modifiers: 0)) }
    guard flags == [.command] || flags == [.command, .shift],
      let text = event.characters(byApplyingModifiers: []), text.utf8.count == 1,
      let ascii = text.lowercased().utf8.first, (32...126).contains(ascii) else { return false }
    return accept(Chord(kind: 0, key: UInt32(ascii), modifiers: flags.contains(.shift) ? 2 : 1))
  }
  #else
  func keyCommands() -> [UIKeyCommand] {
    guard pending.count + inFlight < 64, let context = context() else { return [] }
    return chords.keys.compactMap { chord in
      guard let item = winner(chord, context) else { return nil }
      let input = chord.kind == 1 ? UIKeyCommand.inputEscape : String(UnicodeScalar(chord.key)!)
      let flags: UIKeyModifierFlags = chord.modifiers == 0 ? [] : chord.modifiers == 1 ? [.command] : [.command, .shift]
      let command = UIKeyCommand(title: item.label, image: nil, action: #selector(EidosHost.performShortcut(_:)), input: input, modifierFlags: flags,
        propertyList: ["id": NSNumber(value: item.id), "revision": NSNumber(value: item.revision)], alternates: [], discoverabilityTitle: item.label, attributes: [], state: .off)
      command.wantsPriorityOverSystemBehavior = item.editing
      command.allowsAutomaticLocalization = false; command.allowsAutomaticMirroring = false
      return command
    }
  }
  private func registration(_ command: UIKeyCommand) -> Registration? {
    guard let payload = command.propertyList as? [String: NSNumber], let id = payload["id"]?.uint32Value,
      let revision = payload["revision"]?.uint64Value, let item = registrations[id], item.revision == revision else { return nil }
    let input = item.chord.kind == 1 ? UIKeyCommand.inputEscape : String(UnicodeScalar(item.chord.key)!)
    let modifiers: UIKeyModifierFlags = item.chord.modifiers == 0 ? [] : item.chord.modifiers == 1 ? [.command] : [.command, .shift]
    guard command.input == input, command.modifierFlags == modifiers else { return nil }
    return item
  }
  func canPerform(_ command: UIKeyCommand) -> Bool {
    guard pending.count + inFlight < 64, let item = registration(command), let context = context() else { return false }
    return winner(item.chord, context)?.id == item.id
  }
  func perform(_ command: UIKeyCommand) -> Bool {
    guard let item = registration(command) else { return false }
    return accept(item.chord, expected: (item.id, item.revision))
  }
  #endif
  func close() { host = nil; registrations.removeAll(); chords.removeAll(); pending.removeAll(); inFlight = 0 }
}
