import AppKit
import CoreText
import EidosHost

@_silgen_name("details_create") func detailsCreate() -> OpaquePointer?

func button(in view: NSView) -> NSButton? {
  if let control = view as? NSButton { return control }
  for child in view.subviews {
    if let control = button(in: child) { return control }
  }
  return nil
}
func label(_ text: String, in view: NSView) -> NSTextField? {
  if let field = view as? NSTextField, field.stringValue == text { return field }
  for child in view.subviews {
    if let field = label(text, in: child) { return field }
  }
  return nil
}
func checkWrapping(_ field: NSTextField) {
  let bounds = NSRect(x: 0, y: 0, width: field.frame.width, height: .greatestFiniteMagnitude)
  let measured = field.cell!.cellSize(forBounds: bounds).height
  precondition(measured > 0 && abs(field.frame.height - measured) <= 1)
}
func settle() { RunLoop.main.run(until: Date(timeIntervalSinceNow: 0.08)) }

_ = NSApplication.shared
let a = EidosHost()
let b = EidosHost(application: detailsCreate()!, registry: EidosNativeRegistry())
var sizes: [CGSize] = []
var actions: [Data] = []
a.onPreferredSizeChanged = { sizes.append($0) }
a.onIntent = { actions.append($0) }
b.onIntent = { _ in fatalError("misrouted intent") }
a.lifecycle(0)
b.lifecycle(0)
let empty = a.sizeThatFits(width: 180)
let original = b.sizeThatFits(width: 180)
precondition(empty.height > 0)
for root in [a.root, b.root] {
  let refresh = button(in: root)!
  precondition(refresh.accessibilityIdentifier() == "details.refresh" && refresh.title == "Refresh")
}
let heading = label("Overview", in: a.root)!
let headingCell = heading.cell!
func checkLabelAdvance(_ field: NSTextField) {
  let line = CTLineCreateWithAttributedString(
    NSAttributedString(string: field.stringValue, attributes: [.font: field.font!]))
  let advance = ceil(CTLineGetTypographicBounds(line, nil, nil, nil))
  let reference = NSTextField(labelWithString: field.stringValue)
  reference.font = field.font
  reference.maximumNumberOfLines = 1
  reference.lineBreakMode = field.lineBreakMode
  reference.frame.size = reference.fittingSize
  precondition(field.fittingSize.height == reference.intrinsicContentSize.height)
  precondition(abs(field.firstBaselineOffsetFromTop - reference.firstBaselineOffsetFromTop) < 0.01)
  precondition(abs(field.frame.width - CGFloat(advance)) < 0.01,
               "label width includes space outside the typographic advance")
}
checkLabelAdvance(heading)
let defaultLabel = headingCell.accessibilityLabel()
let text = Data(String(repeating: "A wrapping label with several words. ", count: 6).utf8)
precondition(a.updateSnapshot(text))
let wide = a.sizeThatFits(width: 480)
// AppKit can expose the cell itself as the static text accessibility peer.
checkLabelAdvance(heading)
precondition(heading.stringValue == "Overview" && heading.cell === headingCell)
precondition(heading.accessibilityLabel() == "Overview, message available")
precondition(headingCell.accessibilityLabel() == "Overview, message available")
let narrow = a.sizeThatFits(width: 180)
precondition(narrow.height > wide.height && wide.height > empty.height)
precondition(b.sizeThatFits(width: 180) == original)
settle()
precondition(sizes == [narrow] && a.root.intrinsicContentSize.height == narrow.height)
button(in: a.root)!.performClick(nil)
settle()
precondition(actions == [Data("refresh".utf8)])
a.invalidate()
precondition(!a.updateSnapshot(Data([0xff])))
precondition(!a.updateSnapshot(Data([0])))
precondition(a.updateSnapshot(Data()))
settle()
precondition(sizes == [narrow, empty])
precondition(heading.cell === headingCell && headingCell.accessibilityLabel() == defaultLabel)
a.resize(CGSize(width: 250, height: 70))
precondition(a.updateSnapshot(text))
settle()
precondition(sizes.count == 2 && a.root.frame.height == 70)
_ = a.sizeThatFits(width: 100)
button(in: a.root)!.performClick(nil)
precondition(a.close() == nil)
settle()
precondition(sizes.count == 2 && actions.count == 1 && !a.updateSnapshot(text))
precondition(b.updateSnapshot(text))
precondition(b.sizeThatFits(width: 180) == narrow)
let message = label(String(decoding: text, as: UTF8.self), in: b.root)!
precondition(message.accessibilityIdentifier() == "details.message")
checkWrapping(message)
precondition(b.sizeThatFits(width: 480) == wide)
checkWrapping(message)
precondition(b.sizeThatFits(width: 180) == narrow)
checkWrapping(message)
settle()
var changes: [CGSize] = []
b.onPreferredSizeChanged = { changes.append($0) }
let shorter = String(repeating: "A different wrapping label. ", count: 3)
precondition(b.updateSnapshot(Data(shorter.utf8)))
settle()
precondition(changes.count == 1 && changes[0].width == 180 && changes[0].height < narrow.height)
precondition(message.stringValue == shorter && b.root.intrinsicContentSize.height == changes[0].height)
checkWrapping(message)
message.font = .systemFont(ofSize: 24)
b.invalidate()
settle()
precondition(changes.count == 2 && changes[1].width == 180 && changes[1].height > changes[0].height)
precondition(b.root.intrinsicContentSize.height == changes[1].height)
checkWrapping(message)
precondition(b.close() == nil)
print("PASS embedded surfaces. Empty, wide and narrow heights", empty.height, wide.height, narrow.height)

@_silgen_name("input_bounds_create") func inputBoundsCreate() -> OpaquePointer?
func input(_ id: String, in view: NSView) -> NSTextField? {
  if let field = view as? NSTextField, field.accessibilityIdentifier() == id { return field }
  for child in view.subviews {
    if let field = input(id, in: child) { return field }
  }
  return nil
}
let artwork = NSImage(size: NSSize(width: 16, height: 16), flipped: true) { rect in
  NSColor.black.setFill()
  NSBezierPath(ovalIn: rect.insetBy(dx: 2, dy: 2)).fill()
  return true
}
let assets = EidosNativeRegistry()
assets.registerTemplateImage("inspect", image: artwork)
precondition(!artwork.isTemplate)
let fields = EidosHost(application: inputBoundsCreate()!, registry: assets)
fields.lifecycle(0)
var retained: NSTextField?
for width: CGFloat in [360, 276, 360] {
  _ = fields.sizeThatFits(width: width)
  let plain = input("ordinary", in: fields.root)!
  let aligned = input("aligned", in: fields.root)!
  precondition(retained == nil || retained === aligned)
  retained = aligned
  precondition(plain.frame.minX == 12 && plain.frame.width == width - 24)
  precondition(aligned.frame.minX == plain.frame.minX - 2)
  precondition(aligned.frame.maxX == plain.frame.maxX + 2 && aligned.frame.height == plain.frame.height)
  for x in [plain.frame.minX - 1, plain.frame.maxX + 1] {
    precondition(aligned.hitTest(NSPoint(x: x, y: aligned.frame.midY)) == nil)
  }
  precondition(aligned.hitTest(NSPoint(x: plain.frame.midX, y: aligned.frame.midY)) != nil)
  precondition(aligned.isEditable && aligned.stringValue == "Sample")
}
func imageView(in view: NSView) -> NSImageView? {
  if let image = view as? NSImageView { return image }
  for child in view.subviews {
    if let image = imageView(in: child) { return image }
  }
  return nil
}
let action = button(in: fields.root)!
let glyph = imageView(in: action)!
precondition(glyph.image?.isTemplate == true && glyph.image?.size == artwork.size)
precondition(!glyph.isAccessibilityElement() && action.accessibilityLabel() == "Inspect")
precondition(retained?.textColor == NSColor.labelColor && glyph.contentTintColor == NSColor.labelColor)
for (mode, alpha) in [("preserve", CGFloat(1)), ("default", 0.5), ("preserve", 1)] {
  precondition(fields.updateSnapshot(Data(mode.utf8)))
  _ = fields.sizeThatFits(width: 360)
  precondition(!action.isEnabled && !action.isAccessibilityEnabled())
  precondition(imageView(in: action) === glyph && glyph.superview?.alphaValue == alpha)
}
fields.close()
