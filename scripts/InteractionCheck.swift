import Foundation

#if os(macOS)
  import AppKit
#else
  import UIKit
#endif

@MainActor func interactionCheck(_ host: EidosHost) async throws {
  if host.views.values.contains(where: { $0 is NativeCanvas }) {
    try await interactionsNativeInputCheck(host)
    print("PASS: native interaction fixture")
    return
  }
  func text(_ view: NativeView) -> String {
    #if os(macOS)
      if let value = view as? NSTextField { return value.stringValue }
      if let value = view as? NSButton { return value.title }
    #else
      if let value = view as? UILabel { return value.text ?? "" }
      if let value = view as? UIButton { return value.title(for: .normal) ?? "" }
    #endif
    return ""
  }
  func has(_ prefix: String) -> Bool { host.views.values.contains { text($0).hasPrefix(prefix) } }
  func require(_ condition: Bool, _ label: String) {
    precondition(condition, label)
    print("INTERACTIONS PASS \(label)")
  }
  func wait(_ label: String, _ condition: () -> Bool) async throws {
    for _ in 0..<100 {
      if condition() { return }
      try await Task.sleep(nanoseconds: 20_000_000)
    }
    print("INTERACTIONS diagnostic wait=\(label) closed=\(host.closed) applying=\(host.applying) pumping=\(host.pumping)")
    for view in host.views.values { let value=text(view);if !value.isEmpty{print("INTERACTIONS label \(value)")} }
    for target in host.transfers.targets.values {print("INTERACTIONS target id=\(target.id) revision=\(target.revision) session=\(target.load?.session ?? 0) active=\(target.load?.active ?? false)")}
    throw NSError(domain: "InteractionCheck", code: 1, userInfo: [NSLocalizedDescriptionKey: label])
  }
  func click(_ label: String) {
    let view = host.views.values.first { text($0) == label }!
    #if os(macOS)
      (view as! NSButton).performClick(nil)
    #else
      (view as! UIButton).sendActions(for: .touchUpInside)
    #endif
  }
  host.flush()
  try await wait("attached normal app") { host.root.window != nil }
  let transfers = host.transfers
  try await wait("real source and target") {
    transfers.sources.count == 1 && transfers.targets.count == 1
  }
  guard let source = transfers.sources.values.first, let target = transfers.targets.values.first
  else { preconditionFailure() }
  require(target.maximum == 16 * 1024 * 1024, "default target retains public maximum")
  require(source.data.text != nil, "real text source registered")
  let directory = FileManager.default.temporaryDirectory.appendingPathComponent(
    "eidos-transfer-check-" + UUID().uuidString, isDirectory: true)
  try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: false)
  defer { try? FileManager.default.removeItem(at: directory) }
  let file = directory.appendingPathComponent("fixture.txt")
  try Data("native transfer bytes".utf8).write(to: file, options: .withoutOverwriting)
  var load = transfers.begin(target)
  require(load != nil, "default target accepts small file with live source")
  #if os(macOS)
    transfers.readURLs([file], target, load!)
  #else
    let provider=NSItemProvider(contentsOf:file)!
    provider.suggestedName="fixture.txt"
    print("INTERACTIONS provider types=\(provider.registeredTypeIdentifiers) name=\(provider.suggestedName ?? "nil")")
    transfers.readProviders([provider], target, load!, text: false)
  #endif
  try await wait("native provider result reaches Rust") { has("Received files: fixture.txt") }
  load = nil
  require(has("Target availability: Some(Ok(())); state: Complete"), "real target completion state")
  click("Share received file")
  try await wait("received bytes become outgoing snapshot") {
    transfers.sources.values.first?.data.files.first?.name == "fixture.txt"
  }
  guard let snapshot = transfers.sources.values.first?.data else { preconditionFailure() }
  require(
    snapshot.files[0].bytes == Data("native transfer bytes".utf8), "shared source bytes exact")
  #if os(macOS)
    let writer = NativeTransfers.Promise(snapshot, snapshot.files[0], transfers.lifetime)
    let promise = NSFilePromiseProvider(fileType: "public.data", delegate: writer)
    let output = directory.appendingPathComponent("promise.txt")
    let error: Error? = await withCheckedContinuation { continuation in
      writer.queue.addOperation {
        writer.filePromiseProvider(promise, writePromiseTo: output) {
          continuation.resume(returning: $0)
        }
      }
    }
    require(
      error == nil && (try? Data(contentsOf: output)) == snapshot.files[0].bytes,
      "native file promise writes bounded snapshot")
    let collision: Error? = await withCheckedContinuation { continuation in
      writer.queue.addOperation {
        writer.filePromiseProvider(promise, writePromiseTo: output) {
          continuation.resume(returning: $0)
        }
      }
    }
    require(collision != nil, "file promise refuses overwrite")
  #else
    let writer = NativeTransfers.ProviderFile(snapshot, snapshot.files[0], transfers.lifetime)
    let copied: Data? = await withCheckedContinuation { continuation in
      _ = writer.provide { url, _, error in
        continuation.resume(
          returning: error == nil ? url.flatMap { try? Data(contentsOf: $0) } : nil)
      }
    }
    require(copied == snapshot.files[0].bytes, "native file provider preserves snapshot")
  #endif
  require(transfers.budget.reserve(16 * 1024 * 1024) != nil, "completion reservation retired")
  var retiringLoad = transfers.begin(target)
  require(retiringLoad != nil, "replacement regression admits first load")
  weak var retiredLoad = retiringLoad
  require(transfers.begin(target) == nil, "replacement waits for active reservation")
  require(target.load == nil, "failed replacement does not retain cancelled load")
  transfers.worker.addOperation { [held = retiringLoad!] in
    transfers.finish(target, held, nil, 5)
  }
  retiringLoad = nil
  try await wait("cancelled worker and queued completion retire") { retiredLoad == nil }
  var retry = transfers.begin(target)
  require(retry != nil, "replacement budget recovers after actual retirement")
  retry?.cancel()
  target.load = nil
  retry = nil

  var readers: [NativeTransferAdmission] = []
  for _ in 0..<16 { readers.append(snapshot.reservation.admit(reader: true)!) }
  require(snapshot.reservation.admit(reader: true) == nil, "provider readers are bounded")
  readers.removeAll()
  require(
    snapshot.reservation.admit(reader: true) != nil, "provider reader retirement restores admission"
  )
  require(!NativeTransferData.name("../escape", export: false), "path name rejected")
  require(!NativeTransferData.name("CON", export: true), "outgoing portable name rejected")
  print("PASS: native interaction fixture")
}
#if !os(macOS)
  @MainActor private enum InteractionAdmission { static var claimed = false }
  @MainActor func interactionCheckCandidate(_ host: EidosHost) async {
    guard !InteractionAdmission.claimed, host.root.window?.isKeyWindow == true else { return }
    InteractionAdmission.claimed = true
    do {
      try await interactionCheck(host)
      exit(0)
    } catch {
      print("INTERACTIONS FAIL \(error)")
      exit(1)
    }
  }
#endif
