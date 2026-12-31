// Typecheck as an external client of a macOS host built with
// -D EIDOS_COMPOSITION_PROBE. The client owns the host and its root.
import EidosHost
import SwiftUI

@MainActor
struct TemplateProbeConsumer<Surface: View>: View {
  let surface: Surface
  let probe: EidosTemplateProbe

  var body: some View {
    surface.overlay { EidosTemplateOverlay(probe: probe) }
  }
}

@MainActor
func checkProjection(_ probe: EidosTemplateProbe, expectedCount: Int) {
  precondition(expectedCount > 0 && probe.templateCount == expectedCount)
  precondition(probe.mountedCount == expectedCount)
}

@MainActor
func isolatedCapture<Surface: View>(_ surface: Surface, host: EidosHost,
                                    iconID: String, inputID: String,
                                    useTint: Bool, separateField: Bool, tracksLayout: Bool = false) -> some View {
  let probe = EidosTemplateProbe(host: host, tintOpacityFor: useTint ? iconID : nil)
  let input = separateField ? EidosIsolatedInput(host: host, automationID: inputID, tracksLayout: tracksLayout) : nil
  precondition(!separateField || input != nil)
  return surface.overlay { input }.overlay { EidosTemplateOverlay(probe: probe) }
}

@MainActor
func checkInput(_ input: EidosIsolatedInput, frame: CGRect, selection: NSRange?) {
  precondition(input.isAligned && input.currentFrame == frame)
  if let selection { precondition(input.activeSelection == selection) }
}

@MainActor
func semanticCapture(host: EidosHost, iconID: String, inputID: String,
                     primary: Bool, controlInk: Bool) -> (EidosTemplateProbe, EidosIsolatedInput) {
  let probe = EidosTemplateProbe(host: host, tintOpacityFor: iconID, usesSwiftUIPrimary: primary)
  let field = EidosIsolatedInput(host: host, automationID: inputID, tracksLayout: true,
                                 usesControlTextColor: controlInk, waitForInitialFocus: true)!
  _ = field.focusDiagnostics
  precondition(!controlInk || field.usesControlTextColor)
  precondition(probe.swiftUIPrimaryCount == 0)
  return (probe, field)
}

@MainActor
func orderedCapture<Surface: View>(_ surface: Surface, input: EidosIsolatedInput,
                                   probe: EidosTemplateProbe, iconID: String) -> some View {
  surface
    .overlay { EidosTemplateOverlay(probe: probe, partition: .only(iconID)) }
    .overlay { input }
    .overlay { EidosTemplateOverlay(probe: probe, partition: .excluding(iconID)) }
}
