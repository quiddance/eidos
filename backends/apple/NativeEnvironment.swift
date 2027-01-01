import Foundation
#if os(macOS)
import AppKit
#else
import UIKit
#endif

/// Owns only notifications and a weak host; delivery never overlaps a borrowed update batch.
final class NativeEnvironment {
  private weak var host: EidosHost?
  private var observer: NSObjectProtocol?
  #if os(macOS)
    private var colorObserver: NSObjectProtocol?
  #endif
  private var queued = false
  private var dirty = false
  private var last: [UInt32]?
  init(host: EidosHost) {
    self.host = host
    #if os(macOS)
      colorObserver = NotificationCenter.default.addObserver(
        forName: NSColor.systemColorsDidChangeNotification, object: nil, queue: .main
      ) { [weak self] _ in self?.refresh() }
      observer = NSWorkspace.shared.notificationCenter.addObserver(
        forName: NSWorkspace.accessibilityDisplayOptionsDidChangeNotification,
        object: nil, queue: .main
      ) { [weak self] _ in self?.refresh() }
    #else
      observer = NotificationCenter.default.addObserver(
        forName: UIAccessibility.reduceMotionStatusDidChangeNotification,
        object: nil, queue: .main
      ) { [weak self] _ in self?.refresh() }
    #endif
  }
  func snapshot() -> [UInt32] {
    guard let host else { return [1, 0, 0] }
    #if os(macOS)
      let name = host.root.effectiveAppearance.bestMatch(from: [.aqua, .darkAqua])
      let color: UInt32 = name == .darkAqua ? 2 : name == .aqua ? 1 : 0
      let motion: UInt32 = NSWorkspace.shared.accessibilityDisplayShouldReduceMotion ? 2 : 1
    #else
      let style = host.root.traitCollection.userInterfaceStyle
      let color: UInt32 = style == .dark ? 2 : style == .light ? 1 : 0
      let motion: UInt32 = UIAccessibility.isReduceMotionEnabled ? 2 : 1
    #endif
    return [1, color, motion]
  }
  func initial() { dirty = true; deliver() }
  func refresh() {
    guard let host, !host.closed else { return }
    dirty = true
    resume()
  }
  func resume() {
    guard dirty, !queued, let host, !host.closed, !host.applying, !host.pumping else { return }
    queued = true
    DispatchQueue.main.async { [weak self] in
      guard let self else { return }
      self.queued = false
      self.deliver()
    }
  }
  private func deliver() {
    guard dirty, let host, !host.closed, !host.applying, !host.pumping else { return }
    dirty = false
    // Contrast and accent changes need not alter the Rust environment snapshot.
    host.refreshNativeColors()
    let value = snapshot()
    guard last != value else { return }
    last = value
    var words = value.map { $0.littleEndian }
    words.withUnsafeMutableBytes { bytes in
      host.check(eidos_ui_environment(host.app, EidosBytes(
        data: bytes.baseAddress!.assumingMemoryBound(to: UInt8.self), len: bytes.count)))
    }
    host.invalidate()
  }
  func close() {
    #if os(macOS)
      if let colorObserver { NotificationCenter.default.removeObserver(colorObserver) }
      colorObserver = nil
    #endif
    if let observer {
      #if os(macOS)
        NSWorkspace.shared.notificationCenter.removeObserver(observer)
      #else
        NotificationCenter.default.removeObserver(observer)
      #endif
    }
    observer = nil; host = nil; dirty = false
  }
}
