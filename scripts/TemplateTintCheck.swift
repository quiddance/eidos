#if os(macOS) && EIDOS_COMPOSITION_PROBE
import AppKit
import SwiftUI

@main
enum TemplateTintCheck {
  static func main() {
    typealias Gate = IsolatedInputLayout.InitialFocus
    for active in [true, false] {
      var gate = Gate.armed
      precondition(gate.evaluate(valid: true, attached: false, active: active) == .wait)
      precondition(gate.evaluate(valid: true, attached: true, active: false) == .wait)
      precondition(gate.evaluate(valid: true, attached: true, active: true) == .deliver)
      precondition(!gate.pending && gate == .attempting)
    }
    var rejected = Gate.armed
    precondition(rejected.evaluate(valid: false, attached: true, active: true) == .cancel)
    precondition(!rejected.pending)
    var detached = Gate.cancelled
    precondition(detached.evaluate(valid: true, attached: true, active: true) == .cancel)
    var ordinary = Gate.idle
    precondition(ordinary.evaluate(valid: true, attached: false, active: false) == .deliver)
    typealias Placement = IsolatedInputLayout.Placement
    var last: Placement?
    for width: CGFloat in [360, 276, 330, 276] {
      let bounds = CGRect(x: 0, y: 0, width: width, height: 40)
      var logical = CGRect(x: 30, y: 8, width: width - 160, height: 24)
      let next = Placement.resolve(logical, outset: 2, bounds: bounds)!
      precondition(next != last && next.frame == CGRect(x: 28, y: 8, width: width - 156, height: 24))
      last = next
      logical.origin.x += 1
      precondition(Placement.resolve(logical, outset: 2, bounds: bounds)!.frame == next.frame.offsetBy(dx: 1, dy: 0))
      logical.origin.x = 1
      precondition(Placement.resolve(logical, outset: 2, bounds: bounds) == nil)
      logical.origin.x = 30
      logical.size.width = 0
      let collapsed = Placement.resolve(logical, outset: 2, bounds: bounds)!
      precondition(collapsed.frame == logical && collapsed != next)
      precondition(Placement.resolve(logical, outset: 0, bounds: bounds)?.frame == logical)
      precondition(Placement.resolve(logical.offsetBy(dx: -31, dy: 0), outset: 2, bounds: bounds) == nil)
      precondition(Placement.resolve(logical.offsetBy(dx: width, dy: 0), outset: 2, bounds: bounds) == nil)
      logical.size.width = width - 160
      precondition(Placement.resolve(logical, outset: 2, bounds: bounds) == next)
      logical.size.width = -1
      precondition(Placement.resolve(logical, outset: 2, bounds: bounds) == nil)
      logical.size = CGSize(width: 20, height: 0)
      precondition(Placement.resolve(logical, outset: 2, bounds: bounds) == nil)
    }
    typealias Partition = EidosTemplateOverlay.Partition
    let symbols: [UInt32: String] = [1: "first", 2: "target", 3: "last"]
    let ids: [UInt32] = [1, 2, 3]
    precondition(ids.filter(Partition.all.membership(in: symbols)) == ids)
    for table in [symbols, [1: "first", 2: "target", 3: "target"], [1: "first", 3: "last"]] {
      let only = Partition.only("target").membership(in: table)
      let other = Partition.excluding("target").membership(in: table)
      precondition(ids.allSatisfy { only($0) != other($0) })
      precondition(ids.filter(only) == (table == symbols ? [2] : []))
      precondition(ids.filter(other) == (table == symbols ? [1, 3] : ids))
      precondition([1, 3].filter(only).isEmpty)
    }
    typealias Probe = EidosTemplateProbe
    precondition(Probe.uniqueTarget(nil, in: [1: "glyph"]) == nil)
    precondition(Probe.uniqueTarget("glyph", in: [1: "glyph", 2: "glyph"]) == nil)
    precondition(Probe.uniqueTarget("glyph", in: [1: "other", 2: "glyph"]) == 2)
    precondition(Probe.Ink(nil, leafAlpha: 0.8, targeted: true).factor == 1)
    precondition(Probe.Ink(.red, leafAlpha: 1, targeted: true).factor == 1)
    precondition(Probe.Ink(.red, leafAlpha: 0.8, targeted: false).factor == 1)
    let primary = Probe.Ink(.labelColor, leafAlpha: 0.8, targeted: true, usesSwiftUIPrimary: true)
    precondition(primary.usesSwiftUIPrimary)
    precondition(!Probe.Ink(.labelColor, leafAlpha: 0.8, targeted: true).usesSwiftUIPrimary)
    precondition(!Probe.Ink(.red, leafAlpha: 0.8, targeted: false, usesSwiftUIPrimary: true).usesSwiftUIPrimary)
    precondition(!Probe.Ink(nil, leafAlpha: 0.8, targeted: true, usesSwiftUIPrimary: true).usesSwiftUIPrimary)
    let source = NSColor(name: nil) { appearance in
      NSColor.red.withAlphaComponent(appearance.name == .darkAqua ? 0.5 : 0.25)
    }
    let tint = Probe.Ink(source, leafAlpha: 0.8, targeted: true).tint!
    for name in [NSAppearance.Name.aqua, .darkAqua] {
      NSAppearance(named: name)!.performAsCurrentDrawingAppearance {
        let reference = NSColor(SwiftUI.Color.primary.opacity(0.8))
        precondition(primary.tint!.usingColorSpace(.sRGB)! == reference.usingColorSpace(.sRGB)!)
        let semantic = Probe.Ink(.labelColor, leafAlpha: 0.8, targeted: true).tint!
        precondition(abs(semantic.alphaComponent - NSColor.labelColor.alphaComponent * 0.8) < 0.00001)
        let expected: CGFloat = name == .darkAqua ? 0.4 : 0.2
        precondition(abs(tint.alphaComponent - expected) < 0.00001)
      }
    }
  }
}
#endif
