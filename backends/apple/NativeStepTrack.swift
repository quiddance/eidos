#if os(macOS)
  import AppKit

  extension EidosNativeRegistry {
    /// Register an integer track with separate drag and release events.
    public func registerStepTrack() {
      register("dev.eidos.step-track", version: 1) { label, initial, emit, _ in
        let view = NativeStepTrack(frame: .zero)
        view.focusRingType = .none
        view.setAccessibilityElement(true)
        view.setAccessibilityRole(.slider)
        view.setAccessibilityLabel(label)
        view.emit = emit
        view.apply(initial)
        return EidosNativeComponent(
          view: view, update: { view.apply($0) },
          measure: { _ in CGSize(width: 188, height: 26) },
          keyboardState: { .navigation }, dispose: { view.emit = nil })
      }
    }
  }

  private final class NativeStepTrack: NSView {
    var emit: ((Data) -> Void)?
    private var start: CGFloat?
    private var low = 0
    private var high = 100
    private var value = 0
    private var radius: CGFloat = 7
    private var unit = ""

    func apply(_ bytes: Data) {
      guard bytes.count >= 4, bytes[0] < bytes[1] else { return }
      low = Int(bytes[0])
      high = Int(bytes[1])
      value = Int(bytes[2])
      radius = CGFloat(bytes[3])
      unit = String(decoding: bytes.dropFirst(4), as: UTF8.self)
      needsDisplay = true
    }

    override var acceptsFirstResponder: Bool { true }
    override func becomeFirstResponder() -> Bool { needsDisplay = true; return true }
    override func resignFirstResponder() -> Bool {
      needsDisplay = true
      cancelDrag()
      return true
    }
    override func accessibilityValue() -> Any? { value }
    override func accessibilityMinValue() -> Any? { low }
    override func accessibilityMaxValue() -> Any? { high }
    override func accessibilityValueDescription() -> String? { "\(value)\(unit)" }
    override func setAccessibilityValue(_ value: Any?) {
      guard let n = (value as? NSNumber)?.doubleValue, n.isFinite else { return }
      emit?(Data([5, UInt8(min(Double(high), max(Double(low), n.rounded())))]))
    }
    override func accessibilityPerformIncrement() -> Bool { emit?(Data([4])); return true }
    override func accessibilityPerformDecrement() -> Bool { emit?(Data([3])); return true }
    override func keyDown(with event: NSEvent) {
      switch event.keyCode {
      case 123, 125: _ = accessibilityPerformDecrement()
      case 124, 126: _ = accessibilityPerformIncrement()
      case 53: cancelDrag(); super.keyDown(with: event)
      default: super.keyDown(with: event)
      }
    }

    private func cancelDrag() {
      guard start != nil else { return }
      start = nil
      emit?(Data([2]))
    }
    override func mouseDown(with event: NSEvent) {
      window?.makeFirstResponder(self)
      start = convert(event.locationInWindow, from: nil).x
      send(event, release: false)
    }
    override func mouseDragged(with event: NSEvent) { send(event, release: false) }
    override func mouseUp(with event: NSEvent) { send(event, release: true) }
    private func send(_ event: NSEvent, release: Bool) {
      guard let start, bounds.width > 0 else { return }
      if release { self.start = nil }
      var bytes = Data([release ? 1 : 0])
      for coord in [start, convert(event.locationInWindow, from: nil).x, bounds.width] {
        withUnsafeBytes(of: Double(coord).bitPattern.littleEndian) { bytes.append(contentsOf: $0) }
      }
      emit?(bytes)
    }

    override func draw(_ dirtyRect: NSRect) {
      let strong = NSWorkspace.shared.accessibilityDisplayShouldIncreaseContrast
      let x = radius + CGFloat(value - low) / CGFloat(high - low) * (bounds.width - 2 * radius)
      func rail(_ length: CGFloat, _ alpha: CGFloat) {
        NSColor.labelColor.withAlphaComponent(alpha).setFill()
        let rect = NSRect(x: 0, y: bounds.midY - 2, width: length, height: 4)
        NSBezierPath(roundedRect: rect, xRadius: 2, yRadius: 2).fill()
      }
      rail(bounds.width, strong ? 0.32 : 0.16)
      rail(x, strong ? 1 : 0.82)
      let size = radius * (window?.firstResponder === self ? 1.2 : 1)
      let center = max(size, min(bounds.width - size, x))
      let thumb = NSBezierPath(ovalIn: NSRect(
        x: center - size, y: bounds.midY - size, width: size * 2, height: size * 2))
      let context = NSGraphicsContext.current?.cgContext
      context?.saveGState()
      context?.setShadow(offset: CGSize(width: 0, height: -1), blur: 1.5,
                         color: NSColor.black.withAlphaComponent(0.24).cgColor)
      NSColor.white.setFill()
      thumb.fill()
      context?.restoreGState()
      NSColor.black.withAlphaComponent(strong ? 0.75 : 0.2).setStroke()
      thumb.lineWidth = 0.75
      thumb.stroke()
    }
  }
#endif
