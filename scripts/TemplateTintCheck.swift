#if os(macOS) && EIDOS_COMPOSITION_PROBE
import AppKit

@main
enum TemplateTintCheck {
  static func main() {
    typealias Probe = EidosTemplateProbe
    precondition(Probe.uniqueTarget(nil, in: [1: "glyph"]) == nil)
    precondition(Probe.uniqueTarget("glyph", in: [1: "glyph", 2: "glyph"]) == nil)
    precondition(Probe.uniqueTarget("glyph", in: [1: "other", 2: "glyph"]) == 2)
    precondition(Probe.Ink(nil, leafAlpha: 0.8, targeted: true).factor == 1)
    precondition(Probe.Ink(.red, leafAlpha: 1, targeted: true).factor == 1)
    precondition(Probe.Ink(.red, leafAlpha: 0.8, targeted: false).factor == 1)
    let source = NSColor(name: nil) { appearance in
      NSColor.red.withAlphaComponent(appearance.name == .darkAqua ? 0.5 : 0.25)
    }
    let tint = Probe.Ink(source, leafAlpha: 0.8, targeted: true).tint!
    for name in [NSAppearance.Name.aqua, .darkAqua] {
      NSAppearance(named: name)!.performAsCurrentDrawingAppearance {
        let semantic = Probe.Ink(.labelColor, leafAlpha: 0.8, targeted: true).tint!
        precondition(abs(semantic.alphaComponent - NSColor.labelColor.alphaComponent * 0.8) < 0.00001)
        let expected: CGFloat = name == .darkAqua ? 0.4 : 0.2
        precondition(abs(tint.alphaComponent - expected) < 0.00001)
      }
    }
  }
}
#endif
