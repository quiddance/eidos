import Foundation
#if os(macOS)
import AppKit
#else
import UIKit
#endif

// Main-thread only. Different embedded hosts still share their native owner's lease.
final class PresentationLease {
  private static let owners = NSMapTable<AnyObject, PresentationLease>.weakToStrongObjects()
  private weak var owner: AnyObject?
  private init(_ owner: AnyObject) { self.owner = owner }
  static func acquire(_ owner: AnyObject) -> PresentationLease? {
    precondition(Thread.isMainThread)
    guard owners.object(forKey: owner) == nil else { return nil }
    let lease = PresentationLease(owner); owners.setObject(lease, forKey: owner); return lease
  }
  func release() {
    if let owner, Self.owners.object(forKey: owner) === self { Self.owners.removeObject(forKey: owner) }
    owner = nil
  }
}

final class NativeDialogs: NSObject {
  struct Input {
    let title: String, message: String, accept: String, cancel: String
    static func decode(_ bytes: Data, confirm: Bool) -> Input? {
      guard bytes.count <= 16_916 else { return nil }
      var offset = 0
      func integer() -> Int? {
        guard offset + 4 <= bytes.count else { return nil }
        let value = bytes[offset..<(offset + 4)].enumerated().reduce(UInt32(0)) { $0 | UInt32($1.element) << ($1.offset * 8) }
        offset += 4; return Int(value)
      }
      guard integer() == 1 else { return nil }
      var fields: [String] = []
      for index in 0..<4 {
        let maximum = index == 1 ? 16_384 : index == 0 ? 256 : 128
        guard let count = integer(), count <= maximum, count <= bytes.count - offset,
          let value = String(data: bytes.subdata(in: offset..<(offset + count)), encoding: .utf8)
        else { return nil }
        if (index == 2 || (index == 3 && confirm)) && count == 0 { return nil }
        if index == 3 && !confirm && count != 0 { return nil }
        guard !value.unicodeScalars.contains(where: {
          let n = $0.value
          if index == 1 && (n == 9 || n == 10) { return false }
          return n < 32 || (127...159).contains(n) || (index != 1 && (n == 0x2028 || n == 0x2029))
        }) else { return nil }
        fields.append(value); offset += count
      }
      guard offset == bytes.count else { return nil }
      return Input(title: fields[0], message: fields[1], accept: fields[2], cancel: fields[3])
    }
  }
  func updateAppearance() {
    guard let host else { return }
    #if os(macOS)
      alert?.window.appearance = host.root.appearance
    #else
      alert?.overrideUserInterfaceStyle = host.root.overrideUserInterfaceStyle
    #endif
  }

  private weak var host: EidosHost?
  private let reply: (UInt32, UInt32, Data) -> Void
  private var request: UInt32?
  private var finishing = false
  private var lease: PresentationLease?
  #if os(macOS)
  private var alert: NSAlert?
  #else
  private var alert: UIAlertController?
  private var owner: UIViewController? {
    guard let root = host?.root, root.window != nil else { return nil }
    var responder: UIResponder? = root
    while let value = responder {
      if let controller = value as? UIViewController { return controller }
      responder = value.next
    }
    return nil
  }
  #endif
  init(host: EidosHost, reply: @escaping (UInt32, UInt32, Data) -> Void) { self.host = host; self.reply = reply; super.init() }
  var available: Bool {
    guard let host, !host.closed else { return false }
    #if os(macOS)
    return NSApp.isActive && host.root.window?.isKeyWindow == true
    #else
    return owner?.view.window?.isKeyWindow == true && owner?.view.window?.windowScene?.activationState == .foregroundActive
    #endif
  }
  func start(_ id: UInt32, _ kind: UInt32, _ bytes: Data) {
    guard let input = Input.decode(bytes, confirm: kind == 10) else { fail(id, 6, "Invalid dialog input"); return }
    guard request == nil else { fail(id, 8, "A dialog is already active"); return }
    guard available else { fail(id, 5, "Dialog owner unavailable"); return }
    #if os(macOS)
    guard let window = host?.root.window else { return }
    guard window.attachedSheet == nil, let acquired = PresentationLease.acquire(window) else { fail(id, 8, "Owner presentation is busy"); return }
    lease = acquired; request = id
    let alert = NSAlert(); self.alert = alert
    updateAppearance()
    alert.messageText = input.title; alert.informativeText = input.message
    alert.addButton(withTitle: input.accept)
    if kind == 10 {
      alert.addButton(withTitle: input.cancel)
      alert.buttons[0].keyEquivalent = ""
      alert.buttons[1].keyEquivalent = "\u{1b}"
      alert.window.defaultButtonCell = alert.buttons[1].cell as? NSButtonCell
      alert.buttons[1].keyEquivalentModifierMask = []
    }
    alert.beginSheetModal(for: window) { [weak self] response in self?.finish(id, kind, response == .alertFirstButtonReturn) }
    #else
    guard let owner else { return }
    guard owner.presentedViewController == nil, !owner.isBeingDismissed,
      let acquired = PresentationLease.acquire(owner) else { fail(id, 8, "Owner presentation is busy"); return }
    lease = acquired; request = id
    let alert = UIAlertController(title: input.title, message: input.message, preferredStyle: .alert); self.alert = alert
    updateAppearance()
    alert.addAction(UIAlertAction(title: input.accept, style: .default) { [weak self] _ in self?.finish(id, kind, true) })
    if kind == 10 { alert.addAction(UIAlertAction(title: input.cancel, style: .cancel) { [weak self] _ in self?.finish(id, kind, false) }) }
    owner.present(alert, animated: true)
    #endif
  }
  private func fail(_ id: UInt32, _ status: UInt32, _ message: String) { reply(id, status, Data(message.utf8)) }
  private func finish(_ id: UInt32, _ kind: UInt32, _ accepted: Bool) {
    guard request == id, !finishing else { return }
    finishing = true
    let complete = { [weak self] in
      guard let self, self.request == id else { return }
      self.request = nil; self.alert = nil; self.finishing = false
      self.lease?.release(); self.lease = nil
      var payload = Data()
      if kind == 10 { var value = UInt32(accepted ? 1 : 0).littleEndian; payload = withUnsafeBytes(of: &value) { Data($0) } }
      self.reply(id, 0, payload)
    }
    #if os(macOS)
    // The sheet completion has already ended its native presentation.
    complete()
    #else
    if let alert, alert.presentingViewController != nil { alert.dismiss(animated: false, completion: complete) }
    else { complete() }
    #endif
  }
  func cancel(_ id: UInt32) {
    guard request == id else { return }
    request = nil; finishing = false
    let owned = alert, acquired = lease
    alert = nil; lease = nil
    #if os(macOS)
    if let owned, let window = owned.window.sheetParent { window.endSheet(owned.window, returnCode: .cancel) }
    acquired?.release()
    #else
    if let owned, owned.presentingViewController != nil { owned.dismiss(animated: false) { acquired?.release() } }
    else { acquired?.release() }
    #endif
  }
  func close() { if let request { cancel(request) }; host = nil }
}
