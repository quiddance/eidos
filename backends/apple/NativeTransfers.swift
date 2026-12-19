import Foundation
import UniformTypeIdentifiers

#if os(macOS)
  import AppKit
#else
  import UIKit
#endif

final class NativeTransfers: NSObject {
  struct Source { let revision: UInt64, data: NativeTransferData }
  final class Target {
    let id: UInt32, revision: UInt64, kinds: UInt32, count: Int, maximum: Int
    var load: Load?
    init(_ id: UInt32, _ revision: UInt64, _ kinds: UInt32, _ count: Int, _ maximum: Int) {
      self.id = id
      self.revision = revision
      self.kinds = kinds
      self.count = count
      self.maximum = maximum
    }
  }
  final class Load {
    let session: UInt64, reservation: NativeTransferReservation
    private let lock = NSLock()
    private var cancelled = false, handle: FileHandle?, progresses: [Progress] = []
    init(_ session: UInt64, _ reservation: NativeTransferReservation) {
      self.session = session
      self.reservation = reservation
    }
    var active: Bool {
      lock.lock()
      defer { lock.unlock() }
      return !cancelled
    }
    func retain(_ handle: FileHandle) -> Bool {
      lock.lock()
      defer { lock.unlock() }
      if cancelled { return false }
      self.handle = handle
      return true
    }
    func retain(_ progress: Progress) {
      lock.lock()
      let cancel = cancelled
      self.progresses.append(progress)
      lock.unlock()
      if cancel { progress.cancel() }
    }
    func clear() {
      lock.lock()
      handle = nil
      lock.unlock()
    }
    func cancel() {
      lock.lock()
      cancelled = true
      let progresses = self.progresses
      self.progresses = []
      lock.unlock()
      for progress in progresses { progress.cancel() }
    }
  }
  weak var host: EidosHost?
  let budget = NativeTransferBudget()
  let worker = OperationQueue()
  var sources: [UInt32: Source] = [:], targets: [UInt32: Target] = [:]
  var bindings: [UInt32: Binding] = [:]
  let lifetime = NativeTransferLifetime()
  var nextSession: UInt64 = 1, closed = false
  init(_ host: EidosHost) {
    self.host = host
    super.init()
    worker.maxConcurrentOperationCount = 1
    worker.name = "Eidos drop reader"
  }
  func event(
    _ id: UInt32, _ revision: UInt64, _ session: UInt64, _ state: UInt32, _ error: UInt32,
    _ body: Data = Data(), retired: (() -> Void)? = nil
  ) {
    guard !closed, let host, !host.closed else {
      retired?()
      return
    }
    var data = Data()
    func add<T: FixedWidthInteger>(_ value: T) {
      var little = value.littleEndian
      withUnsafeBytes(of: &little) { data.append(contentsOf: $0) }
    }
    add(UInt32(1))
    add(id)
    add(revision)
    add(session)
    add(state)
    add(error)
    data.append(body)
    host.transferEvent(id, data, retired: retired)
  }
  func command(_ command: EidosCommand) {
    let id = command.id
    let op = command.op
    guard id != 0 else { preconditionFailure("Invalid transfer node") }
    if op == 28 || op == 29 {
      precondition(command.text.len == 0)
      if op == 28 {
        sources.removeValue(forKey: id)
      } else {
        targets.removeValue(forKey: id)?.load?.cancel()
      }
      refresh(id)
      return
    }
    precondition(
      command.index == 1 && command.text.len >= 8
        && command.text.len <= NativeTransferData.maximum + 8192 && command.text.data != nil)
    let bytes = Data(bytes: command.text.data!, count: command.text.len)
    let revision = NativeMenus.word(bytes, 0, 8)
    precondition(revision != 0)
    let state: UInt32 = op == 26 ? 3 : 4
    guard host?.kinds[id] != 4, host?.kinds[id] != 12, host?.kinds[id] != 13, host?.kinds[id] != 14 else {
      event(id, revision, 0, state, 1)
      return
    }
    if op == 26 {
      sources.removeValue(forKey: id)
      do {
        sources[id] = Source(
          revision: revision, data: try NativeTransferData.parse(bytes, budget: budget))
        refresh(id)
        event(id, revision, 0, 3, 0)
      } catch NativeTransferFailure.busy {
        refresh(id)
        event(id, revision, 0, 3, 7)
      } catch {
        refresh(id)
        event(id, revision, 0, 3, 3)
      }
    } else {
      precondition(op == 27 && bytes.count == 24)
      let kinds = UInt32(NativeMenus.word(bytes, 8, 4))
      let count = Int(NativeMenus.word(bytes, 12, 4))
      let maximum = NativeMenus.word(bytes, 16, 8)
      precondition(
        kinds > 0 && kinds & ~3 == 0 && count > 0 && count <= 16 && maximum > 0
          && maximum <= UInt64(NativeTransferData.maximum))
      targets.removeValue(forKey: id)?.load?.cancel()
      targets[id] = Target(id, revision, kinds, count, Int(maximum))
      refresh(id)
      event(id, revision, 0, 4, 0)
    }
  }
  func refresh(_ id: UInt32) {
    guard let view = host?.views[id] else { return }
    if sources[id] == nil && targets[id] == nil {
      bindings.removeValue(forKey: id)?.detach()
      return
    }
    if bindings[id] == nil { bindings[id] = Binding(self, id, view) }
    #if os(macOS)
      (host?.root as? HostRootView)?.transfers = self
      host?.root.registerForDraggedTypes(
        [.string, .fileURL]
          + NSFilePromiseReceiver.readableDraggedTypes.map { value -> NSPasteboard.PasteboardType in
            NSPasteboard.PasteboardType(rawValue: value)
          })
    #endif
  }
  func eligible(_ id: UInt32) -> Bool {
    guard !closed, let host, !host.closed, let view = host.views[id], view.window != nil else {
      return false
    }
    var current = Int32(id)
    while current >= 0 {
      guard let candidate = host.views[UInt32(current)] else { return false }
      #if os(macOS)
        if candidate.isHidden || (candidate as? NSControl)?.isEnabled == false { return false }
      #else
        if candidate.isHidden || !candidate.isUserInteractionEnabled
          || (candidate as? UIControl)?.isEnabled == false
        {
          return false
        }
      #endif
      current = host.parents[UInt32(current)] ?? -1
    }
    return true
  }
  func begin(_ target: Target) -> Load? {
    target.load?.cancel()
    target.load = nil
    guard nextSession != 0 else { return nil }
    let session = nextSession
    nextSession &+= 1
    guard let reservation = budget.reserve(target.maximum + 32768, load: true) else {
      event(target.id, target.revision, session, 2, 7)
      return nil
    }
    let load = Load(session, reservation)
    target.load = load
    event(target.id, target.revision, load.session, 0, 0)
    return load
  }
  func finish(_ target: Target, _ load: Load, _ packet: Data?, _ error: UInt32) {
    DispatchQueue.main.async { [weak self] in
      guard let self, !self.closed, load.active, self.targets[target.id] === target,
        target.load === load
      else { return }
      target.load = nil
      if error == 0, let packet, let host = self.host, !host.closed {
        host.transferEvent(target.id, packet, retired: { _ = load.reservation })
      } else {
        self.event(
          target.id, target.revision, load.session, 2, error == 0 ? 6 : error,
          retired: { _ = load.reservation })
      }
    }
  }
  static func add<T: FixedWidthInteger>(_ value: T, to data: inout Data) {
    var little = value.littleEndian
    withUnsafeBytes(of: &little) { data.append(contentsOf: $0) }
  }
  static func packet(_ target: Target, _ load: Load, kind: UInt32, count: Int) -> Data {
    var result = Data()
    result.reserveCapacity(target.maximum + 8192)
    add(UInt32(1), to: &result)
    add(target.id, to: &result)
    add(target.revision, to: &result)
    add(load.session, to: &result)
    add(UInt32(1), to: &result)
    add(UInt32(0), to: &result)
    add(kind, to: &result)
    add(UInt32(count), to: &result)
    return result
  }
  static func append(_ handle: FileHandle, maximum: Int, load: Load, to data: inout Data) throws
    -> Int
  {
    var count = 0
    defer {
      try? handle.close()
      load.clear()
    }
    guard load.retain(handle) else { throw CocoaError(.userCancelled) }
    while load.active {
      let chunk = try handle.read(upToCount: min(16384, maximum - count + 1)) ?? Data()
      if chunk.isEmpty { return count }
      guard chunk.count <= maximum - count else { throw CocoaError(.fileReadTooLarge) }
      data.append(chunk)
      count += chunk.count
    }
    throw CocoaError(.userCancelled)
  }
  static func fileHeader(_ name: String, to data: inout Data) -> Int {
    add(UInt32(name.utf8.count), to: &data)
    let offset = data.count
    add(UInt64(0), to: &data)
    data.append(contentsOf: name.utf8)
    return offset
  }
  static func fileLength(_ count: Int, at offset: Int, in data: inout Data) {
    var length = UInt64(count).littleEndian
    withUnsafeBytes(of: &length) { data.replaceSubrange(offset..<offset + 8, with: $0) }
  }
  func removed(_ id: UInt32) {
    sources.removeValue(forKey: id)
    targets.removeValue(forKey: id)?.load?.cancel()
    bindings.removeValue(forKey: id)?.detach()
  }
  func detach() {
    for target in targets.values {
      target.load?.cancel()
      target.load = nil
    }
  }
  func close() {
    closed = true
    lifetime.cancel()
    detach()
    for binding in bindings.values { binding.detach() }
    bindings.removeAll()
    sources.removeAll()
    targets.removeAll()
    host = nil
  }
}

final class NativeTransferLifetime {
  private let lock = NSLock()
  private var cancelled = false
  var active: Bool {
    lock.lock()
    defer { lock.unlock() }
    return !cancelled
  }
  func cancel() {
    lock.lock()
    cancelled = true
    lock.unlock()
  }
}
