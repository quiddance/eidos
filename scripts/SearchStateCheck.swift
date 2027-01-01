// Compile with NativeControlReader.swift and SearchSuggestionState.swift.
// Foundation only. No application, field editor or window is created.
import Foundation

@main
enum SearchStateCheck {
  static func main() {
    let revision: [UInt8] = [1, 2, 3, 4, 5, 6, 7, 8]
    func snapshot(_ labels: [String], _ empty: String = "", open: Bool = true) -> SearchSuggestionState {
      var data = Data(revision)
      func append(_ length: Int) {
        var size = UInt32(length).littleEndian
        withUnsafeBytes(of: &size) { data.append(contentsOf: $0) }
      }
      append(labels.count)
      for label in [empty] + labels {
        append(label.utf8.count)
        data.append(contentsOf: label.utf8)
      }
      return SearchSuggestionState(data, open: open)
    }
    var list = snapshot(["京都", "京都"], "No matches")
    precondition(list.requested && list.selected == nil)
    precondition(list.move(1) == 0 && list.move(1) == 1 && list.move(1) == 1)
    precondition(list.event(1) == Data(revision + [1, 0, 0, 0]))
    list.reset()
    precondition(list.selected == nil && list.move(-1) == 1 && list.move(-1) == 0)
    list.dismiss()
    precondition(!list.requested && list.selected == nil && list.move(1) == nil)
    var empty = snapshot([], "No matches")
    precondition(empty.requested && empty.emptyLabel == "No matches" && empty.move(-1) == nil)
    precondition(!snapshot([]).requested && !snapshot(["Hidden"], open: false).requested)
  }
}
