#if os(macOS)
import EidosHost
import SwiftUI

/// Keep this owner alongside the embedded host throughout the mount.
@MainActor
final class PanelLayers {
  let field: EidosProjectedInput
  let images: EidosTemplateLayers
  let leadingID: String

  init?(host: EidosHost, inputID: String, leadingID: String) {
    guard let field = EidosProjectedInput(host: host, automationID: inputID,
                                         usesControlTextColor: true) else { return nil }
    self.field = field
    self.leadingID = leadingID
    images = EidosTemplateLayers(host: host, tintOpacityFor: leadingID)
  }

  func panel<Surface: View>(_ surface: Surface) -> some View {
    ZStack {
      EidosTemplateOverlay(layers: images, partition: .only(leadingID))
      field.zIndex(1)
      surface.zIndex(2)
      EidosTemplateOverlay(layers: images, partition: .excluding(leadingID)).zIndex(3)
    }
  }
}
#endif
