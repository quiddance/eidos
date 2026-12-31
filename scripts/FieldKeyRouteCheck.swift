// swiftc backends/apple/FieldKeyRoute.swift scripts/FieldKeyRouteCheck.swift -o /tmp/field-key-check
@main
enum FieldKeyRouteCheck {
  static func main() {
    func route(_ command: FieldKeyRoute.Command, _ code: UInt16?, _ flags: UInt8 = 0,
               repeatKey: Bool = false, active: Bool = true, marked: Bool = false,
               confirming: Bool = false, enabled: Bool = true) -> FieldKeyRoute {
      FieldKeyRoute.resolve(command: command, keyCode: code, modifiers: flags,
        repeating: repeatKey, active: active, composing: marked, confirming: confirming,
        tab: enabled, nonrepeatingSubmit: enabled)
    }
    precondition(route(.tab, 48) == .plainTab && route(.tab, nil) == .plainTab)
    precondition(route(.tab, 48, enabled: false) == .native && route(.tab, 36) == .native)
    for flags in UInt8(1)...15 { precondition(route(.tab, 48, flags) == .native) }
    for code: UInt16 in [36, 76] {
      precondition(route(.newline, code) == .submit && route(.lineBreak, code, 4) == .submit)
      precondition(route(.lineBreak, code, 1) == .submit)
      precondition(route(.newline, code, repeatKey: true) == .consume)
      precondition(route(.lineBreak, code, 4, repeatKey: true) == .consume)
      precondition(route(.newline, code, enabled: false) == .native)
    }
    for (command, key) in [(FieldKeyRoute.Command.tab, UInt16(48)), (.newline, 36)] {
      precondition(route(command, key, active: false) == .native)
      precondition(route(command, key, marked: true) == .native)
      precondition(route(command, key, confirming: true) == .native)
    }
  }
}
