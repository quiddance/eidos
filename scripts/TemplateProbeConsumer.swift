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
                                    useTint: Bool, separateField: Bool) -> some View {
  let probe = EidosTemplateProbe(host: host, tintOpacityFor: useTint ? iconID : nil)
  let input = separateField ? EidosIsolatedInput(host: host, automationID: inputID) : nil
  precondition(!separateField || input != nil)
  return surface.overlay { input }.overlay { EidosTemplateOverlay(probe: probe) }
}
