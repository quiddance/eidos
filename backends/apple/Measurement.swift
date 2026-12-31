#if os(macOS)
  import AppKit
  import CoreText

  // Keep the native label cell for accessibility. Only the opt-in single line
  // bypasses the cell's horizontal padding, in both layout and drawing.
  final class NativeTextLabelCell: NSTextFieldCell {
    override func accessibilityValue() -> Any? {
      (controlView as? NativeTextLabel)?.spokenValue ?? super.accessibilityValue()
    }
  }

  final class NativeTextLabel: NSTextField {
    override class var cellClass: AnyClass? { get { NativeTextLabelCell.self } set {} }
    var spokenValue: String?
    override func accessibilityValue() -> String? { spokenValue ?? super.accessibilityValue() }

    var insetFree = false {
      didSet {
        guard insetFree != oldValue else { return }
        cached = nil
        invalidateIntrinsicContentSize()
        needsDisplay = true
      }
    }

    var decorative = false {
      didSet {
        guard decorative != oldValue, insetFree else { return }
        invalidateIntrinsicContentSize()
        needsDisplay = true
      }
    }

    private struct Line {
      let text: String
      let font: NSFont
      let shaped: CTLine
      let size: NSSize
      let baseline: CGFloat
    }
    private var cached: Line?

    private func shape(_ text: String, font: NSFont) -> CTLine {
      CTLineCreateWithAttributedString(NSAttributedString(string: text, attributes: [
        .font: font, NSAttributedString.Key(kCTForegroundColorFromContextAttributeName as String): true
      ]))
    }

    private func line() -> Line {
      let text = stringValue
      let font = font ?? NSFont.systemFont(ofSize: NSFont.systemFontSize)
      if let cached, cached.font == font, cached.text == text { return cached }
      let shaped = shape(text, font: font)
      var ascent: CGFloat = 0, descent: CGFloat = 0, leading: CGFloat = 0
      let width = CTLineGetTypographicBounds(shaped, &ascent, &descent, &leading)
      if text.isEmpty {
        ascent = font.ascender
        descent = -font.descender
        leading = font.leading
      }
      let result = Line(text: text, font: font, shaped: shaped,
        size: NSSize(width: ceil(width), height: ceil(ascent + descent + leading)),
        baseline: (ascent - descent) / 2)
      cached = result
      return result
    }

    override var intrinsicContentSize: NSSize {
      guard insetFree else { return super.intrinsicContentSize }
      var size = line().size
      if !decorative { size.height = super.intrinsicContentSize.height }
      return size
    }
    override var fittingSize: NSSize { insetFree ? intrinsicContentSize : super.fittingSize }

    override func draw(_ dirtyRect: NSRect) {
      guard insetFree else { return super.draw(dirtyRect) }
      guard let context = NSGraphicsContext.current?.cgContext, !bounds.isEmpty else { return }
      let value = line()
      var shaped = value.shaped
      if lineBreakMode == .byTruncatingTail, value.size.width > bounds.width {
        let token = shape("…", font: value.font)
        guard let truncated = CTLineCreateTruncatedLine(shaped, bounds.width, .end, token) else { return }
        shaped = truncated
      }
      context.saveGState()
      defer { context.restoreGState() }
      context.clip(to: bounds)
      if isFlipped {
        context.translateBy(x: 0, y: bounds.minY + bounds.maxY)
        context.scaleBy(x: 1, y: -1)
      }
      context.textMatrix = .identity
      context.setFillColor((isEnabled ? textColor ?? .labelColor : .disabledControlTextColor).cgColor)
      let flush = alignment == .center ? 0.5 : (userInterfaceLayoutDirection == .rightToLeft ? 1.0 : 0.0)
      let offset = CTLineGetPenOffsetForFlush(shaped, flush, bounds.width)
      // Decorative glyphs center in their slot. Text follows the native cell baseline.
      let baseline = decorative ? bounds.midY - value.baseline : bounds.maxY - firstBaselineOffsetFromTop
      context.textPosition = CGPoint(x: bounds.minX + offset, y: baseline)
      CTLineDraw(shaped, context)
    }
  }
#else
  import UIKit

  final class NativeSelectableText: UITextView {
    var focusChanged: (() -> Void)?
    init(_ value: String) {
      super.init(frame: .zero, textContainer: nil)
      isEditable = false
      isSelectable = true
      isScrollEnabled = false
      textContainerInset = .zero
      textContainer.lineFragmentPadding = 0
      contentInsetAdjustmentBehavior = .never
      isOpaque = false
      backgroundColor = .clear
      textColor = .label
      font = .preferredFont(forTextStyle: .body)
      adjustsFontForContentSizeCategory = true
      text = value
    }
    required init?(coder: NSCoder) { fatalError("init(coder:)") }
    override func becomeFirstResponder() -> Bool {
      let accepted = super.becomeFirstResponder()
      if accepted { focusChanged?() }
      return accepted
    }
    override func resignFirstResponder() -> Bool {
      let accepted = super.resignFirstResponder()
      if accepted { focusChanged?() }
      return accepted
    }
    func measuredSize(_ proposal: CGSize) -> CGSize {
      // UITextView normally consumes the proposed width, even for a short label.
      let natural = attributedText.boundingRect(
        with: CGSize(width: CGFloat.greatestFiniteMagnitude, height: CGFloat.greatestFiniteMagnitude),
        options: [.usesLineFragmentOrigin, .usesFontLeading], context: nil)
      let width = min(proposal.width, ceil(natural.width))
      let fit = sizeThatFits(CGSize(width: max(1, width), height: .greatestFiniteMagnitude))
      return CGSize(width: width, height: ceil(fit.height))
    }
  }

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
