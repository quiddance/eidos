// Resolve only commands opted into by a single-line field. AppKit can also send
// an unmodified editing command directly, without an associated keyDown.
enum FieldKeyRoute: Equatable {
  enum Command { case tab, newline, lineBreak }
  case native, consume, plainTab, submit

  static func resolve(command: Command, keyCode: UInt16?, modifiers: UInt8,
    repeating: Bool, active: Bool, composing: Bool, confirming: Bool,
    tab: Bool, nonrepeatingSubmit: Bool) -> Self {
    guard active, !composing, !confirming else { return .native }
    if command == .tab {
      guard tab, modifiers == 0, keyCode == nil || keyCode == 48 else { return .native }
      return .plainTab
    }
    guard nonrepeatingSubmit else { return .native }
    if keyCode == nil {
      guard command == .newline, modifiers == 0 else { return .native }
    } else {
      guard keyCode == 36 || keyCode == 76 else { return .native }
      if command == .lineBreak && modifiers & 5 == 0 { return .native }
    }
    return repeating ? .consume : .submit
  }
}
