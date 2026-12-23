#if os(macOS)
  import AppKit

  extension EidosNativeRegistry {
    /// Install the shade field and one-dimensional rails used by Ui::color_panel.
    public func registerColorGradient() {
      register("dev.eidos.color-gradient", version: 1) { label, bytes, emit, _ in
        let view = NativeColorGradient(frame: .zero)
        view.setAccessibilityElement(true)
        view.setAccessibilityLabel(label)
        view.setAccessibilityRole(.slider)
        view.focusRingType = .none
        view.emit = emit
        view.apply(bytes)
        return EidosNativeComponent(
          view: view, update: { view.apply($0) },
          measure: { _ in CGSize(width: 240, height: view.shade ? 132 : 18) },
          keyboardState: { .navigation }, dispose: { view.emit = nil })
      }
    }
  }

  private final class NativeColorGradient: NSView {
    var emit: ((Data) -> Void)?
    private var axis: UInt8 = 0
    private var hue: CGFloat = 0
    private var saturation: CGFloat = 0
    private var brightness: CGFloat = 0
    private var opacity: CGFloat = 0
    var shade: Bool { axis == 0 }
    private var x: CGFloat { shade ? saturation : axis == 1 ? hue : opacity }
    private var steps: CGFloat { axis == 1 ? 360 : 100 }
    override var isFlipped: Bool { true }
    override var acceptsFirstResponder: Bool { true }

    func apply(_ bytes: Data) {
      guard bytes.count == 8 else { return }
      func unit(_ index: Int) -> CGFloat {
        CGFloat(Int(bytes[index]) + Int(bytes[index + 1]) * 256) / 65535
      }
      axis = bytes[0]
      opacity = CGFloat(bytes[1]) / 100
      hue = unit(2)
      saturation = unit(4)
      brightness = unit(6)
      let value = String(Int((x * steps).rounded()))
      setAccessibilityValue(shade ? "\(value)%, \(Int((brightness * 100).rounded()))%" : value + (axis == 1 ? "°" : "%"))
      needsDisplay = true
    }

    private func send(_ x: CGFloat, _ y: CGFloat) {
      func word(_ unit: CGFloat) -> [UInt8] {
        let value = UInt16((max(0, min(1, unit)) * 65535).rounded())
        return [UInt8(truncatingIfNeeded: value), UInt8(value >> 8)]
      }
      emit?(Data(word(x) + word(y)))
    }

    override func becomeFirstResponder() -> Bool { needsDisplay = true; return true }
    override func resignFirstResponder() -> Bool { needsDisplay = true; return true }
    override func mouseDown(with event: NSEvent) {
      window?.makeFirstResponder(self)
      mouseDragged(with: event)
    }
    override func mouseDragged(with event: NSEvent) {
      let p = convert(event.locationInWindow, from: nil)
      let inset: CGFloat = shade ? 0 : 5
      send((p.x - inset) / max(1, bounds.width - 2 * inset), 1 - p.y / max(1, bounds.height))
    }
    override func accessibilityPerformIncrement() -> Bool {
      send(x + 1 / steps, brightness)
      return true
    }
    override func accessibilityPerformDecrement() -> Bool {
      send(x - 1 / steps, brightness)
      return true
    }
    override func keyDown(with event: NSEvent) {
      switch event.keyCode {
      case 125 where shade: send(x, brightness - 0.01)
      case 126 where shade: send(x, brightness + 0.01)
      case 123, 125: _ = accessibilityPerformDecrement()
      case 124, 126: _ = accessibilityPerformIncrement()
      default: super.keyDown(with: event)
      }
    }

    override func draw(_ dirtyRect: NSRect) {
      guard let context = NSGraphicsContext.current?.cgContext else { return }
      let track = shade ? bounds : bounds.insetBy(dx: 0, dy: 4)
      let radius: CGFloat = shade ? 9 : 5
      let outline = NSBezierPath(roundedRect: track, xRadius: radius, yRadius: radius)
      let pure = NSColor(srgbRed: 1, green: 0, blue: 0, alpha: 1)
      let tint = NSColor(hue: hue, saturation: 1, brightness: 1, alpha: 1)
      let color = NSColor(hue: hue, saturation: saturation, brightness: brightness, alpha: 1)
      func gradient(_ colors: [NSColor], vertical: Bool = false) {
        let space = CGColorSpace(name: CGColorSpace.sRGB)!
        let stops = colors.map { $0.usingColorSpace(.sRGB)!.cgColor }
        guard let paint = CGGradient(colorsSpace: space, colors: stops as CFArray, locations: nil) else { return }
        let end = vertical ? CGPoint(x: 0, y: track.maxY) : CGPoint(x: track.maxX, y: track.minY)
        context.drawLinearGradient(paint, start: track.origin, end: end, options: [])
      }
      context.saveGState()
      outline.addClip()
      if shade {
        gradient([.white, tint])
        gradient([.black.withAlphaComponent(0), .black], vertical: true)
      } else if axis == 1 {
        gradient([pure, .yellow, .green, .cyan, .blue, .magenta, pure])
      } else {
        NSColor.white.setFill()
        track.fill()
        NSColor(white: 0.75, alpha: 1).setFill()
        for i in 0..<Int(ceil(track.width / 5)) {
          NSRect(x: CGFloat(i) * 5, y: track.minY + CGFloat(i % 2) * 5, width: 5, height: 5).fill()
        }
        gradient([color.withAlphaComponent(0), color])
      }
      NSColor.labelColor.withAlphaComponent(0.16).setStroke()
      outline.stroke()
      context.restoreGState()
      let radiusThumb: CGFloat = window?.firstResponder === self ? 8.5 : 6.5
      let inset = radiusThumb + 1.25
      let position = shade ? x * bounds.width : 5 + x * (bounds.width - 10)
      let center = CGPoint(
        x: min(bounds.width - inset, max(inset, position)),
        y: shade ? min(bounds.height - inset, max(inset, (1 - brightness) * bounds.height)) : bounds.midY)
      let handle = NSBezierPath(ovalIn: NSRect(x: center.x - radiusThumb, y: center.y - radiusThumb,
                                               width: radiusThumb * 2, height: radiusThumb * 2))
      context.saveGState()
      context.setShadow(offset: CGSize(width: 0, height: 1), blur: 3)
      (axis == 1 ? tint : color).setFill()
      handle.fill()
      NSColor.white.setStroke()
      handle.lineWidth = 2.5
      handle.stroke()
      context.restoreGState()
    }
  }
#endif
