import Foundation
#if os(macOS)
import AppKit
typealias EditorFont = NSFont
typealias EditorColor = NSColor
#else
import UIKit
typealias EditorFont = UIFont
typealias EditorColor = UIColor
#endif

func editingAppend<T: FixedWidthInteger>(_ value: T, to data: inout Data) {
  var little = value.littleEndian
  withUnsafeBytes(of: &little) { data.append(contentsOf: $0) }
}

struct NativeEditorDocument {
  struct Run { let start: UInt32; let end: UInt32; let flags: UInt32; let color: UInt32 }
  let revision: UInt64
  let readOnly: Bool
  let text: String
  let selection: NSRange
  let composition: NSRange?
  let runs: [Run]
  init(_ bytes: Data) {
    var input = NativeControlReader(bytes)
    revision = input.u64(); let serial = input.u64(), flags = input.u32()
    let start = input.u32(), end = input.u32(), markedStart = input.u32(), markedEnd = input.u32()
    let count = Int(input.u32()), runCount = Int(input.u32())
    precondition(revision > 0 && serial == 0 && flags <= 1 && runCount <= 4096)
    text = input.text(count); precondition(!text.contains("\r")); readOnly = flags == 1
    let units = Array(text.utf16)
    func boundary(_ offset: UInt32) -> Bool {
      let i = Int(offset)
      return i <= units.count && (i == 0 || i == units.count || !(0xDC00...0xDFFF).contains(units[i]))
    }
    precondition(start <= end && boundary(start) && boundary(end))
    selection = NSRange(location: Int(start), length: Int(end - start))
    if markedStart == UInt32.max && markedEnd == UInt32.max { composition = nil }
    else {
      precondition(markedStart <= markedEnd && boundary(markedStart) && boundary(markedEnd))
      composition = NSRange(location: Int(markedStart), length: Int(markedEnd - markedStart))
    }
    var parsed: [Run] = [], last: UInt32 = 0
    for _ in 0..<runCount {
      let a = input.u32(), b = input.u32(), bits = input.u32(), color = input.u32()
      precondition(a >= last && a < b && boundary(a) && boundary(b) && bits & ~31 == 0 && (bits & 16 != 0 || color == 0))
      parsed.append(Run(start: a, end: b, flags: bits, color: color)); last = b
    }
    input.end(); runs = parsed
  }
}

#if os(macOS)
final class NativeEditorText: NSTextView {
  weak var editorOwner: NativeEditor?
  private let editingUndo = UndoManager()
  override var undoManager: UndoManager? { editingUndo }
  override func setMarkedText(_ string: Any, selectedRange: NSRange, replacementRange: NSRange) {
    super.setMarkedText(string, selectedRange: selectedRange, replacementRange: replacementRange)
    editorOwner?.changed()
  }
  override func unmarkText() { super.unmarkText(); editorOwner?.changed() }
}
final class NativeEditorContainer: NSScrollView, NativeEditingEnabled {
  weak var editorOwner: NativeEditor?
  func editingEnabled(_ enabled: Bool) { editorOwner?.setEnabled(enabled) }
}
#else
final class NativeEditorTextView: UITextView, NativeEditingEnabled {
  private let editingUndo = UndoManager()
  override var undoManager: UndoManager? { editingUndo }
  weak var editorOwner: NativeEditor?
  func editingEnabled(_ enabled: Bool) { editorOwner?.setEnabled(enabled) }
  override func setMarkedText(_ markedText: String?, selectedRange: NSRange) {
    super.setMarkedText(markedText, selectedRange: selectedRange); editorOwner?.changed()
  }
  override func unmarkText() { super.unmarkText(); editorOwner?.changed() }
}
#endif

final class NativeEditor: NSObject {
  #if os(macOS)
  let text = NativeEditorText(frame: .zero)
  let view = NativeEditorContainer()
  #else
  let text = NativeEditorTextView(frame: .zero)
  var view: UIView { text }
  #endif
  var revision: UInt64 = 0, serial: UInt64 = 0
  var applying = false, disposed = false, enabled = true, readOnly = false
  var previous = Data()
  var knownRuns = Data()
  var accepted = NSAttributedString(string: "")
  var acceptedSelection = NSRange(location: 0, length: 0)
  var focusChanged: ((Bool) -> Void)?
  var baseFont = EditorFont.systemFont(ofSize: 14)
  #if os(macOS)
  var baseColor = EditorColor.textColor
  #else
  var baseColor = EditorColor.label
  #endif
  let emit: (Data) -> Void
  init(label: String, bytes: Data, emit: @escaping (Data) -> Void) {
    self.emit = emit
    super.init()
    #if os(macOS)
    view.editorOwner = self; text.editorOwner = self
    text.isRichText = true; text.allowsUndo = true; text.isVerticallyResizable = true
    text.isHorizontallyResizable = false; text.textContainer?.widthTracksTextView = true
    text.autoresizingMask = [.width]; view.documentView = text; view.hasVerticalScroller = true
    text.setAccessibilityLabel(label); text.delegate = self
    #else
    text.editorOwner = self
    text.allowsEditingTextAttributes = true; text.accessibilityLabel = label; text.delegate = self
    #endif
    update(bytes)
  }
  var storage: NSTextStorage {
    #if os(macOS)
    return text.textStorage!
    #else
    return text.textStorage
    #endif
  }
  var selection: NSRange {
    #if os(macOS)
    return text.selectedRange()
    #else
    return text.selectedRange
    #endif
  }
  var marked: NSRange? {
    #if os(macOS)
    guard text.hasMarkedText() else { return nil }
    let range = text.markedRange(); return range.location == NSNotFound ? nil : range
    #else
    guard let range = text.markedTextRange else { return nil }
    let start = text.offset(from: text.beginningOfDocument, to: range.start)
    return NSRange(location: start, length: text.offset(from: range.start, to: range.end))
    #endif
  }
  func update(_ bytes: Data) {
    precondition(bytes.count >= 8)
    let incoming = UInt64(littleEndian: bytes.withUnsafeBytes { $0.loadUnaligned(as: UInt64.self) })
    guard incoming != revision else { return }
    let next = NativeEditorDocument(bytes)
    guard next.revision != revision else { return }
    applying = true; defer { applying = false }
    let initial = revision == 0
    revision = next.revision; serial = 0; previous = Data()
    if marked != nil { text.unmarkText() }
    let textChanged = storage.string != next.text
    if textChanged { text.undoManager?.removeAllActions(); storage.replaceCharacters(in: NSRange(location: 0, length: storage.length), with: next.text) }
    var nextRuns = Data()
    for run in next.runs {
      editingAppend(run.start, to: &nextRuns); editingAppend(run.end, to: &nextRuns)
      editingAppend(run.flags, to: &nextRuns); editingAppend(run.color, to: &nextRuns)
    }
    if knownRuns != nextRuns || initial || textChanged {
    if !initial && !textChanged { registerStyleUndo(NSAttributedString(attributedString: storage)) }
    let full = NSRange(location: 0, length: storage.length)
    storage.setAttributes([.font: baseFont, .foregroundColor: baseColor], range: full)
    for run in next.runs {
      var attributes: [NSAttributedString.Key: Any] = [:]
      attributes[.font] = runFont(run.flags)
      attributes[Self.fontFlags] = run.flags & 3
      if run.flags & 4 != 0 { attributes[.underlineStyle] = NSUnderlineStyle.single.rawValue }
      if run.flags & 8 != 0 { attributes[.strikethroughStyle] = NSUnderlineStyle.single.rawValue }
      if run.flags & 16 != 0 {
        attributes[.foregroundColor] = EditorColor(red: CGFloat((run.color >> 24) & 255) / 255, green: CGFloat((run.color >> 16) & 255) / 255, blue: CGFloat((run.color >> 8) & 255) / 255, alpha: CGFloat(run.color & 255) / 255)
      }
      storage.addAttributes(attributes, range: NSRange(location: Int(run.start), length: Int(run.end - run.start)))
    }
    }
    knownRuns = nextRuns
    #if os(macOS)
    text.setSelectedRange(next.selection)
    #else
    text.selectedRange = next.selection
    #endif
    readOnly = next.readOnly; text.isEditable = enabled && !readOnly; text.isSelectable = enabled
    accepted = NSAttributedString(attributedString: storage); acceptedSelection = selection
  }
  func changed() {
    guard !applying, !disposed, enabled else { return }
    let units = Array(storage.string.utf16)
    func valid(_ range: NSRange) -> Bool {
      guard range.location <= units.count, range.length <= units.count - range.location else { return false }
      return [range.location, NSMaxRange(range)].allSatisfy { $0 == units.count || !(0xDC00...0xDFFF).contains(units[$0]) }
    }
    guard valid(selection), marked.map(valid) ?? true else { return }
    let normalization = EditorNewlines(storage.string)
    let bytes = Data(normalization.text.utf8)
    guard bytes.count <= 1_048_532, !storage.string.contains("\0") else { rejectEdit(); return }
    var runs = Data(), runCount: UInt32 = 0
    var pending: (start: UInt32, end: UInt32, flags: UInt32, color: UInt32)?
    func finishRun() {
      guard let value = pending else { return }
      let start = normalization.offsets[Int(value.start)], end = normalization.offsets[Int(value.end)]
      guard start < end else { pending = nil; return }
      runCount += 1
      editingAppend(start, to: &runs); editingAppend(end, to: &runs)
      editingAppend(value.flags, to: &runs); editingAppend(value.color, to: &runs)
      pending = nil
    }
    if readOnly {
      // Selection events must retain the application's exact run vector.
      runs = knownRuns; runCount = UInt32(runs.count / 16)
    } else {
    storage.enumerateAttributes(in: NSRange(location: 0, length: storage.length)) { attributes, range, _ in
      var flags: UInt32 = 0, rgba: UInt32 = 0
      flags = runFlags(attributes, base: baseFont)
      if (attributes[.underlineStyle] as? Int ?? 0) != 0 { flags |= 4 }
      if (attributes[.strikethroughStyle] as? Int ?? 0) != 0 { flags |= 8 }
      if let color = attributes[.foregroundColor] as? EditorColor, color != baseColor {
        var r: CGFloat = 0, g: CGFloat = 0, b: CGFloat = 0, a: CGFloat = 0
        #if os(macOS)
        let converted = color.usingColorSpace(.sRGB)
        converted?.getRed(&r, green: &g, blue: &b, alpha: &a)
        let valid = converted != nil
        #else
        let valid = color.getRed(&r, green: &g, blue: &b, alpha: &a)
        #endif
        if valid {
          func byte(_ value: CGFloat) -> UInt32 { UInt32((min(1, max(0, value)) * 255).rounded()) }
          flags |= 16; rgba = byte(r) << 24 | byte(g) << 16 | byte(b) << 8 | byte(a)
        }
      }
      if flags != 0 {
        if let old = pending, old.end == UInt32(range.location), old.flags == flags, old.color == rgba {
          pending = (old.start, UInt32(NSMaxRange(range)), flags, rgba)
        } else {
          finishRun(); pending = (UInt32(range.location), UInt32(NSMaxRange(range)), flags, rgba)
        }
      }
    }
    finishRun()
    }
    guard runCount <= 4096, 44 + bytes.count + runs.count <= 1_048_576 else { rejectEdit(); return }
    var snapshot = Data()
    editingAppend(UInt32(readOnly ? 1 : 0), to: &snapshot)
    editingAppend(normalization.offsets[selection.location], to: &snapshot); editingAppend(normalization.offsets[NSMaxRange(selection)], to: &snapshot)
    editingAppend(marked.map { normalization.offsets[$0.location] } ?? UInt32.max, to: &snapshot)
    editingAppend(marked.map { normalization.offsets[NSMaxRange($0)] } ?? UInt32.max, to: &snapshot)
    editingAppend(UInt32(bytes.count), to: &snapshot); editingAppend(runCount, to: &snapshot)
    snapshot.append(bytes); snapshot.append(runs)
    guard snapshot != previous, serial < UInt64.max else { return }
    previous = snapshot; serial += 1; knownRuns = runs
    accepted = NSAttributedString(attributedString: storage); acceptedSelection = selection
    var event = Data(); editingAppend(revision, to: &event); editingAppend(serial, to: &event); event.append(snapshot); emit(event)
  }
  func registerStyleUndo(_ document: NSAttributedString) {
    text.undoManager?.registerUndo(withTarget: self) { owner in
      guard !owner.disposed, owner.enabled, !owner.readOnly, owner.storage.string == document.string else { return }
      owner.registerStyleUndo(NSAttributedString(attributedString: owner.storage))
      owner.applying = true
      owner.storage.setAttributedString(document)
      owner.applying = false
      owner.changed()
    }
    text.undoManager?.setActionName("Format text")
  }
  // A document run can request bold or italic even when the base font already has it.
  private static let fontFlags = NSAttributedString.Key("EidosFontFlags")
  private func runFlags(_ attributes: [NSAttributedString.Key: Any], base: EditorFont) -> UInt32 {
    guard let font = attributes[.font] as? EditorFont else { return 0 }
    let explicit = attributes[Self.fontFlags] as? UInt32 ?? 0
    #if os(macOS)
    let bold = NSFontDescriptor.SymbolicTraits.bold
    let italic = NSFontDescriptor.SymbolicTraits.italic
    #else
    let bold = UIFontDescriptor.SymbolicTraits.traitBold
    let italic = UIFontDescriptor.SymbolicTraits.traitItalic
    #endif
    let traits = font.fontDescriptor.symbolicTraits
    let inherited = base.fontDescriptor.symbolicTraits
    var flags: UInt32 = 0
    if traits.contains(bold) && (!inherited.contains(bold) || explicit & 1 != 0) { flags |= 1 }
    if traits.contains(italic) && (!inherited.contains(italic) || explicit & 2 != 0) { flags |= 2 }
    return flags
  }
  private func runFont(_ flags: UInt32) -> EditorFont {
    guard flags & 3 != 0 else { return baseFont }
    #if os(macOS)
    var font = baseFont
    if flags & 1 != 0 { font = NSFontManager.shared.convert(font, toHaveTrait: .boldFontMask) }
    if flags & 2 != 0 { font = NSFontManager.shared.convert(font, toHaveTrait: .italicFontMask) }
    return font
    #else
    var traits = baseFont.fontDescriptor.symbolicTraits
    if flags & 1 != 0 { traits.insert(.traitBold) }
    if flags & 2 != 0 { traits.insert(.traitItalic) }
    return UIFont(descriptor: baseFont.fontDescriptor.withSymbolicTraits(traits) ?? baseFont.fontDescriptor,
                  size: baseFont.pointSize)
    #endif
  }
  func appearance(font newFont: EditorFont, foreground: EditorColor?) {
    #if os(macOS)
    let newColor = foreground ?? .textColor
    #else
    let newColor = foreground ?? .label
    #endif
    guard newFont != baseFont || newColor != baseColor else { return }
    applying = true; defer { applying = false }
    let oldFont = baseFont
    let oldColor = baseColor
    baseFont = newFont; baseColor = newColor
    let copy = NSAttributedString(attributedString: storage)
    copy.enumerateAttributes(in: NSRange(location: 0, length: copy.length)) { attributes, range, _ in
      let flags = runFlags(attributes, base: oldFont)
      storage.addAttribute(Self.fontFlags, value: flags, range: range)
      storage.addAttribute(.font, value: runFont(flags), range: range)
      if attributes[.foregroundColor] == nil || (attributes[.foregroundColor] as? EditorColor) == oldColor {
        storage.addAttribute(.foregroundColor, value: newColor, range: range)
      }
    }
    accepted = NSAttributedString(attributedString: storage)
  }
  func rejectEdit() {
    applying = true
    storage.setAttributedString(accepted)
    #if os(macOS)
    text.setSelectedRange(acceptedSelection); NSSound.beep()
    #else
    text.selectedRange = acceptedSelection
    UIAccessibility.post(notification: .announcement, argument: "Text exceeds the editor limit")
    #endif
    applying = false
  }
  var keyboardState: EidosKeyboardState {
    #if os(macOS)
    guard text.window?.firstResponder === text else { return .navigation }
    #else
    guard text.isFirstResponder else { return .navigation }
    #endif
    return marked == nil ? .textInput : .composing
  }
  func setEnabled(_ value: Bool) {
    enabled = value; text.isEditable = value && !readOnly; text.isSelectable = value
    if !value {
      #if os(macOS)
      if text.window?.firstResponder === text { text.window?.makeFirstResponder(nil) }
      #else
      text.resignFirstResponder()
      #endif
    }
  }
  func allowsChange(_ range: NSRange, _ replacement: String?) -> Bool {
    guard enabled, !readOnly, range.location <= storage.length, range.length <= storage.length - range.location else { return false }
    guard let replacement else { return true }
    let result = (storage.string as NSString).replacingCharacters(in: range, with: replacement)
    return !result.contains("\0") && result.utf8.count <= 1_048_532
  }
  func close() { disposed = true; text.undoManager?.removeAllActions(); text.delegate = nil }

}
#if os(macOS)
extension NativeEditor: NSTextViewDelegate {
  func textView(_ textView: NSTextView, shouldChangeTextIn affectedCharRange: NSRange, replacementString: String?) -> Bool { allowsChange(affectedCharRange, replacementString) }
  func textDidChange(_ notification: Notification) { changed() }
  func textViewDidChangeSelection(_ notification: Notification) { changed() }
}
#else
extension NativeEditor: UITextViewDelegate {
  func textView(_ textView: UITextView, shouldChangeTextIn range: NSRange, replacementText text: String) -> Bool { allowsChange(range, text) }
  func textViewDidBeginEditing(_ textView: UITextView) { focusChanged?(true) }
  func textViewDidEndEditing(_ textView: UITextView) { focusChanged?(false) }
  func textViewDidChange(_ textView: UITextView) { changed() }
  func textViewDidChangeSelection(_ textView: UITextView) { changed() }
}
#endif

func builtinEditorFactory(_ name: String, _ version: UInt32) -> EidosNativeRegistry.Factory? {
  guard name == "dev.eidos.editor", version == 1 else { return nil }
  return { label, bytes, emit, _ in
    let owner = NativeEditor(label: label, bytes: bytes, emit: emit)
    let component = EidosNativeComponent(view: owner.view, update: owner.update, measure: { _ in CGSize(width: 240, height: 160) }, requestFocus: { requestNativeFocus(owner.text) }, keyboardState: { owner.keyboardState }, dispose: owner.close)
    owner.focusChanged = { [weak component] in component?.iosInputFocusChanged($0) }
    return component
  }
}

// UTF-16 boundary map leaves native marked storage untouched.
struct EditorNewlines {
  let text: String
  let offsets: [UInt32]
  init(_ source: String) {
    let units = Array(source.utf16)
    var output: [UInt16] = [], map = [UInt32](repeating: 0, count: units.count + 1)
    var index = 0
    while index < units.count {
      map[index] = UInt32(output.count)
      if units[index] == 13 {
        output.append(10); index += 1
        if index < units.count && units[index] == 10 {
          map[index] = UInt32(output.count); index += 1
        }
      } else { output.append(units[index]); index += 1 }
      map[index] = UInt32(output.count)
    }
    text = String(decoding: output, as: UTF16.self); offsets = map
  }
}
