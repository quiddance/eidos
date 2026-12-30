import Foundation
#if os(macOS)
import AppKit
#else
import UIKit
#endif

@MainActor func checkButton(_ host: EidosHost, capture: Bool) async {
  let status = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
  func record(_ value: String) {
    #if os(macOS)
    print(value)
    #else
    try! value.write(to: status.appendingPathComponent("result"), atomically: true, encoding: .utf8)
    #endif
  }

  var failures = [UInt]()
  func require(_ test: @autoclosure () -> Bool, line: UInt = #line) {
    if !test() {
      FileHandle.standardError.write(Data("FAIL: ButtonCheck.swift line \(line)\n".utf8))
      failures.append(line)
    }
  }
  func settle() async { try? await Task.sleep(nanoseconds: 100_000_000) }
  func has(_ text: String) -> Bool {
    #if os(macOS)
    return host.views.values.contains { ($0 as? NSTextField)?.stringValue == text }
    #else
    return host.views.values.contains { ($0 as? UILabel)?.text == text }
    #endif
  }
  await settle()
  let id = host.kinds.first { $0.value == 15 }!.key
  let button = host.views[id] as! NativeButton
  let children = host.buttonLabels[id]!
  let icon = host.views[children.first { host.kinds[$0] == 16 }!] as! NativeSymbol
  let text = host.views[children.first { host.kinds[$0] == 2 }!]!
  let search = host.views[host.kinds.first { $0.value == 16 && !children.contains($0.key) }!.key] as! NativeSymbol
  require(button.isEnabled && button.observe != nil)
  require((host.views[host.kinds.first { $0.value == 3 }!.key] as! NativeButton).observe == nil)
  require(icon.image != nil && search.image != nil && !icon.frame.intersects(text.frame))
  require(button.decoration?.bounds.size == button.bounds.size)
  func snapshot(_ index: Int) {
    if !capture { return }
    #if os(macOS)
    guard let rep = button.bitmapImageRepForCachingDisplay(in: button.bounds) else { return }
    button.cacheDisplay(in: button.bounds, to: rep)
    let image = rep.representation(using: .png, properties: [:])
    #else
    let image = UIGraphicsImageRenderer(bounds: button.bounds).pngData { _ in
      button.drawHierarchy(in: button.bounds, afterScreenUpdates: true)
    }
    #endif
    #if os(macOS)
    if let image { print("SNAPSHOT \(index) \(image.base64EncodedString())") }
    #else
    try! image.write(to: status.appendingPathComponent("\(index).png"))
    #endif
  }
  snapshot(0)
  for child in [icon as NativeView, text] {
    require(!child.bounds.isEmpty && button.bounds.contains(child.frame))
    let center = CGPoint(x: child.bounds.midX, y: child.bounds.midY)
    #if os(macOS)
    require(button.hitTest(child.convert(center, to: button.superview)) === button)
    require(!child.isAccessibilityElement())
    #else
    require(button.hitTest(child.convert(center, to: button), with: nil) === button)
    #endif
  }
  #if os(macOS)
  require(button.accessibilityRole() == .button && button.accessibilityLabel() == "Add task")
  require(button.accessibilityChildren()?.isEmpty != false && search.accessibilityLabel() == "Search")
  require(icon.contentTintColor == (text as! NSTextField).textColor)
  #if compiler(>=6.2)
  if #available(macOS 26.0, *) { require(button.bezelStyle == .glass && button.tintProminence == .primary) }
  #endif
  let plain = NativeButton(frame: NSRect(x: 0, y: 0, width: 24, height: 24))
  plain.installContent("Action")
  plain.isBordered = false
  plain.wantsLayer = true
  plain.layer?.cornerRadius = 8
  plain.configure(leading: false, trailing: false, hover: nil)
  plain.setFeedback(hover: .red, pressed: .blue, duration: 0.14)
  plain.updatePointer(NSPoint(x: 1, y: 1))
  require(plain.layer?.backgroundColor == nil)
  plain.updatePointer(NSPoint(x: 12, y: 12))
  require(plain.layer?.backgroundColor == NSColor.red.cgColor)
  require((plain.layer?.animation(forKey: "eidos.buttonHover") != nil)
    == !NSWorkspace.shared.accessibilityDisplayShouldReduceMotion)
  plain.refreshState(pressed: true)
  require(plain.layer?.backgroundColor == NSColor.blue.cgColor && plain.decoration?.alphaValue == 1)
  require(plain.layer?.animation(forKey: "eidos.buttonHover") == nil)
  plain.isEnabled = false
  require(plain.layer?.backgroundColor == nil && plain.decoration?.alphaValue == 0.5)
  plain.isEnabled = true
  require(plain.layer?.backgroundColor == NSColor.red.cgColor)
  plain.setFeedback(hover: nil, pressed: nil, duration: 0)
  plain.refreshState(pressed: true)
  require(plain.layer?.backgroundColor == nil && plain.decoration?.alphaValue == 0.7)
  button.highlight(true)
  #else
  require(button.accessibilityTraits.contains(.button))
  require(button.accessibilityLabel == "Add task")
  require(button.decoration?.accessibilityElementsHidden == true && search.accessibilityLabel == "Search")
  require(icon.tintColor == (text as! UILabel).textColor && button.configuration != nil)
  button.isHighlighted = true
  #endif
  await settle()
  require(has("count=0 pressed=true disabled=false"))
  #if os(macOS)
  button.highlight(false)
  #else
  button.isHighlighted = false
  #endif
  for count in 1...3 {
    #if os(macOS)
    button.performClick(nil)
    #else
    button.sendActions(for: .touchUpInside)
    #endif
    await settle()
    for _ in 0..<8 where button.isHighlighted { await settle() }
    await settle()
    snapshot(count)
    require(has("count=\(count) pressed=false disabled=\(count == 3)"))
    #if os(macOS)
    require(button.isBordered == (count != 1))
    require(button.hasDestructiveAction == (count == 2))
    #else
    require(button.configuration == nil)
    require((button.tintColor == .systemRed) == (count == 2))
    #endif
  }
  require(!button.isEnabled && button.reported == 4)
  if !failures.isEmpty { record("FAIL: lines \(failures)"); exit(1) }
  record("PASS: native buttons, content, accessibility, glass, press, activation, variants, disabled")
  exit(0)
}
