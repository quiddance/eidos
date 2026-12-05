import Foundation

// Native input enters Rust only after the host releases its borrowed update batch.
final class NativeInteractionEvents {
  private weak var host: EidosHost?
  private struct Event {
    let channel: UInt32, node: UInt32, bytes: Data
    let retired: (() -> Void)?
    var phase: UInt32 {
      channel == 0
        ? UInt32(NativeMenus.word(bytes, 8, 4))
        : channel == 1 ? UInt32(NativeMenus.word(bytes, 20, 4)) : 0
    }
    var contact: UInt64 {
      channel == 0
        ? NativeMenus.word(bytes, 16, 8) : channel == 1 ? NativeMenus.word(bytes, 16, 4) : 0
    }
    var key: String { "\(channel):\(node):\(contact)" }
    var stream: Bool { channel == 0 && phase <= 3 || channel == 1 && contact != 0 }
  }
  private var pending: [Event] = []
  private var admitted: Set<String> = []
  private var inputCount = 0
  private var scheduled = false, delivering = false
  init(_ host: EidosHost) { self.host = host }
  func send(_ channel: UInt32, _ node: UInt32, _ bytes: Data, retired: (() -> Void)? = nil) {
    guard let host, !host.closed else {
      retired?()
      return
    }
    let event = Event(channel: channel, node: node, bytes: bytes, retired: retired)
    if channel < 2 {
      if event.stream {
        if event.phase == 0 {
          guard !admitted.contains(event.key), inputCount + admitted.count + 2 <= 256 else {
            return
          }
          admitted.insert(event.key)
        } else {
          guard admitted.contains(event.key) else { return }
        }
        if event.phase >= 2 { admitted.remove(event.key) }
      }
      if event.phase == 1 || !event.stream,
        let index = pending.firstIndex(where: {
          $0.channel == channel && $0.node == node && $0.contact == event.contact
            && $0.phase == event.phase
        })
      {
        pending.remove(at: index)
        inputCount -= 1
      }
      if !event.stream || event.phase == 1 {
        guard inputCount + admitted.count < 256 else { return }
      }
      inputCount += 1
    } else if bytes.count >= 32, NativeMenus.word(bytes, 24, 4) >= 3 {
      pending.removeAll {
        $0.channel == channel && $0.node == node
          && NativeMenus.word($0.bytes, 24, 4) == NativeMenus.word(bytes, 24, 4)
      }
    }
    pending.append(event)
    resume()
  }
  func resume() {
    guard !pending.isEmpty, !scheduled, !delivering, let host, !host.closed, !host.applying,
      !host.pumping
    else { return }
    scheduled = true
    DispatchQueue.main.async { [weak self] in
      guard let self else { return }
      self.scheduled = false
      guard let host = self.host, !host.closed, !host.applying, !host.pumping else { return }
      self.delivering = true
      defer {
        self.delivering = false
        self.resume()
      }
      while !self.pending.isEmpty && !host.closed && !host.applying && !host.pumping {
        let event = self.pending.removeFirst()
        if event.channel < 2 { self.inputCount -= 1 }
        self.deliver(event.channel, event.node, event.bytes)
        event.retired?()
      }
    }
  }
  private func deliver(_ channel: UInt32, _ node: UInt32, _ bytes: Data) {
    guard let host, !host.closed, host.views[node] != nil else { return }
    bytes.withUnsafeBytes { raw in
      let payload = EidosBytes(data: raw.bindMemory(to: UInt8.self).baseAddress, len: raw.count)
      switch channel {
      case 0: host.check(eidos_ui_pointer_v2(host.app, payload))
      case 1: host.check(eidos_ui_gesture(host.app, payload))
      default: host.check(eidos_ui_transfer(host.app, payload))
      }
    }
    if !host.closed { host.flush() }
  }
  func removed(_ id: UInt32) {
    pending.removeAll { event in
      guard event.node == id else { return false }
      if event.channel < 2 { inputCount -= 1 }
      event.retired?()
      return true
    }
    admitted = admitted.filter { !$0.hasPrefix("0:\(id):") && !$0.hasPrefix("1:\(id):") }
  }
  func close() {
    let work = pending
    pending.removeAll()
    for event in work { event.retired?() }
    admitted.removeAll()
    inputCount = 0
    host = nil
  }
}
