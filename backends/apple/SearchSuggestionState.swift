#if os(macOS)
import Foundation

// The row key stays in Rust. The revision disambiguates repeated labels.
struct SearchSuggestionState {
  let revision: UInt64
  let labels: [String]
  let emptyLabel: String?
  private(set) var requested: Bool
  private(set) var selected: Int?

  init(_ bytes: Data, open: Bool) {
    var reader = NativeControlReader(bytes)
    revision = reader.u64()
    let count = Int(reader.u32())
    precondition(count <= 4096)
    let size = Int(reader.u32())
    emptyLabel = size == 0 ? nil : reader.text(size)
    labels = (0..<count).map { _ in
      let length = Int(reader.u32())
      return reader.text(length)
    }
    reader.end()
    requested = open && (count != 0 || emptyLabel != nil)
  }

  mutating func reset() { selected = nil }
  mutating func dismiss() { requested = false; reset() }
  mutating func move(_ delta: Int) -> Int? {
    guard requested, !labels.isEmpty else { return nil }
    let current = selected ?? (delta > 0 ? -1 : labels.count)
    selected = min(labels.count - 1, max(0, current + delta))
    return selected
  }

  func event(_ index: Int) -> Data {
    var result = Data()
    var version = revision.littleEndian
    var row = UInt32(index).littleEndian
    withUnsafeBytes(of: &version) { result.append(contentsOf: $0) }
    withUnsafeBytes(of: &row) { result.append(contentsOf: $0) }
    return result
  }
}
#endif
