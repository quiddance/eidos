#if os(macOS)
  import AppKit
#else
  import UIKit
#endif

final class SystemServices {
  weak var host: EidosHost?
  private var pending = Set<UInt32>()
  private var closed = false
  private let lock = NSLock()
  private let preferenceQueue = DispatchQueue(label: "dev.eidos.preferences")
  private var fileDialogs: FileDialogs?
  private var dialogs: NativeDialogs?
  private var held: [() -> Void] = []
  private let preferenceNamespace: String

  func updateAppearance() {
    dialogs?.updateAppearance()
    fileDialogs?.updateAppearance()
  }

  init(host: EidosHost) {
    self.host = host
    preferenceNamespace = string(eidos_ui_identifier(host.app))
  }

  func cancelledOwnerRequests(_ requests: [UInt32]) {
    lock.lock(); pending.formUnion(requests); lock.unlock()
    for id in requests { reply(id, 2) }
  }
  func detachOwner() -> [UInt32] {
    lock.lock(); let requests = Array(pending); lock.unlock()
    close(); return requests
  }
  func close() {
    lock.lock()
    closed = true
    pending.removeAll()
    lock.unlock()
    held.removeAll()
    dialogs?.close(); dialogs = nil
    fileDialogs?.close(); fileDialogs = nil
    host = nil
  }

  func command(_ command: EidosCommand) {
    if command.op == 10 {
      lock.lock()
      pending.remove(command.id)
      lock.unlock()
      dialogs?.cancel(command.id)
      fileDialogs?.cancel(command.id)
      return
    }
    let id = command.id, kind = command.kind
    lock.lock()
    pending.insert(id)
    lock.unlock()
    if (kind == 7 && command.text.len != 4) || (kind == 8 && command.text.len > FileDialogs.limit + 259) || ((kind == 9 || kind == 10) && (command.text.len > 16_916 || command.label.len != 0)) {
      error(id, 6, "Invalid file operand size")
      return
    }
    let primary = data(command.text), secondary = data(command.label)
    // Leave the borrowed command batch before executing or delivering a reply.
    onReady { [weak self] in
      guard let self, self.active(id) else { return }
      if (4...6).contains(kind) {
        self.preferenceQueue.async { [weak self] in
          guard let self, self.active(id) else { return }
          self.execute(id, kind, primary, secondary)
        }
      } else {
        self.execute(id, kind, primary, secondary)
      }
    }
  }

  func onReady(_ work: @escaping () -> Void) {
    DispatchQueue.main.async { [weak self] in
      guard let self, let host = self.host, !host.closed else { return }
      if host.applying || host.pumping { self.held.append(work) }
      else { work() }
    }
  }

  func resume() {
    guard !held.isEmpty, let host, !host.closed, !host.applying, !host.pumping else { return }
    let ready = held
    held.removeAll()
    for work in ready { onReady(work) }
  }

  private func active(_ id: UInt32) -> Bool {
    lock.lock()
    defer { lock.unlock() }
    return !closed && pending.contains(id)
  }

  private func reply(_ id: UInt32, _ status: UInt32, _ value: Data = Data()) {
    onReady { [weak self] in
      guard let self else { return }
      self.lock.lock()
      let deliver = !self.closed && self.pending.remove(id) != nil
      self.lock.unlock()
      guard deliver, let host = self.host, !host.closed else { return }
      value.withUnsafeBytes { bytes in
        host.check(eidos_ui_service_result(host.app, id, status,
          EidosBytes(data: bytes.bindMemory(to: UInt8.self).baseAddress, len: bytes.count)))
      }
      host.flush()
    }
  }

  private func error(_ id: UInt32, _ status: UInt32, _ message: String) {
    reply(id, status, Data(message.utf8))
  }

  static func validKey(_ value: String) -> Bool {
    (1...128).contains(value.utf8.count) && value.utf8.allSatisfy {
      (65...90).contains($0) || (97...122).contains($0) || (48...57).contains($0)
        || $0 == 46 || $0 == 95 || $0 == 45
    }
  }

  static func validURL(_ value: String) -> URL? {
    guard !value.isEmpty, value.utf8.count <= 8192,
      !value.unicodeScalars.contains(where: { CharacterSet.controlCharacters.contains($0) || CharacterSet.whitespacesAndNewlines.contains($0) }),
      let url = URL(string: value), let scheme = url.scheme, !scheme.isEmpty
    else { return nil }
    return url
  }

  private func execute(_ id: UInt32, _ kind: UInt32, _ primary: Data, _ secondary: Data) {
    if kind == 9 || kind == 10 {
      guard let host else { error(id, 5, "Dialog owner unavailable"); return }
      if dialogs == nil { dialogs = NativeDialogs(host: host) { [weak self] id, status, payload in self?.reply(id, status, payload) } }
      dialogs?.start(id, kind, primary); return
    }
    if kind == 7 || kind == 8 {
      guard let host else { error(id, 5, "File picker owner unavailable"); return }
      if fileDialogs == nil {
        fileDialogs = FileDialogs(host: host) { [weak self] id, status, payload in self?.reply(id, status, payload) }
      }
      fileDialogs?.start(id, kind, primary)
      return
    }
    guard !(kind == 2 && primary.count > 1_048_576),
      !(kind == 3 && primary.count > 8192),
      !((4...6).contains(kind) && (primary.count > 128 || secondary.count > 65_536))
    else { error(id, 6, "Service input exceeds size limit"); return }
    guard let text = String(data: primary, encoding: .utf8),
      let value = String(data: secondary, encoding: .utf8)
    else { error(id, 6, "Service inputs must be UTF-8"); return }
    if (kind == 2 && text.contains("\0")) || (kind == 5 && value.contains("\0")) {
      error(id, 6, "Service text contains NUL"); return
    }
    switch kind {
    case 0:
      var mask: UInt64 = (1 << 1) | (1 << 2) | (1 << 3)
      if !preferenceNamespace.isEmpty { mask |= (1 << 4) | (1 << 5) | (1 << 6) }
      if let host {
        let dialogs = fileDialogs ?? FileDialogs(host: host) { [weak self] id, status, payload in self?.reply(id, status, payload) }
        if dialogs.available { mask |= (1 << 7) | (1 << 8) }
        let alerts = self.dialogs ?? NativeDialogs(host: host) { [weak self] id, status, payload in self?.reply(id, status, payload) }
        if alerts.available { mask |= (1 << 9) | (1 << 10) }
      }
      var little = mask.littleEndian
      reply(id, 0, withUnsafeBytes(of: &little) { Data($0) })
    case 1:
      #if os(macOS)
        let clipboard = NSPasteboard.general
        let content = clipboard.string(forType: .string)
      #else
        let clipboard = UIPasteboard.general
        let content = clipboard.string
      #endif
      if let content {
        guard content.utf8.count <= 1_048_576, !content.contains("\0") else {
          error(id, 7, "Clipboard text exceeds 1 MiB or contains NUL"); return
        }
        reply(id, 0, Data(content.utf8))
      } else {
        #if os(macOS)
          reply(id, 1)
        #else
          if clipboard.hasStrings { error(id, 5, "Clipboard text is unavailable") }
          else { reply(id, 1) }
        #endif
      }
    case 2:
      guard primary.count <= 1_048_576 else {
        error(id, 6, "Clipboard text exceeds 1 MiB or contains NUL"); return
      }
      #if os(macOS)
        let clipboard = NSPasteboard.general
        clipboard.clearContents()
        guard clipboard.setString(text, forType: .string) else {
          error(id, 7, "Clipboard write failed"); return
        }
      #else
        UIPasteboard.general.string = text
      #endif
      reply(id, 0)
    case 3:
      guard let url = Self.validURL(text) else { error(id, 6, "Invalid URL"); return }
      #if os(macOS)
        if NSWorkspace.shared.open(url) { reply(id, 0) }
        else { error(id, 5, "No application accepted the URL") }
      #else
        UIApplication.shared.open(url, options: [:]) { [weak self] accepted in
          if accepted { self?.reply(id, 0) }
          else { self?.error(id, 5, "No application accepted the URL") }
        }
      #endif
    case 4, 5, 6:
      guard Self.validKey(text), secondary.count <= 65_536 else {
        error(id, 6, "Invalid preference key or value size"); return
      }
      guard let preferences = preferenceNamespace == Bundle.main.bundleIdentifier
        ? UserDefaults.standard : UserDefaults(suiteName: preferenceNamespace) else { error(id, 5, "Application preference namespace unavailable"); return }
      if kind == 4 {
        guard let stored = preferences.persistentDomain(forName: preferenceNamespace)?[text] else { reply(id, 1); return }
        guard let stored = stored as? String, stored.utf8.count <= 65_536, !stored.contains("\0") else {
          error(id, 7, "Stored preference is not bounded UTF-8 text"); return
        }
        reply(id, 0, Data(stored.utf8))
      } else {
        if kind == 5 { preferences.set(value, forKey: text) }
        else { preferences.removeObject(forKey: text) }
        if preferences.synchronize() { reply(id, 0) }
        else { error(id, 7, "Preference persistence failed") }
      }
    default: error(id, 3, "Unsupported system service")
    }
  }
}
