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

@_silgen_name("overflow_create") func overflowCreate() -> OpaquePointer?
let overflowHost = EidosHost(application: overflowCreate()!, registry: EidosNativeRegistry())
overflowHost.lifecycle(0)
overflowHost.resize(CGSize(width: 140, height: 64))
let last = label("Last", in: overflowHost.root)!
let beforeRead = last.frame
let rootBeforeRead = overflowHost.root.frame
let overflow = overflowHost.horizontalOverflow
precondition(overflow.left == 0 && overflow.right > 0)
precondition(overflowHost.horizontalOverflow == overflow)
precondition(last.frame == beforeRead && overflowHost.root.frame == rootBeforeRead)
_ = overflowHost.sizeThatFits(width: 240)
precondition(overflowHost.horizontalOverflow == (0, 0))
_ = overflowHost.sizeThatFits(width: 140)
precondition(overflowHost.horizontalOverflow == overflow)
precondition(overflowHost.close() == nil && overflowHost.horizontalOverflow == (0, 0))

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
func imageView(_ id: String? = nil, in view: NSView) -> NSImageView? {
  if let image = view as? NSImageView, id == nil || image.accessibilityIdentifier() == id {
    return image
  }
  for child in view.subviews {
    if let image = imageView(id, in: child) { return image }
  }
  return nil
}
let action = button(in: fields.root)!
let glyph = imageView(in: action)!
precondition(glyph.image?.isTemplate == true && glyph.image?.size == artwork.size)
precondition(!glyph.isAccessibilityElement() && action.accessibilityLabel() == "Inspect")
precondition(retained?.textColor == NSColor.labelColor && glyph.contentTintColor == NSColor.labelColor)
// A window can expose a control's cell directly, bypassing its view.
@MainActor func checkImagePeers(_ window: NSWindow, _ decorative: [NSImageView],
                               _ named: NSImageView, _ button: NSButton) {
  var seen = Set<ObjectIdentifier>()
  var labels = Set<String>()
  func visit(_ node: AnyObject) {
    guard seen.insert(ObjectIdentifier(node)).inserted else { return }
    for image in decorative {
      precondition(node !== image && node !== image.cell, "Decorative image exposed to accessibility")
    }
    guard let peer = node as? NSAccessibilityProtocol else { return }
    if let label = peer.accessibilityLabel() { labels.insert(label) }
    for child in NSAccessibility.unignoredChildren(from: peer.accessibilityChildren() ?? []) {
      visit(child as AnyObject)
    }
  }
  visit(window)
  for image in decorative {
    precondition(image.cell is NSImageCell && !image.isAccessibilityElement())
    precondition(!image.acceptsFirstResponder && !image.canBecomeKeyView)
  }
  for control: NSControl in [named, button] {
    precondition(seen.contains(ObjectIdentifier(control)) || seen.contains(ObjectIdentifier(control.cell!)))
  }
  precondition(labels.contains("Search tools") && labels.contains("Inspect"))
}
let boundsSize = fields.sizeThatFits(width: 360)
let hidden = NSWindow(contentRect: NSRect(origin: .zero, size: boundsSize),
                      styleMask: [.titled], backing: .buffered, defer: false)
hidden.contentView = fields.root
fields.root.setFrameSize(boundsSize)
let magnifier = imageView("decorative.search", in: fields.root)!
let named = imageView("named.search", in: fields.root)!
precondition(magnifier.image?.isTemplate == true && magnifier.frame.size == artwork.size)
precondition(abs(magnifier.alphaValue - 0.8) < 0.001 && magnifier.contentTintColor == NSColor.labelColor)
for (mode, alpha) in [("preserve", CGFloat(1)), ("default", 0.5), ("preserve", 1)] {
  precondition(fields.updateSnapshot(Data(mode.utf8)))
  _ = fields.sizeThatFits(width: 360)
  settle()
  precondition(!hidden.isVisible)
  MainActor.assumeIsolated { checkImagePeers(hidden, [magnifier, glyph], named, action) }
  precondition(!action.isEnabled && !action.isAccessibilityEnabled())
  precondition(imageView(in: action) === glyph && glyph.superview?.alphaValue == alpha)
}
// AppKit shares one field editor across both controls in this hidden window.
MainActor.assumeIsolated {
  let ordinary = input("ordinary", in: fields.root)!
  let aligned = retained!
  precondition(hidden.makeFirstResponder(ordinary))
  let editor = ordinary.currentEditor() as! NSTextView
  let defaultInk = editor.selectedTextAttributes[.foregroundColor] as? NSColor
  let selectionFill = editor.selectedTextAttributes[.backgroundColor] as? NSColor
  func checkSelectionInk(_ expected: NSColor?) {
    precondition(editor.selectedTextAttributes[.foregroundColor] as? NSColor == expected)
    precondition(editor.selectedTextAttributes[.backgroundColor] as? NSColor == selectionFill)
    precondition(!hidden.isVisible)
  }
  precondition(hidden.makeFirstResponder(aligned) && aligned.currentEditor() === editor)
  checkSelectionInk(nil)
  editor.setMarkedText("に", selectedRange: NSRange(location: 0, length: 1),
                       replacementRange: NSRange(location: 1, length: 2))
  precondition(editor.hasMarkedText())
  var submits: [String] = []
  fields.onIntent = { submits.append(String(decoding: $0, as: UTF8.self)) }
  @MainActor func submit(_ field: NSTextField) -> Bool {
    fields.control(field, textView: editor, doCommandBy: #selector(NSResponder.insertNewline(_:)))
  }
  let marked = editor.markedRange()
  let selection = editor.selectedRange()
  let composing = editor.string
  @MainActor func tab(_ field: NSTextField) -> Bool {
    fields.control(field, textView: editor, doCommandBy: #selector(NSResponder.insertTab(_:)))
  }
  precondition(!tab(ordinary) && !tab(aligned))
  precondition(!submit(aligned))
  for mode in ["default", "preserve"] {
    precondition(fields.updateSnapshot(Data(mode.utf8)))
    _ = fields.sizeThatFits(width: 360)
    settle()
    precondition(aligned.currentEditor() === editor && editor.hasMarkedText())
    precondition(editor.markedRange() == marked && editor.selectedRange() == selection)
    precondition(editor.string == composing)
    checkSelectionInk(mode == "default" ? defaultInk : nil)
  }
  precondition(submits.isEmpty)
  editor.unmarkText()
  let query = "文🌐かな"
  editor.insertText(query, replacementRange: NSRange(location: 0, length: editor.string.utf16.count))
  settle()
  let caret = NSRange(location: 1, length: 0)
  for count in 1...2 {
    editor.setSelectedRange(caret)
    precondition(submit(aligned))
    settle()
    precondition(submits == Array(repeating: "aligned", count: count))
    precondition(editor.string == query && editor.selectedRange() == NSRange(location: 0, length: query.utf16.count))
  }
  editor.setSelectedRange(caret)
  precondition(submit(aligned))
  precondition(hidden.makeFirstResponder(ordinary) && ordinary.currentEditor() === editor)
  editor.setSelectedRange(caret)
  settle()
  precondition(ordinary.currentEditor() === editor && editor.selectedRange() == caret)
  precondition(submit(ordinary))
  settle()
  precondition(editor.selectedRange() == caret)
  precondition(submits == ["aligned", "aligned", "aligned", "ordinary"])
  checkSelectionInk(defaultInk)
  precondition(hidden.makeFirstResponder(aligned))
  precondition(fields.updateSnapshot(Data("hide-on-submit".utf8)))
  settle()
  precondition(submit(aligned))
  settle()
  precondition(aligned.isHiddenOrHasHiddenAncestor && aligned.currentEditor() == nil)
  precondition(submits == ["aligned", "aligned", "aligned", "ordinary", "aligned"])
  precondition(hidden.makeFirstResponder(ordinary))
  precondition(!tab(ordinary))
  settle()
  precondition(submits.count == 5)
  precondition(fields.updateSnapshot(Data("preserve".utf8)))
  settle()
  precondition(tab(ordinary))
  settle()
  precondition(ordinary.currentEditor() === editor && submits.count == 6 && submits.last == "completion")
  precondition(!fields.control(ordinary, textView: editor, doCommandBy: #selector(NSResponder.insertBacktab(_:))))
  editor.setMarkedText("語", selectedRange: NSRange(location: 0, length: 1),
                       replacementRange: NSRange(location: 0, length: 1))
  precondition(editor.hasMarkedText() && !tab(ordinary) && !submit(ordinary))
  editor.unmarkText()
  settle()
  precondition(submits.count == 6)
  precondition(fields.updateSnapshot(Data("preserve".utf8)))
  settle()
  precondition(hidden.makeFirstResponder(aligned))
  checkSelectionInk(nil)
  precondition(hidden.makeFirstResponder(nil))
  checkSelectionInk(defaultInk)
  precondition(hidden.makeFirstResponder(aligned))
  checkSelectionInk(nil)
  fields.close()
  checkSelectionInk(defaultInk)
  hidden.contentView = nil
}

@_silgen_name("switch_admission_create") func switchAdmissionCreate() -> OpaquePointer?
func findSwitch(in view: NSView) -> NSSwitch? {
  if let control = view as? NSSwitch { return control }
  for child in view.subviews {
    if let control = findSwitch(in: child) { return control }
  }
  return nil
}
do {
  let host = EidosHost(application: switchAdmissionCreate()!, registry: EidosNativeRegistry())
  var edits: [Data] = []
  host.onIntent = { edits.append($0) }
  host.lifecycle(0)
  _ = host.sizeThatFits(width: 180)
  let control = findSwitch(in: host.root)!
  let target = control.target!
  let action = control.action!
  func deliver(_ sender: NSSwitch) {
    precondition(NSApp.sendAction(action, to: target, from: sender))
    settle()
    precondition(edits == [Data("on".utf8)])
  }
  precondition(control.isEnabled && control.state == .off)
  control.state = .on
  deliver(control)

  let impostor = NSSwitch(frame: .zero)
  impostor.tag = control.tag
  impostor.state = .off
  deliver(impostor)
  precondition(control.state == .on)
  precondition(host.updateSnapshot(Data("disabled".utf8)))
  settle()
  precondition(findSwitch(in: host.root) === control && !control.isEnabled)
  control.state = .off
  deliver(control)
  precondition(control.state == .on)

  precondition(host.updateSnapshot(Data("removed".utf8)))
  settle()
  precondition(findSwitch(in: host.root) == nil)
  deliver(control)
  precondition(host.updateSnapshot(Data("enabled".utf8)))
  settle()
  let replacement = findSwitch(in: host.root)!
  precondition(replacement !== control && replacement.isEnabled && replacement.state == .off)
  deliver(control)
  precondition(host.close() == nil)
  replacement.state = .on
  deliver(replacement)
}

@_silgen_name("scroll_viewport_create") func scrollViewportCreate() -> OpaquePointer?
do {
  let host = EidosHost(application: scrollViewportCreate()!, registry: EidosNativeRegistry())
  host.lifecycle(0)
  host.resize(CGSize(width: 480, height: 300))
  let title = label("Viewport heading", in: host.root)!
  let trailing = button(in: host.root)!
  let scroll = title.enclosingScrollView!
  let document = scroll.documentView!
  precondition(document.frame.width == scroll.contentView.bounds.width)
  for style in [NSScroller.Style.legacy, .overlay] {
    scroll.scrollerStyle = style
    settle()
    precondition(document.frame.width == scroll.contentView.bounds.width)
    for width: CGFloat in [480, 370, 480] {
      host.resize(CGSize(width: width, height: 300))
      host.root.layoutSubtreeIfNeeded()
      settle()
      let clip = scroll.contentView.bounds
      let heading = title.convert(title.bounds, to: document)
      let action = trailing.convert(trailing.bounds, to: document)
      precondition(scroll.scrollerStyle == style && scroll.frame.width == width)
      precondition(clip.width > 0 && document.frame.height > clip.height)
      precondition(style == .legacy ? clip.width < width : clip.width == width)
      precondition(document.frame.width == clip.width)
      precondition(heading.minX == 0 && heading.width == clip.width)
      precondition(action.width > 0 && action.minX >= 0 && action.maxX == clip.width)
    }
  }
  precondition(host.close() == nil)
}
