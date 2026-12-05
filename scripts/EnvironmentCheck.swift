import Foundation
#if os(macOS)
import AppKit
#else
import UIKit
#endif

@MainActor func environmentCheck(_ host: EidosHost) async throws {
  func settle() async throws { try await Task.sleep(nanoseconds: 30_000_000) }
  func texts(_ view: NativeView) -> [String] {
    #if os(macOS)
      let own = (view as? NSTextField).map { [$0.stringValue] } ?? []
    #else
      let own = (view as? UILabel).flatMap { $0.text }.map { [$0] } ?? []
    #endif
    return own + view.subviews.flatMap { texts($0) }
  }
  func require(_ condition: Bool, _ message: String) {
    precondition(condition, message + ": " + texts(host.root).joined(separator: " | "))
  }
  let probe = NativeEnvironment(host: host)
  defer { probe.close() }
  try await settle()
  let initial = probe.snapshot()
  require(initial.count == 3 && initial[0] == 1, "native snapshot version")
  #if os(macOS)
    require(initial[2] == (NSWorkspace.shared.accessibilityDisplayShouldReduceMotion ? 2 : 1), "native motion")
    let original = host.root.appearance
    host.root.appearance = NSAppearance(named: .darkAqua)
  #else
    require(initial[2] == (UIAccessibility.isReduceMotionEnabled ? 2 : 1), "native motion")
    let original = host.root.overrideUserInterfaceStyle
    host.root.overrideUserInterfaceStyle = .dark
  #endif
  try await settle()
  require(texts(host.root).contains(where: { $0.contains("Color preference: Dark") }), "real Rust dark update")
  host.applying = true
  #if os(macOS)
    host.root.appearance = NSAppearance(named: .aqua)
    NSWorkspace.shared.notificationCenter.post(name: NSWorkspace.accessibilityDisplayOptionsDidChangeNotification, object: nil)
  #else
    host.root.overrideUserInterfaceStyle = .light
    NotificationCenter.default.post(name: UIAccessibility.reduceMotionStatusDidChangeNotification, object: nil)
  #endif
  try await settle()
  require(texts(host.root).contains(where: { $0.contains("Color preference: Dark") }), "borrowed batch holds notification")
  host.applying = false
  host.flush()
  try await settle()
  require(texts(host.root).contains(where: { $0.contains("Color preference: Light") }), "held refresh delivered")
  for _ in 0..<20 { probe.refresh() }
  host.lifecycle(UInt32(EIDOS_FOREGROUND))
  try await settle()
  #if os(macOS)
    host.root.appearance = original
  #else
    host.root.overrideUserInterfaceStyle = original
  #endif
  try await settle()
  #if os(macOS)
    host.root.appearance = NSAppearance(named: .darkAqua)
  #else
    host.root.overrideUserInterfaceStyle = .dark
  #endif
  require(host.close() == nil, "host close")
  probe.refresh()
  #if os(macOS)
    NSWorkspace.shared.notificationCenter.post(name: NSWorkspace.accessibilityDisplayOptionsDidChangeNotification, object: nil)
  #else
    NotificationCenter.default.post(name: UIAccessibility.reduceMotionStatusDidChangeNotification, object: nil)
  #endif
  try await settle()
  print("PASS: native environment snapshots, changes, batch safety and close")
}
