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
