@MainActor
func checkGallery(_ controller: ViewController) async {
  let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
  let status = documents.appendingPathComponent("gallery-STATUS_NONCE")
  func report(_ message: String) {
    try! "\(getpid()) \(message)".write(to: status, atomically: true, encoding: .utf8)
  }
  func views(_ root: UIView) -> [UIView] {
    [root] + root.subviews.flatMap(views)
  }
  var stage = 0
  var last = ""
  while true {
    let mounted = views(controller.host.root).filter { !$0.bounds.isEmpty && !$0.isHidden }
    let labels = mounted.compactMap { ($0 as? UILabel)?.text }
    let buttons = mounted.compactMap { $0 as? UIButton }
    func tap(_ name: String) -> Bool {
      guard let button = buttons.first(where: { ($0.title(for: .normal) == name || $0.accessibilityLabel == name) && $0.isEnabled }) else {
        return false
      }
      button.sendActions(for: .touchUpInside)
      return true
    }
    switch stage {
    case 0 where labels.contains("Welcome"):
      if tap("Counter") { stage = 2 }
      else if tap("Open library") { stage = 1 }
    case 1 where tap("Counter"): stage = 2
    case 2 where labels.contains("Preview 2 · 8") && tap("Busy"): stage = 3
    case 3 where labels.contains("Preview 6 · 8"):
      if let action = buttons.first(where: { $0.accessibilityLabel == "Increment" && $0.bounds.height >= 44 }) {
        action.isHighlighted = true
        stage = 8
      }
    case 8 where labels.contains("Pressed"):
      buttons.first(where: { $0.accessibilityLabel == "Increment" })?.isHighlighted = false
      if tap("Increment") { stage = 4 }
    case 4 where labels.contains("Preview 7 · 8"):
      report("edit")
      stage = 5
    case 5 where labels.contains("Changed 7 · 8") && tap("Increment"): stage = 6
    case 6 where labels.contains("Changed 8 · 8"):
      report("tokens")
      stage = 7
    case 7 where labels.contains("Changed 8 · 18"):
      report("pass")
      return
    default:
      let state = "stage \(stage) labels \(labels) buttons \(buttons.compactMap { $0.currentTitle })"
      if stage != 5 && stage != 7 && last != state {
        report(state)
        last = state
      }
    }
    try? await Task.sleep(nanoseconds: 100_000_000)
  }
}
