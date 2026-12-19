import Foundation
import UniformTypeIdentifiers
#if os(macOS)
  import AppKit
#else
  import UIKit
#endif

final class FileDialogs: NSObject {
  static let limit = 16 * 1024 * 1024
  func updateAppearance() {
    guard let host else { return }
    #if os(macOS)
      current?.panel?.appearance = host.root.appearance
    #else
      current?.picker?.overrideUserInterfaceStyle = host.root.overrideUserInterfaceStyle
    #endif
  }

  private weak var host: EidosHost?
  private let worker = DispatchQueue(label: "dev.eidos.files")
  private var current: Request?
  private var closed = false
  private let reply: (UInt32, UInt32, Data) -> Void

  private final class Request {
    let id: UInt32
    let kind: UInt32
    let maximum: Int
    var lease: PresentationLease?
    let bytes: Data
    private let lock = NSLock()
    private var cancelled = false
    private var file: FileHandle?
    let coordinator = NSFileCoordinator()
    var awaiting = true
    var temporary: URL?
    #if os(macOS)
      var panel: NSSavePanel?
    #else
      var picker: UIDocumentPickerViewController?
      var retiring = false
    #endif
    init(_ id: UInt32, _ kind: UInt32, _ maximum: Int, _ bytes: Data) {
      self.id = id; self.kind = kind; self.maximum = maximum; self.bytes = bytes
    }
    var active: Bool { lock.lock(); defer { lock.unlock() }; return !cancelled }
    func open(_ handle: FileHandle) -> Bool {
      lock.lock(); defer { lock.unlock() }
      guard !cancelled else { return false }
      file = handle
      return true
    }
    func release(_ handle: FileHandle) {
      lock.lock(); if file === handle { file = nil }; lock.unlock()
    }
    func cancel() {
      lock.lock(); cancelled = true; let handle = file; file = nil; lock.unlock()
      coordinator.cancel()
      try? handle?.close()
    }
  }

  init(host: EidosHost, reply: @escaping (UInt32, UInt32, Data) -> Void) {
    self.host = host; self.reply = reply
  }
  var available: Bool {
    guard !closed, let host, !host.closed else { return false }
    #if os(macOS)
      return host.root.window != nil && host.root.window?.attachedSheet == nil
    #else
      return owner?.presentedViewController == nil && owner != nil
    #endif
  }
  #if !os(macOS)
    private var owner: UIViewController? {
      guard let root = host?.root, root.window != nil else { return nil }
      var responder: UIResponder? = root
      while let next = responder {
        if let controller = next as? UIViewController {
          return controller
        }
        responder = next.next
      }
      return nil
    }
  #endif
  static func nameValid(_ name: String, export: Bool) -> Bool {
    guard (1...255).contains(name.utf8.count), name != ".", name != "..", !name.contains("\0"),
      !name.contains("/"), !name.contains("\\") else { return false }
    if !export { return true }
    guard name != ".", name != "..", !name.hasSuffix("."), !name.hasSuffix(" "),
      !name.unicodeScalars.contains(where: { CharacterSet.controlCharacters.contains($0) }),
      !name.contains(where: { ":*?\"<>|".contains($0) }) else { return false }
    let stem = name.split(separator: ".", omittingEmptySubsequences: false)[0].uppercased()
    if ["CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$"].contains(stem) { return false }
    return !["COM", "LPT"].contains { prefix in
      stem.hasPrefix(prefix) && ["1","2","3","4","5","6","7","8","9","¹","²","³"].contains(String(stem.dropFirst(3)))
    }
  }
  private static func integer(_ data: Data) -> Int? {
    guard data.count >= 4 else { return nil }
    return data.prefix(4).enumerated().reduce(0) { $0 | (Int($1.element) << (8 * $1.offset)) }
  }
  static func exportOperand(_ data: Data) -> (String, Data)? {
    guard let count = integer(data), (1...255).contains(count), data.count >= 4 + count,
      data.count - 4 - count <= limit,
      let name = String(data: data.subdata(in: 4..<(4 + count)), encoding: .utf8),
      nameValid(name, export: true) else { return nil }
    return (name, data.subdata(in: (4 + count)..<data.count))
  }
  static func read(_ url: URL, maximum: Int, active: @escaping () -> Bool = { true },
    coordinator: NSFileCoordinator = NSFileCoordinator(),
    opened: @escaping (FileHandle) -> Bool = { _ in true },
    released: @escaping (FileHandle) -> Void = { _ in }) throws -> Data {
    let name = url.lastPathComponent
    guard nameValid(name, export: false) else { throw CocoaError(.fileReadCorruptFile) }
    let access = url.startAccessingSecurityScopedResource()
    defer { if access { url.stopAccessingSecurityScopedResource() } }
    var output: Data?
    var failure: Error?
    var coordination: NSError?
    coordinator.coordinate(readingItemAt: url, options: [], error: &coordination) { selected in
      do {
        let handle = try FileHandle(forReadingFrom: selected)
        defer { released(handle); try? handle.close() }
        guard opened(handle), active() else { throw CocoaError(.userCancelled) }
        var bytes = Data()
        while let part = try handle.read(upToCount: min(65_536, maximum + 1 - bytes.count)), !part.isEmpty {
          guard active() else { throw CocoaError(.userCancelled) }
          bytes.append(part)
          if bytes.count > maximum { throw CocoaError(.fileReadTooLarge) }
        }
        var length = UInt32(name.utf8.count).littleEndian
        var result = withUnsafeBytes(of: &length) { Data($0) }
        result.append(contentsOf: name.utf8); result.append(bytes)
        output = result
      } catch { failure = error }
    }
    if let failure { throw failure }
    if let coordination { throw coordination }
    guard let output else { throw CocoaError(.fileReadUnknown) }
    return output
  }
  func start(_ id: UInt32, _ kind: UInt32, _ operand: Data) {
    guard current == nil else { send(id, 8, "A file picker is already active"); return }
    #if os(macOS)
      if host?.root.window?.attachedSheet != nil { send(id, 8, "The owner window already has a sheet"); return }
    #endif
    #if !os(macOS)
      guard let window = host?.root.window, window.isKeyWindow,
        window.windowScene?.activationState == .foregroundActive, let controller = owner else {
        send(id, 5, "File picker owner unavailable"); return
      }
      if controller.presentedViewController != nil { send(id, 8, "The owner already presents a controller"); return }
    #endif
    guard available else { send(id, 5, "File picker owner unavailable"); return }
    let maximum: Int, name: String, bytes: Data
    if kind == 7 {
      guard operand.count == 4, let value = Self.integer(operand), (1...Self.limit).contains(value) else {
        send(id, 6, "Invalid file size limit"); return
      }
      maximum = value; name = ""; bytes = Data()
    } else {
      guard let value = Self.exportOperand(operand) else { send(id, 6, "Invalid export name or data"); return }
      maximum = Self.limit; name = value.0; bytes = value.1
    }
    #if os(macOS)
    guard let nativeOwner = host?.root.window else { send(id, 5, "File picker owner unavailable"); return }
    #else
    guard let nativeOwner = owner else { send(id, 5, "File picker owner unavailable"); return }
    #endif
    guard let lease = PresentationLease.acquire(nativeOwner) else { send(id, 8, "Owner presentation is busy"); return }
    let request = Request(id, kind, maximum, bytes)
    request.lease = lease
    current = request
    #if os(macOS)
      guard let window = host?.root.window else { finish(request, 5, Data("File picker owner unavailable".utf8)); return }
      guard window.attachedSheet == nil else { finish(request, 8, Data("The owner window already has a sheet".utf8)); return }
      let panel: NSSavePanel
      if kind == 7 {
        let open = NSOpenPanel(); open.canChooseFiles = true; open.canChooseDirectories = false
        open.allowsMultipleSelection = false; panel = open
      } else { panel = NSSavePanel(); panel.nameFieldStringValue = name }
      request.panel = panel
      updateAppearance()
      panel.beginSheetModal(for: window) { [weak self] response in
        guard let self, request.active else { return }
        guard response == .OK, let url = panel.url else { self.finish(request, 2, Data()); return }
        self.io(request, url)
      }
    #else
      if kind == 7 {
        present(request, UIDocumentPickerViewController(forOpeningContentTypes: [.data], asCopy: false))
      } else {
        worker.async { [weak self] in
          guard request.active else { return }
          let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString, isDirectory: true)
          do {
            try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: false)
            let file = directory.appendingPathComponent(name)
            try request.bytes.write(to: file, options: .atomic)
            DispatchQueue.main.async {
              guard let self, request.active, !self.closed else { try? FileManager.default.removeItem(at: directory); return }
              request.temporary = directory
              self.host?.services.onReady { [weak self] in
                self?.present(request, UIDocumentPickerViewController(forExporting: [file], asCopy: true))
              }
            }
          } catch {
            try? FileManager.default.removeItem(at: directory)
            DispatchQueue.main.async { self?.finish(request, 7, Data("Could not stage export".utf8)) }
          }
        }
      }
    #endif
  }
  private func io(_ request: Request, _ url: URL) {
    worker.async { [weak self] in
      guard request.active else { return }
      do {
        let result: Data
        if request.kind == 7 { result = try Self.read(url, maximum: request.maximum, active: { request.active },
            coordinator: request.coordinator, opened: { request.open($0) }, released: { request.release($0) }) }
        else {
          let access = url.startAccessingSecurityScopedResource()
          defer { if access { url.stopAccessingSecurityScopedResource() } }
          var coordination: NSError?, failure: Error?
          request.coordinator.coordinate(writingItemAt: url, options: .forReplacing, error: &coordination) { selected in
            do { if request.active { try request.bytes.write(to: selected, options: .atomic) } }
            catch { failure = error }
          }
          if let failure { throw failure }; if let coordination { throw coordination }
          result = Data()
        }
        DispatchQueue.main.async { self?.finish(request, 0, result) }
      } catch {
        let code = (error as NSError).code
        let denied = [NSFileReadNoPermissionError, NSFileWriteNoPermissionError].contains(code)
        DispatchQueue.main.async { self?.finish(request, denied ? 4 : 7, Data("Selected file I/O failed".utf8)) }
      }
    }
  }
  private func send(_ id: UInt32, _ status: UInt32, _ message: String) { reply(id, status, Data(message.utf8)) }
  private func finish(_ request: Request, _ status: UInt32, _ payload: Data) {
    guard current === request else { return }
    #if os(macOS)
    current = nil
    cleanup(request)
    if !closed, request.active { reply(request.id, status, payload) }
    #else
    retirePicker(request) { [weak self] in
      guard let self, self.current === request else { return }
      self.current = nil
      if !self.closed, request.active { self.reply(request.id, status, payload) }
    }
    #endif
  }
  #if !os(macOS)
  private func retirePicker(_ request: Request, completion: @escaping () -> Void) {
    guard !request.retiring else { return }
    request.retiring = true
    let picker = request.picker, queue = worker
    picker?.delegate = nil; picker?.presentationController?.delegate = nil
    let retired = {
      request.lease?.release(); request.lease = nil
      request.picker = nil
      if let directory = request.temporary {
        request.temporary = nil
        queue.async { try? FileManager.default.removeItem(at: directory) }
      }
      completion()
    }
    if let picker, picker.isBeingDismissed, let transition = picker.transitionCoordinator {
      transition.animate(alongsideTransition: nil) { _ in retired() }
    } else if let picker, picker.presentingViewController != nil {
      picker.dismiss(animated: false, completion: retired)
    } else { retired() }
  }
  #endif
  private func cleanup(_ request: Request) {
    request.lease?.release(); request.lease = nil
    if let directory = request.temporary {
      request.temporary = nil
      worker.async { try? FileManager.default.removeItem(at: directory) }
    }
    #if os(macOS)
      request.panel = nil
    #else
      request.picker?.delegate = nil; request.picker = nil
    #endif
  }
  func cancel(_ id: UInt32) {
    guard let request = current, request.id == id else { return }
    request.cancel(); current = nil
    #if os(macOS)
      request.panel?.cancel(nil)
      cleanup(request)
    #else
      retirePicker(request) {}
    #endif
  }
  func close() { if let request = current { cancel(request.id) }; closed = true; host = nil }
  #if !os(macOS)
    private func present(_ request: Request, _ picker: UIDocumentPickerViewController) {
      guard request.active, let owner else { finish(request, 5, Data("File picker owner unavailable".utf8)); return }
      request.picker = picker; picker.delegate = self; picker.allowsMultipleSelection = false
      updateAppearance()
      owner.present(picker, animated: true)
      picker.presentationController?.delegate = self
    }
  #endif
}
#if !os(macOS)
  extension FileDialogs: UIDocumentPickerDelegate, UIAdaptivePresentationControllerDelegate {
    func documentPicker(_ controller: UIDocumentPickerViewController, didPickDocumentsAt urls: [URL]) {
      guard let request = current, request.picker === controller, request.awaiting else { return }
      request.awaiting = false
      guard urls.count == 1, let url = urls.first else { finish(request, 7, Data("Picker returned no single file".utf8)); return }
      if request.kind == 7 { io(request, url) } else { finish(request, 0, Data()) }
    }
    func documentPickerWasCancelled(_ controller: UIDocumentPickerViewController) {
      guard let request = current, request.picker === controller, request.awaiting else { return }
      finish(request, 2, Data())
    }
    func presentationControllerDidDismiss(_ presentationController: UIPresentationController) {
      guard let request = current, request.picker === presentationController.presentedViewController, request.awaiting else { return }
      finish(request, 2, Data())
    }
  }
#endif
