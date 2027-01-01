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

// Resolve a position without changing the selection. Disabled cells
// still occupy their slots, so vertical movement stays in the same column.
enum GridKeyRoute {
  static func destination(_ code: UInt16, from index: Int, columns: Int, count: Int,
    enabled: (Int) -> Bool) -> Int? {
    guard columns > 0, (0..<count).contains(index) else { return nil }
    let step: Int
    var candidate: Int
    switch code {
    case 115: step = 1; candidate = 0
    case 119: step = -1; candidate = count - 1
    case 123: step = -1; candidate = index - 1
    case 124: step = 1; candidate = index + 1
    case 125: step = columns; candidate = index + columns
    case 126: step = -columns; candidate = index - columns
    default: return nil
    }
    while (0..<count).contains(candidate) {
      if (code == 123 || code == 124) && index / columns != candidate / columns { break }
      if enabled(candidate) { return candidate }
      candidate += step
    }
    return nil
  }
}
