#if !os(macOS)
  import UIKit

  struct LabelMeasurementKey: Hashable {
    let text: String?
    let font: UIFont
    let width, height, preferredWidth, minimumScale: CGFloat
    let lines, breakMode, direction, alignment, baseline: Int
    let breakStrategy: UInt
    let adjustsFont, tightens: Bool
  }

  final class LabelMeasurements {
    var values: [LabelMeasurementKey: CGSize] = [:]
    var textBytes = 0

    func clear() {
      values.removeAll(keepingCapacity: true)
      textBytes = 0
    }

    // UIKit synthesizes attributedText even for labels configured with plain text.
    func size(ofPlainLabel label: UILabel, fitting proposal: CGSize) -> CGSize {
      guard type(of: label) == UILabel.self, let font = label.font
      else { return label.sizeThatFits(proposal) }
      let text = label.text
      let bytes = (text?.utf16.count ?? 0) * 2
      guard bytes <= 65_536 else { return label.sizeThatFits(proposal) }
      let key = LabelMeasurementKey(
        text: text, font: font, width: proposal.width, height: proposal.height,
        preferredWidth: label.preferredMaxLayoutWidth, minimumScale: label.minimumScaleFactor,
        lines: label.numberOfLines, breakMode: label.lineBreakMode.rawValue,
        direction: label.effectiveUserInterfaceLayoutDirection.rawValue,
        alignment: label.textAlignment.rawValue, baseline: label.baselineAdjustment.rawValue,
        breakStrategy: label.lineBreakStrategy.rawValue,
        adjustsFont: label.adjustsFontSizeToFitWidth,
        tightens: label.allowsDefaultTighteningForTruncation)
      if let size = values[key] { return size }
      let size = label.sizeThatFits(proposal)
      if values.count >= 256 || textBytes + bytes > 65_536 { clear() }
      values[key] = size
      textBytes += bytes
      return size
    }
  }
#endif
