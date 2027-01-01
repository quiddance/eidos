import Foundation

struct NativeControlReader {
  let bytes: Data
  var offset = 0
  init(_ bytes: Data) { precondition(bytes.count <= 1_048_576); self.bytes = bytes }
  mutating func u32() -> UInt32 {
    precondition(offset + 4 <= bytes.count, "Truncated control properties")
    defer { offset += 4 }
    return UInt32(littleEndian: bytes.withUnsafeBytes { $0.loadUnaligned(fromByteOffset: offset, as: UInt32.self) })
  }
  mutating func u64() -> UInt64 {
    precondition(offset + 8 <= bytes.count, "Truncated control properties")
    defer { offset += 8 }
    return UInt64(littleEndian: bytes.withUnsafeBytes { $0.loadUnaligned(fromByteOffset: offset, as: UInt64.self) })
  }
  mutating func number() -> Double { Double(bitPattern: u64()) }
  mutating func text(_ count: Int) -> String {
    precondition(count <= bytes.count - offset, "Truncated control text")
    defer { offset += count }
    guard let value = String(data: bytes.subdata(in: offset..<(offset + count)), encoding: .utf8), !value.contains("\0") else {
      preconditionFailure("Invalid control UTF-8")
    }
    return value
  }
  func end() { precondition(offset == bytes.count, "Trailing control properties") }
}
