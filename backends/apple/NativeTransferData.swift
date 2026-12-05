import Foundation

enum NativeTransferFailure: Error { case busy }
final class NativeTransferBudget {
  private let lock = NSLock()
  private var retained = 0, loads = 0, readers = 0, representations = 0
  func reserve(_ count: Int, load: Bool = false) -> NativeTransferReservation? {
    lock.lock()
    defer { lock.unlock() }
    guard count >= 0, count <= 32 * 1024 * 1024 - retained, !load || loads < 16 else { return nil }
    retained += count
    if load { loads += 1 }
    return NativeTransferReservation(self, count, load)
  }
  func admit(reader: Bool) -> NativeTransferAdmission? {
    lock.lock()
    defer { lock.unlock() }
    if reader {
      guard readers < 16 else { return nil }
      readers += 1
    } else {
      guard representations < 64 else { return nil }
      representations += 1
    }
    return NativeTransferAdmission(self, reader)
  }
  fileprivate func retireAdmission(_ reader: Bool) {
    lock.lock()
    if reader { readers -= 1 } else { representations -= 1 }
    lock.unlock()
  }
  fileprivate func release(_ count: Int, _ load: Bool) {
    lock.lock()
    retained -= count
    if load { loads -= 1 }
    lock.unlock()
  }
}
final class NativeTransferAdmission {
  private let budget: NativeTransferBudget, reader: Bool
  init(_ budget: NativeTransferBudget, _ reader: Bool) {
    self.budget = budget
    self.reader = reader
  }
  deinit { budget.retireAdmission(reader) }
}
final class NativeTransferReservation {
  private let budget: NativeTransferBudget, count: Int, load: Bool
  init(_ budget: NativeTransferBudget, _ count: Int, _ load: Bool) {
    self.budget = budget
    self.count = count
    self.load = load
  }
  func admit(reader: Bool) -> NativeTransferAdmission? { budget.admit(reader: reader) }
  deinit { budget.release(count, load) }
}
struct NativeTransferFile { let name: String, bytes: Data }
final class NativeTransferData {
  static let maximum = 16 * 1024 * 1024, textMaximum = 1024 * 1024
  let text: String?, files: [NativeTransferFile]
  let reservation: NativeTransferReservation
  init(text: String?, files: [NativeTransferFile], reservation: NativeTransferReservation) {
    self.text = text
    self.files = files
    self.reservation = reservation
  }
  static func name(_ value: String, export: Bool) -> Bool {
    guard value.utf8.prefix(256).count <= 255, FileDialogs.nameValid(value, export: export),
      value.unicodeScalars.allSatisfy({
        $0.value >= 32 && !((127...159).contains($0.value)) && $0.value != 0x2028
          && $0.value != 0x2029
      })
    else { return false }
    return true
  }
  static func parse(_ bytes: Data, budget: NativeTransferBudget) throws -> NativeTransferData {
    var offset = 8
    func integer(_ count: Int) throws -> UInt64 {
      guard offset <= bytes.count - count else { throw CocoaError(.coderReadCorrupt) }
      defer { offset += count }
      return NativeMenus.word(bytes, offset, count)
    }
    let kind = try integer(4)
    let count = try integer(4)
    if kind == 1 {
      guard count == 1 else { throw CocoaError(.coderReadCorrupt) }
      let length = Int(try integer(4))
      guard length <= textMaximum, offset + length == bytes.count else {
        throw CocoaError(.fileReadTooLarge)
      }
      guard let reservation = budget.reserve(length) else { throw NativeTransferFailure.busy }
      guard let text = String(data: bytes.subdata(in: offset..<bytes.count), encoding: .utf8),
        !text.contains("\0")
      else { throw CocoaError(.coderReadCorrupt) }
      return NativeTransferData(text: text, files: [], reservation: reservation)
    }
    guard kind == 2, count > 0, count <= 16 else { throw CocoaError(.coderReadCorrupt) }
    var slices: [(String, Range<Int>)] = []
    var total = 0
    for _ in 0..<count {
      let length = Int(try integer(4))
      let size = try integer(8)
      guard length > 0, length <= 255, size <= UInt64(maximum - total),
        offset <= bytes.count - length
      else { throw CocoaError(.coderReadCorrupt) }
      guard let title = String(data: bytes.subdata(in: offset..<offset + length), encoding: .utf8),
        name(title, export: true)
      else { throw CocoaError(.coderReadCorrupt) }
      offset += length
      guard size <= UInt64(bytes.count - offset) else { throw CocoaError(.coderReadCorrupt) }
      slices.append((title, offset..<offset + Int(size)))
      offset += Int(size)
      total += Int(size)
    }
    guard offset == bytes.count else { throw CocoaError(.fileReadTooLarge) }
    guard let reservation = budget.reserve(total) else { throw NativeTransferFailure.busy }
    return NativeTransferData(
      text: nil,
      files: slices.map { NativeTransferFile(name: $0.0, bytes: bytes.subdata(in: $0.1)) },
      reservation: reservation)
  }
}
