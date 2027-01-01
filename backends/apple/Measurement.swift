#if os(macOS)
  import AppKit
  import CoreText
  import SwiftUI

  struct NativeLabelInk: View {
    let text: String
    let font: NSFont
    let color: Color
    let truncation: Text.TruncationMode?
    let alignment: Alignment

    var body: some View {
      Text(verbatim: text)
        .font(Font(font))
        .foregroundColor(color)
        .lineLimit(1)
        .truncationMode(truncation ?? .tail)
        .fixedSize(horizontal: truncation == nil, vertical: true)
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: alignment)
        .clipped()
        .allowsHitTesting(false)
        .accessibilityHidden(true)
    }
  }

  final class NativeLabelHostingView: NSHostingView<NativeLabelInk> {
    override func hitTest(_ point: NSPoint) -> NSView? { nil }
    override var acceptsFirstResponder: Bool { false }
  }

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

    private var swiftUIRequested = false
    private var ink: NativeLabelHostingView?

    func requestSwiftUIText() {
      swiftUIRequested = true
      refreshInk()
    }

    func refreshInk() {
      guard swiftUIRequested else { return }
      guard insetFree, !decorative, !isSelectable, maximumNumberOfLines == 1 else {
        ink?.removeFromSuperview()
        ink = nil
        needsDisplay = true
        return
      }
      let foreground = isEnabled ? textColor ?? .labelColor : NSColor.disabledControlTextColor
      let color: Color = foreground == .labelColor ? .primary
        : foreground == .secondaryLabelColor ? .secondary : Color(nsColor: foreground)
      let rtl = userInterfaceLayoutDirection == .rightToLeft
      let placement: Alignment
      switch alignment {
      case .center: placement = .center
      case .left: placement = rtl ? .trailing : .leading
      case .right: placement = rtl ? .leading : .trailing
      default: placement = .leading
      }
      let content = NativeLabelInk(text: stringValue, font: line().font, color: color,
        truncation: lineBreakMode == .byTruncatingMiddle ? .middle : (lineBreakMode == .byTruncatingTail ? .tail : nil),
        alignment: placement)
      if let ink {
        ink.rootView = content
      } else {
        let host = NativeLabelHostingView(rootView: content)
        if #available(macOS 13.0, *) { host.sizingOptions = [] }
        host.frame = bounds
        host.autoresizingMask = [.width, .height]
        host.setAccessibilityElement(false)
        host.setAccessibilityChildren([])
        ink = host
        addSubview(host)
        needsDisplay = true
      }
    }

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
        refreshInk()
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
      guard ink == nil else { return }
      guard insetFree else { return super.draw(dirtyRect) }
      guard let context = NSGraphicsContext.current?.cgContext, !bounds.isEmpty else { return }
      let value = line()
      var shaped = value.shaped
      if value.size.width > bounds.width, lineBreakMode == .byTruncatingTail || lineBreakMode == .byTruncatingMiddle {
        let token = shape("…", font: value.font)
        let mode: CTLineTruncationType = lineBreakMode == .byTruncatingMiddle ? .middle : .end
        guard let truncated = CTLineCreateTruncatedLine(shaped, bounds.width, mode, token) else { return }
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
