import Foundation
#if os(macOS)
import AppKit

// Sample the model layer while NSButton is inside its modal tracking loop.
// All events stay in this fixture's queue and target an unordered window.
@MainActor private final class ButtonTrackingProbe: NSObject {
  let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 96, height: 64),
    styleMask: .borderless, backing: .buffered, defer: false)
  let button = NativeButton(frame: NSRect(x: 16, y: 16, width: 24, height: 24))
  private var samples: [CGColor?] = []
  private var activations = 0
  private var reenter = false

  @objc private func activate(_ sender: NSButton) { activations += 1 }

  private func event(_ type: NSEvent.EventType, inside: Bool) -> NSEvent {
    let point = NSPoint(x: inside ? 12 : 48, y: 12)
    return NSEvent.mouseEvent(with: type, location: button.convert(point, to: nil),
      modifierFlags: [], timestamp: ProcessInfo.processInfo.systemUptime,
      windowNumber: window.windowNumber, context: nil, eventNumber: samples.count + 1,
      clickCount: 1, pressure: type == .leftMouseUp ? 0 : 1)!
  }

  @objc private func sample(_ timer: Timer) {
    samples.append(button.layer?.backgroundColor)
    let release = samples.count == (reenter ? 3 : 2)
    if release { timer.invalidate() }
    NSApp.postEvent(event(release ? .leftMouseUp : .leftMouseDragged,
      inside: samples.count > 1 && reenter), atStart: true)
  }

  func run(reenter: Bool) -> Bool {
    self.reenter = reenter
    samples.removeAll()
    activations = 0
    button.installContent("Action")
    button.isBordered = false
    button.target = self
    button.action = #selector(activate(_:))
    window.contentView!.addSubview(button)
    button.setFeedback(hover: .red, pressed: .blue, duration: 0)
    button.updatePointer(NSPoint(x: 12, y: 12))
    let timer = Timer(timeInterval: 0.03, target: self, selector: #selector(sample(_:)),
      userInfo: nil, repeats: true)
    RunLoop.main.add(timer, forMode: .eventTracking)
    // A broken tracking loop must also fail if it stops servicing timers.
    let timeout = DispatchWorkItem {
      FileHandle.standardError.write(Data("FAIL: button tracking timeout\n".utf8))
      exit(1)
    }
    DispatchQueue.global().asyncAfter(deadline: .now() + 3, execute: timeout)
    defer { timeout.cancel(); timer.invalidate() }
    button.mouseDown(with: event(.leftMouseDown, inside: true))
    let blue = NSColor.blue.cgColor
    let expected: [CGColor?] = reenter ? [blue, nil, blue] : [blue, nil]
    return samples == expected && activations == (reenter ? 1 : 0)
      && !button.isHighlighted && button.layer?.backgroundColor != blue
  }
}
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
  let registry = EidosNativeRegistry()
  let key = "badge:connected"
  require(!registry.hasTemplateImage(key))
  #if os(macOS)
  registry.registerTemplateImage(key, image: NSImage(systemSymbolName: "circle.fill", accessibilityDescription: nil)!)
  #else
  registry.registerTemplateImage(key, image: UIImage(systemName: "circle.fill")!)
  #endif
  require(registry.hasTemplateImage(key))
  require(!registry.hasTemplateImage("badge"))
  let named = makeSymbol("required:" + key, label: "Connected", registry: registry)
  let decoration = makeSymbol("required:" + key, label: "", registry: registry)
  require(named.image === registry.templateImages[key])
  require(decoration.image === registry.templateImages[key])
  #if os(macOS)
  let menu = NativeButton(title: "Options", target: nil, action: nil)
  menu.actionRole = 3
  menu.isBordered = false
  for title in ["Options", "Destinations"] {
    menu.title = title
    menu.applyActionRole(1 << 16)
    require(menu.image != nil && menu.imagePosition == .imageTrailing)
    require(menu.accessibilityLabel() == title && menu.cell?.accessibilityLabel() == title)
  }
  require(named.cell?.isMember(of: NativeSymbolCell.self) == true)
  named.spokenValue = "Online"
  require(named.accessibilityValue() as? String == "Online")
  require(named.cell?.accessibilityValue() as? String == "Online")
  require(named.isAccessibilityElement() && named.accessibilityLabel() == "Connected")
  require(named.cell?.accessibilityLabel() == "Connected" && !named.acceptsFirstResponder)
  func checkDecoration(_ symbol: NativeSymbol) {
    require(symbol.cell?.isMember(of: NSImageCell.self) == true)
    require(!symbol.isAccessibilityElement() && symbol.cell?.isAccessibilityElement() == false)
    require(!symbol.acceptsFirstResponder && symbol.refusesFirstResponder)
  }
  checkDecoration(decoration)
  #else
  require(named.isAccessibilityElement && named.accessibilityLabel == "Connected")
  require(!decoration.isAccessibilityElement)
  #endif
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
  let standard = host.views[host.kinds.first { $0.value == 3 }!.key] as! NativeButton
  require(standard.observe == nil)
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
  #if os(macOS)
  let selectable = host.views.values.compactMap { $0 as? NativeTextLabel }.first { $0.isSelectable }!
  require(!selectable.isEditable && !(text as! NSTextField).isSelectable)
  #else
  let selectable = host.views.values.compactMap { $0 as? NativeSelectableText }.first!
  require(selectable.isSelectable && !selectable.isEditable && !selectable.isScrollEnabled)
  require(selectable.textContainerInset == .zero && selectable.textContainer.lineFragmentPadding == 0)
  #endif
  let headingID = host.kinds.first {
    $0.value == 2 && !children.contains($0.key) && host.views[$0.key] !== selectable
  }!.key
  let heading = host.views[headingID]!
  #if os(macOS)
  let ink = heading.subviews.compactMap { $0 as? NativeLabelHostingView }.first!
  require(!ink.isAccessibilityElement() && !ink.acceptsFirstResponder && ink.hitTest(.zero) == nil)
  require(!selectable.subviews.contains { $0 is NativeLabelHostingView })
  #endif
  func checkHelp(_ index: Int) {
    require(host.views[headingID] === heading)
    require(host.views.values.contains { $0 === selectable })
    let source = "Line \(index)\n第二 🪴"
    #if os(macOS)
    require(selectable.stringValue == source && selectable.accessibilityLabel() == "Source")
    require(selectable.font?.pointSize == 15 && selectable.maximumNumberOfLines == 0)
    #else
    require(selectable.text == source && selectable.accessibilityLabel == "Source")
    require(selectable.measuredSize(CGSize(width: 180, height: 200)).height > selectable.font!.lineHeight)
    #endif
    #if os(macOS)
    let field = heading as! NSTextField
    require(ink.rootView.alignment == .center)
    require(ink.superview === field && ink.rootView.text == field.stringValue)
    require(ink.rootView.font == field.font && ink.frame == field.bounds)
    require(field.accessibilityLabel() == "Status \(index)")
    require(field.cell?.accessibilityLabel() == "Status \(index)")
    require(field.accessibilityValue() == "Available")
    require(field.cell?.accessibilityValue() as? String == "Available")
    #if compiler(>=6.2)
    if #available(macOS 26.0, *) {
      require(field.accessibilityRole() == .headingRole)
      require(field.cell?.accessibilityRole() == .headingRole)
    }
    #endif
    #else
    require(heading.accessibilityTraits.contains(.header))
    require(heading.accessibilityLabel == "Status \(index)")
    require(heading.accessibilityValue == "Available")
    #endif
    let hint: String? = ["Review first", "Review again", "Create", nil][index]
    let name = index == 1 ? "New task" : "Add task"
    require(host.views[id] === button)
    let detail = ["Ready", "Busy", "", ""][index]
    let help = index == 0 ? "More" : ""
    for view in [search as NativeView, standard] {
      #if os(macOS)
      let control = view as! NSControl
      require(control.toolTip == "Pointer \(index)")
      require((control.accessibilityValue() as? String ?? "") == detail)
      require((control.cell?.accessibilityValue() as? String ?? "") == detail)
      require((control.accessibilityHelp() ?? "") == help)
      require((control.cell?.accessibilityHelp() ?? "") == help)
      #else
      require((view.accessibilityValue ?? "") == detail)
      require((view.accessibilityHint ?? "") == help)
      #endif
    }
    #if os(macOS)
    require(button.toolTip == ["Add", "Create", "Create", nil][index])
    require(button.accessibilityLabel() == name)
    require(button.accessibilityHelp() == hint)
    require(button.cell?.accessibilityHelp() == hint)
    #else
    require(button.accessibilityLabel == name)
    require(button.accessibilityHint == hint)
    require(button.interactions.contains { $0 is UIToolTipInteraction } == (index != 3))
    #endif
  }
  checkHelp(0)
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
  checkDecoration(icon)
  require(search.cell?.isMember(of: NativeSymbolCell.self) == true)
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
  require(ButtonTrackingProbe().run(reenter: false))
  require(ButtonTrackingProbe().run(reenter: true))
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
    checkHelp(count)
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
  #if os(macOS)
  let window = NSWindow(contentRect: host.root.bounds, styleMask: .titled, backing: .buffered, defer: false)
  window.contentView = host.root
  selectable.selectText(nil)
  let editor = selectable.currentEditor() as! NSTextView
  require(!editor.isEditable && editor.isSelectable)
  editor.setSelectedRange(NSRange(location: 0, length: 0))
  for key in ["a", "x", "v"] {
    let event = NSEvent.keyEvent(with: .keyDown, location: .zero, modifierFlags: .command,
      timestamp: 0, windowNumber: window.windowNumber, context: nil, characters: key,
      charactersIgnoringModifiers: key, isARepeat: false, keyCode: 0)!
    require(host.handleKeyEvent(event))
    require(editor.selectedRange() == NSRange(location: 0, length: selectable.stringValue.utf16.count))
    require(editor.string == selectable.stringValue)
  }
  window.makeFirstResponder(nil)
  let input = NativeInput(frame: NSRect(x: 0, y: 0, width: 120, height: 30))
  window.contentView = input
  input.stringValue = "🌏x"
  input.selectOnFocus = true
  require(window.makeFirstResponder(input))
  if let live = input.currentEditor() as? NSTextView {
    require(live.selectedRange() == NSRange(location: 0, length: 3))
    live.setSelectedRange(NSRange(location: 3, length: 0))
    input.replaceCommittedValue("🌏")
    require(window.firstResponder === live && live.string == "🌏")
    require(live.selectedRange() == NSRange(location: 2, length: 0))
    live.setSelectedRange(NSRange(location: 0, length: 2))
    input.replaceCommittedValue("🌏x")
    require(live.selectedRange() == NSRange(location: 0, length: 2))
  } else { require(false) }
  window.makeFirstResponder(nil)
  window.contentView = nil
  #endif
  if !failures.isEmpty { record("FAIL: lines \(failures)"); exit(1) }
  record("PASS: native buttons, content, accessibility, glass, press, activation, variants, disabled")
  exit(0)
}
