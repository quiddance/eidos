import CoreGraphics
import Foundation

#if os(macOS)
  import AppKit
#else
  import UIKit
#endif

struct NativeDrawArguments {
  let values: SIMD8<Float>
  subscript(_ index: Int) -> CGFloat { CGFloat(values[index]) }
}
struct NativeTextStyle: Hashable {
  let color: UInt32
  let fontSize: Float
}
struct NativeDrawCommand {
  let op: UInt32
  let color: CGColor
  let args: NativeDrawArguments
  let text: String
  let attributes: [NSAttributedString.Key: Any]?
}
final class NativeDrawing {
  var size = CGSize.zero
  var commands: [NativeDrawCommand] = []
  func replace(_ drawing: EidosDrawing) {
    size = CGSize(width: CGFloat(drawing.width), height: CGFloat(drawing.height))
    var colors: [UInt32: CGColor] = [:]
    var textStyles: [NativeTextStyle: [NSAttributedString.Key: Any]] = [:]
    commands =
      drawing.commands.map { pointer in
        UnsafeBufferPointer(start: pointer, count: drawing.len).map { source in
          var values = source.args
          let args = NativeDrawArguments(
            values: withUnsafeBytes(of: &values) {
              $0.loadUnaligned(as: SIMD8<Float>.self)
            })
          let color = source.color
          let cgColor: CGColor
          if let cached = colors[color] {
            cgColor = cached
          } else {
            cgColor = CGColor(
              red: CGFloat(color >> 24 & 255) / 255, green: CGFloat(color >> 16 & 255) / 255,
              blue: CGFloat(color >> 8 & 255) / 255, alpha: CGFloat(color & 255) / 255)
            colors[color] = cgColor
          }
          var attributes: [NSAttributedString.Key: Any]?
          if source.op == 19 {
            let key = NativeTextStyle(color: color, fontSize: values.2)
            if let cached = textStyles[key] {
              attributes = cached
            } else {
              #if os(macOS)
                attributes = [
                  .font: NSFont.systemFont(ofSize: args[2]),
                  .foregroundColor: NSColor(cgColor: cgColor)!,
                ]
              #else
                attributes = [
                  .font: UIFont.systemFont(ofSize: args[2]),
                  .foregroundColor: UIColor(cgColor: cgColor),
                ]
              #endif
              textStyles[key] = attributes
            }
          }
          return NativeDrawCommand(
            op: source.op, color: cgColor, args: args, text: string(source.text),
            attributes: attributes)
        }
      } ?? []
  }

  func paint(_ context: CGContext, bounds: CGRect) {
    guard size.width > 0, size.height > 0 else { return }
    context.saveGState()
    defer { context.restoreGState() }
    context.clip(to: bounds)
    let scale = min(bounds.width / size.width, bounds.height / size.height)
    context.translateBy(
      x: (bounds.width - size.width * scale) / 2, y: (bounds.height - size.height * scale) / 2)
    context.scaleBy(x: scale, y: scale)
    for c in commands {
      let a = c.args
      let rect = CGRect(x: a[0], y: a[1], width: a[2], height: a[3])
      context.setFillColor(c.color)
      context.setStrokeColor(c.color)
      switch c.op {
      case 0: context.saveGState()
      case 1: context.restoreGState()
      case 2:
        context.concatenate(
          CGAffineTransform(a: a[0], b: a[1], c: a[2], d: a[3], tx: a[4], ty: a[5]))
      case 3: context.clip(to: rect)
      case 4: context.fill(rect)
      case 5:
        context.setLineWidth(a[4])
        context.stroke(rect)
      case 6, 7:
        context.addPath(
          CGPath(roundedRect: rect, cornerWidth: a[4], cornerHeight: a[4], transform: nil))
        if c.op == 6 {
          context.fillPath()
        } else {
          context.setLineWidth(a[5])
          context.strokePath()
        }
      case 8: context.fillEllipse(in: rect)
      case 9:
        context.setLineWidth(a[4])
        context.strokeEllipse(in: rect)
      case 10: context.beginPath()
      case 11: context.move(to: CGPoint(x: a[0], y: a[1]))
      case 12: context.addLine(to: CGPoint(x: a[0], y: a[1]))
      case 13:
        context.addQuadCurve(to: CGPoint(x: a[2], y: a[3]), control: CGPoint(x: a[0], y: a[1]))
      case 14:
        context.addCurve(
          to: CGPoint(x: a[4], y: a[5]), control1: CGPoint(x: a[0], y: a[1]),
          control2: CGPoint(x: a[2], y: a[3]))
      case 15: context.closePath()
      case 16: context.fillPath()
      case 17:
        context.setLineWidth(a[0])
        context.strokePath()
      case 18:
        context.beginPath()
        context.move(to: CGPoint(x: a[0], y: a[1]))
        context.addLine(to: CGPoint(x: a[2], y: a[3]))
        context.setLineWidth(a[4])
        context.strokePath()
      case 19:
        (c.text as NSString).draw(at: CGPoint(x: a[0], y: a[1]), withAttributes: c.attributes)
      case 20: context.clip()
      default: preconditionFailure("Unknown drawing operation")
      }
    }
  }
}
#if os(macOS)
  final class NativeCanvas: NSView {
    lazy var input=NativeCanvasInput(self)
    var enabled = true { didSet { if !enabled { input.cancel() } } }
    let drawing = NativeDrawing()
    var pointer: ((UInt32, UInt64, CGPoint, UInt32, UInt32) -> Void)?
    override var isFlipped: Bool { true }
    override var acceptsFirstResponder: Bool { true }
    override func draw(_ dirtyRect: NSRect) {
      drawing.paint(NSGraphicsContext.current!.cgContext, bounds: bounds)
    }
    override func updateTrackingAreas() {
      super.updateTrackingAreas()
      for area in trackingAreas { removeTrackingArea(area) }
      addTrackingArea(
        NSTrackingArea(
          rect: .zero,
          options: [.activeInKeyWindow, .inVisibleRect, .mouseMoved, .mouseEnteredAndExited],
          owner: self, userInfo: nil))
    }
    func emit(_ event: NSEvent, _ phase: UInt32) {
      guard enabled else { return }
      input.mouse(event,phase)
      if input.pointer != nil{return}
      let f = event.modifierFlags
      let modifiers: UInt32 =
        (f.contains(.shift) ? 1 : 0) | (f.contains(.control) ? 2 : 0)
        | (f.contains(.option) ? 4 : 0) | (f.contains(.command) ? 8 : 0)
      pointer?(
        phase, 0, convert(event.locationInWindow, from: nil),
        UInt32(NSEvent.pressedMouseButtons & 7), modifiers)
    }
    override func viewDidMoveToWindow(){super.viewDidMoveToWindow();if window == nil{input.cancel()}}
    override func scrollWheel(with event:NSEvent){input.wheel(event);if input.flags & 1 == 0{super.scrollWheel(with:event)}}
    override func mouseDown(with e: NSEvent) {
      window?.makeFirstResponder(self)
      emit(e, 0)
    }
    override func mouseDragged(with e: NSEvent) { emit(e, 1) }
    override func mouseUp(with e: NSEvent) { emit(e, 2) }
    override func rightMouseDown(with e: NSEvent) { emit(e, 0) }
    override func rightMouseDragged(with e: NSEvent) { emit(e, 1) }
    override func rightMouseUp(with e: NSEvent) { emit(e, 2) }
    override func otherMouseDown(with e: NSEvent) { emit(e, 0) }
    override func otherMouseDragged(with e: NSEvent) { emit(e, 1) }
    override func otherMouseUp(with e: NSEvent) { emit(e, 2) }
    override func mouseMoved(with e: NSEvent) { emit(e, 4) }
    override func mouseExited(with e: NSEvent) { emit(e, 5) }
  }
#else
  final class NativeCanvas: UIView {
    lazy var input=NativeCanvasInput(self)
    override var isUserInteractionEnabled: Bool { didSet { if !isUserInteractionEnabled { input.cancel() } } }
    let drawing = NativeDrawing()
    var pointer: ((UInt32, UInt64, CGPoint, UInt32, UInt32) -> Void)?
    override init(frame: CGRect) {
      super.init(frame: frame)
      isMultipleTouchEnabled = true
      isOpaque = false
      contentMode = .redraw
      isAccessibilityElement = true
      addGestureRecognizer(UIHoverGestureRecognizer(target: self, action: #selector(hover(_:))))
    }
    required init?(coder: NSCoder) { fatalError("Unsupported") }
    override func draw(_ rect: CGRect) {
      drawing.paint(UIGraphicsGetCurrentContext()!, bounds: bounds)
    }
    @objc func hover(_ gesture: UIHoverGestureRecognizer) {
      if input.pointer != nil{input.send(NativePointerSample(phase:gesture.state == .ended || gesture.state == .cancelled ? 5:4,device:1,contact:0,time:ProcessInfo.processInfo.systemUptime,point:gesture.location(in:self)));return}
      pointer?(
        gesture.state == .ended || gesture.state == .cancelled ? 5 : 4, 0,
        gesture.location(in: self), 0, 0)
    }
    override func didMoveToWindow(){super.didMoveToWindow();if window == nil{input.cancel()}}
    func emit(_ touches: Set<UITouch>, _ phase: UInt32) {
      input.touches(touches,phase)
      if input.pointer != nil{return}
      for touch in touches {
        pointer?(
          phase, UInt64(UInt(bitPattern: Unmanaged.passUnretained(touch).toOpaque())),
          touch.location(in: self), phase == 2 || phase == 3 ? 0 : 1, 0)
      }
    }
    override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) { emit(touches, 0) }
    override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) { emit(touches, 1) }
    override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) { emit(touches, 2) }
    override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) {
      emit(touches, 3)
    }
  }
#endif
