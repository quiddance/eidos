import Foundation

struct BrowserCommand {
    let opcode: UInt8
    let sequence: UInt64
    let url: String
    init?(_ data: Data) {
        let bytes = Array(data)
        guard bytes.count >= 13, bytes[0] <= 5 else { return nil }
        opcode = bytes[0]
        sequence = (0..<8).reduce(0) { $0 | UInt64(bytes[1 + $1]) << ($1 * 8) }
        let length = (0..<4).reduce(UInt32(0)) { $0 | UInt32(bytes[9 + $1]) << ($1 * 8) }
        guard Int(length) == bytes.count - 13, length <= 1_048_576,
              let value = String(bytes: bytes.dropFirst(13), encoding: .utf8),
              !value.utf8.contains(0),
              opcode == 1 || value.isEmpty else { return nil }
        url = value
    }
}

struct BrowserCommands {
    private var sequence: UInt64?
    private var pending: BrowserCommand?
    mutating func accept(_ command: BrowserCommand) -> Bool {
        if let sequence, command.sequence <= sequence { return false }
        sequence = command.sequence
        pending = command.opcode == 0 ? nil : command
        return true
    }
    mutating func take() -> BrowserCommand? {
        defer { pending = nil }
        return pending
    }
}
