import Foundation
#if os(macOS)
import AppKit
#else
import UIKit
#endif

@MainActor func layoutCheck(_ host: EidosHost) {
  func title(_ view: NativeView) -> String {
    #if os(macOS)
    if let label = view as? NSTextField { return label.stringValue }
    if let button = view as? NSButton { return button.title }
    #else
    if let label = view as? UILabel { return label.text ?? "" }
    if let button = view as? UIButton { return button.title(for: .normal) ?? "" }
    #endif
    return ""
  }
  func id(_ text: String) -> UInt32 {
    guard let found = host.views.first(where: { title($0.value) == text }) else { fatalError("Missing \(text)") }
    return found.key
  }
  func has(_ text: String) -> Bool { host.views.values.contains { title($0) == text } }
  func click(_ text: String) {
    let view = host.views[id(text)]!
    #if os(macOS)
    (view as! NSButton).performClick(nil)
    #else
    (view as! UIButton).sendActions(for: .touchUpInside)
    #endif
    host.drain()
  }
  func parent(_ text: String) -> UInt32 { UInt32(host.parents[id(text)]!) }
  host.resize(CGSize(width: 760, height: 700))
  if string(eidos_ui_identifier(host.app)) == "dev.eidos.layoutorder" {
    let top = host.views[id("Top layer")]!
    precondition(top.superview!.subviews.last === top, "Static stack order")
    let first = host.views[id("Keyed layer 1")]!
    let last = host.views[id("Keyed layer 3")]!
    let stack = last.superview!.superview!
    precondition(stack.subviews.last === last.superview, "Initial keyed stack order")
    click("Reverse layers")
    precondition(host.views[id("Keyed layer 1")] === first, "Keyed identity")
    precondition(stack.subviews.last === first.superview, "Reversed keyed stack order")
    host.resize(CGSize(width: 300, height: 700))
    precondition(has("Narrow viewport control"), "Responsive creation")
    host.resize(CGSize(width: 760, height: 700))
    precondition(!has("Narrow viewport control"), "Responsive removal")
  } else {
    let first = host.views[id("Choose card 1")]!
    let a = parent("Choose card 1"), b = parent("Choose card 2")
    precondition(host.frames[b]!.x > host.frames[a]!.x, "Wide grid columns")
    click("Choose card 1")
    click("Reverse cards")
    click("Add card")
    precondition(has("Choose card 7") && has("Card 1 taps: 1"), "Keyed state and insertion")
    click("Remove last card")
    precondition(!has("Choose card 7"), "Keyed removal")
    precondition(host.views[id("Choose card 1")] === first, "Native button identity")
    host.resize(CGSize(width: 360, height: 700))
    precondition(abs(host.frames[a]!.x - host.frames[b]!.x) < 1, "Narrow single column")
    precondition(host.frames[a]!.y != host.frames[b]!.y, "Narrow grid rows")
    click("Wrapping row")
    click("Item 1")
    precondition(has("Item 1 selected."), "Wrapped native button")
    click("Stack")
    click("Use base button")
    precondition(has("Base button selected."), "Stack native button")
    let badge = host.views[id("Overlay badge")]!
    precondition(badge.superview!.subviews.last === badge, "Badge stacking")
  }
  precondition(host.close() == nil)
  print("PASS: Eidos layout native controls, keyed identity, responsive geometry and stack order")
  exit(0)
}
