import Foundation

#if os(macOS)
  import AppKit
#else
  import UIKit
#endif

struct NativePointerSample {
  var phase: UInt32, device: UInt32
  var contact: UInt64
  var time: Double
  var point: CGPoint
  var buttons: UInt32 = 0, modifiers: UInt32 = 0
  var pressure: Float?
  var wheel: CGPoint = .zero
  func bytes(_ node: UInt32) -> Data {
    var result = Data()
    func add<T: FixedWidthInteger>(_ value: T) {
      var value = value.littleEndian
      withUnsafeBytes(of: &value) { result.append(contentsOf: $0) }
    }
    add(UInt32(1))
    add(node)
    add(phase)
    add(device)
    add(contact)
    add(time.bitPattern)
    add(Float(point.x).bitPattern)
    add(Float(point.y).bitPattern)
    add(buttons)
    add(modifiers)
    add(UInt32(pressure == nil ? 0 : 1))
    add((pressure ?? 0).bitPattern)
    add(Float(wheel.x).bitPattern)
    add(Float(wheel.y).bitPattern)
    add(UInt64(0))
    return result
  }
}

final class NativeCanvasInput: NSObject {
  weak var canvas: NativeCanvas?
  var pointer: ((NativePointerSample) -> Void)?
  var gesture: ((Data) -> Void)?
  var node: UInt32 = 0
  private(set) var revision: UInt64 = 0, kinds: UInt32 = 0, flags: UInt32 = 0
  private var active: [UInt64: NativePointerSample] = [:]
  private var activeGestures: Set<UInt32> = []
  private var lastGestures: [UInt32: (CGPoint, CGFloat, CGFloat)] = [:]
  private var cancelling = false
  #if os(macOS)
    private var recognizers: [NSGestureRecognizer] = []
  #else
    private var recognizers: [UIGestureRecognizer] = []
    private var contacts: [ObjectIdentifier: UInt64] = [:]
    private var nextContact: UInt64 = 1
  #endif
  init(_ canvas: NativeCanvas) {
    self.canvas = canvas
    super.init()
  }
  func send(_ sample: NativePointerSample) {
    if sample.phase == 0 {
      guard active[sample.contact] == nil, active.count < 32 else { return }
      active[sample.contact] = sample
    }
    if sample.phase == 1 || sample.phase == 2 || sample.phase == 3 {
      guard active[sample.contact] != nil else { return }
      active[sample.contact] = sample
    }
    if sample.phase == 2 || sample.phase == 3 { active.removeValue(forKey: sample.contact) }
    pointer?(sample)
  }
  func cancel() {
    guard !cancelling else { return }
    cancelling = true
    for recognizer in recognizers { recognizer.isEnabled = false }
    let samples = Array(active.values)
    active.removeAll()
    for var sample in samples {
      sample.phase = 3
      sample.buttons = 0
      sample.time = ProcessInfo.processInfo.systemUptime
      pointer?(sample)
    }
    for kind in activeGestures {
      let value = lastGestures[kind] ?? (.zero, 1, 0)
      emit(kind, 3, value.0, value.1, value.2)
    }
    activeGestures.removeAll()
    lastGestures.removeAll()
    for recognizer in recognizers { recognizer.isEnabled = true }
    cancelling = false
    #if !os(macOS)
      contacts.removeAll()
    #endif
  }
  func configure(_ revision: UInt64, _ kinds: UInt32, _ flags: UInt32) {
    precondition(revision > 0 && kinds & ~15 == 0 && flags & ~3 == 0)
    cancel()
    removeRecognizers()
    self.revision = revision
    self.kinds = kinds
    self.flags = flags
    guard let canvas else { return }
    #if os(macOS)
      if kinds & 1 != 0 {
        recognizers.append(NSPanGestureRecognizer(target: self, action: #selector(recognized(_:))))
      }
      if kinds & 2 != 0 {
        recognizers.append(
          NSMagnificationGestureRecognizer(target: self, action: #selector(recognized(_:))))
      }
      if kinds & 4 != 0 {
        recognizers.append(
          NSRotationGestureRecognizer(target: self, action: #selector(recognized(_:))))
      }
      if kinds & 8 != 0 {
        recognizers.append(
          NSPressGestureRecognizer(target: self, action: #selector(recognized(_:))))
      }
    #else
      if kinds & 1 != 0 {
        recognizers.append(UIPanGestureRecognizer(target: self, action: #selector(recognized(_:))))
      }
      if kinds & 2 != 0 {
        recognizers.append(
          UIPinchGestureRecognizer(target: self, action: #selector(recognized(_:))))
      }
      if kinds & 4 != 0 {
        recognizers.append(
          UIRotationGestureRecognizer(target: self, action: #selector(recognized(_:))))
      }
      if kinds & 8 != 0 {
        recognizers.append(
          UILongPressGestureRecognizer(target: self, action: #selector(recognized(_:))))
      }
      for recognizer in recognizers {
        recognizer.cancelsTouchesInView = false
        recognizer.delaysTouchesBegan = false
        recognizer.delaysTouchesEnded = false
      }
    #endif
    for recognizer in recognizers {
      recognizer.delegate = self
      canvas.addGestureRecognizer(recognizer)
    }
    emit(0, 0, .zero, 0, 0)
  }
  private func removeRecognizers() {
    for recognizer in recognizers { canvas?.removeGestureRecognizer(recognizer) }
    recognizers.removeAll()
  }
  func remove() {
    cancel()
    removeRecognizers()
    revision = 0
    kinds = 0
    flags = 0
  }
  private func emit(
    _ kind: UInt32, _ phase: UInt32, _ translation: CGPoint, _ scale: CGFloat, _ rotation: CGFloat
  ) {
    guard revision != 0 else { return }
    var result = Data()
    func add<T: FixedWidthInteger>(_ value: T) {
      var value = value.littleEndian
      withUnsafeBytes(of: &value) { result.append(contentsOf: $0) }
    }
    add(UInt32(1))
    add(node)
    add(revision)
    add(kind)
    add(phase)
    add((kind == 0 ? 0.0 : ProcessInfo.processInfo.systemUptime).bitPattern)
    add(Float(translation.x).bitPattern)
    add(Float(translation.y).bitPattern)
    add(Float(scale).bitPattern)
    add(Float(rotation).bitPattern)
    add(UInt32(15))
    add(UInt32(0))
    gesture?(result)
  }
  #if os(macOS)
    @objc private func recognized(_ recognizer: NSGestureRecognizer) {
      guard !cancelling, let canvas, canvas.enabled, canvas.window != nil else { return }
      var kind: UInt32 = 0
      var translation = CGPoint.zero
      var scale: CGFloat = 1
      var rotation: CGFloat = 0
      if let value = recognizer as? NSPanGestureRecognizer {
        kind = 1
        translation = value.translation(in: canvas)
      }
      if let value = recognizer as? NSMagnificationGestureRecognizer {
        kind = 2
        scale = max(.leastNonzeroMagnitude, 1 + value.magnification)
      }
      if let value = recognizer as? NSRotationGestureRecognizer {
        kind = 3
        rotation = value.rotation
      }
      if recognizer is NSPressGestureRecognizer {
        kind = 4
        translation = recognizer.location(in: canvas)
      }
      let phase: UInt32
      switch recognizer.state {
      case .began: phase = 0
      case .changed: phase = 1
      case .ended: phase = 2
      case .cancelled, .failed: phase = 3
      default: return
      }
      if kind == 4 && phase == 2 && !activeGestures.contains(4) {
        dispatchGesture(4, 0, translation, 1, 0)
      }
      dispatchGesture(kind, phase, translation, scale, rotation)
    }
    func mouse(_ event: NSEvent, _ phase: UInt32) {
      guard let canvas, canvas.enabled else { return }
      let f = event.modifierFlags
      let modifiers: UInt32 =
        (f.contains(.shift) ? 1 : 0) | (f.contains(.control) ? 2 : 0)
        | (f.contains(.option) ? 4 : 0) | (f.contains(.command) ? 8 : 0)
      let pressure: Float?
      switch event.type {
      case .leftMouseDown, .leftMouseUp, .leftMouseDragged, .rightMouseDown, .rightMouseUp,
        .rightMouseDragged, .otherMouseDown, .otherMouseUp, .otherMouseDragged:
        pressure = event.subtype == .tabletPoint ? min(1, max(0, event.pressure)) : nil
      default:
        pressure = nil
      }
      send(
        NativePointerSample(
          phase: phase, device: pressure == nil ? 1 : 3, contact: 0, time: event.timestamp,
          point: canvas.convert(event.locationInWindow, from: nil),
          buttons: UInt32(NSEvent.pressedMouseButtons & 7), modifiers: modifiers, pressure: pressure
        ))
    }
    func wheel(_ event: NSEvent) {
      guard let canvas else { return }
      send(
        NativePointerSample(
          phase: 6, device: 1, contact: 0, time: event.timestamp,
          point: canvas.convert(event.locationInWindow, from: nil),
          wheel: CGPoint(x: -event.scrollingDeltaX, y: -event.scrollingDeltaY)))
    }
  #else
    @objc private func recognized(_ recognizer: UIGestureRecognizer) {
      guard !cancelling, let canvas, canvas.isUserInteractionEnabled, canvas.window != nil else {
        return
      }
      var kind: UInt32 = 0
      var translation = CGPoint.zero
      var scale: CGFloat = 1
      var rotation: CGFloat = 0
      if let value = recognizer as? UIPanGestureRecognizer {
        kind = 1
        translation = value.translation(in: canvas)
      }
      if let value = recognizer as? UIPinchGestureRecognizer {
        kind = 2
        scale = value.scale
      }
      if let value = recognizer as? UIRotationGestureRecognizer {
        kind = 3
        rotation = value.rotation
      }
      if recognizer is UILongPressGestureRecognizer {
        kind = 4
        translation = recognizer.location(in: canvas)
      }
      let phase: UInt32
      switch recognizer.state {
      case .began: phase = 0
      case .changed: phase = 1
      case .ended: phase = 2
      case .cancelled, .failed: phase = 3
      default: return
      }
      dispatchGesture(kind, phase, translation, scale, rotation)
    }
    func touches(_ touches: Set<UITouch>, _ phase: UInt32) {
      guard let canvas, canvas.isUserInteractionEnabled else { return }
      for touch in touches {
        let key = ObjectIdentifier(touch)
        if phase == 0 {
          guard contacts.count < 32 else { continue }
          contacts[key] = nextContact
          nextContact &+= 1
          if nextContact == 0 { nextContact = 1 }
        }
        guard let contact = contacts[key] else { continue }
        let pressure: Float? =
          touch.maximumPossibleForce > 0
          ? Float(min(1, max(0, touch.force / touch.maximumPossibleForce))) : nil
        send(
          NativePointerSample(
            phase: phase, device: touch.type == .pencil ? 3 : 2, contact: contact,
            time: touch.timestamp, point: touch.location(in: canvas), buttons: phase >= 2 ? 0 : 1,
            pressure: pressure))
        if phase == 2 || phase == 3 { contacts.removeValue(forKey: key) }
      }
    }
  #endif
  private func dispatchGesture(
    _ kind: UInt32, _ phase: UInt32, _ translation: CGPoint, _ scale: CGFloat, _ rotation: CGFloat
  ) {
    if phase == 0 { activeGestures.insert(kind) } else if !activeGestures.contains(kind) { return }
    if phase >= 2 { activeGestures.remove(kind) }
    var point = translation
    if let canvas, canvas.drawing.size.width > 0, canvas.drawing.size.height > 0 {
      let factor = min(
        canvas.bounds.width / canvas.drawing.size.width,
        canvas.bounds.height / canvas.drawing.size.height)
      if factor > 0 {
        if kind == 4 {
          point.x -= (canvas.bounds.width - canvas.drawing.size.width * factor) / 2
          point.y -= (canvas.bounds.height - canvas.drawing.size.height * factor) / 2
        }
        point.x /= factor
        point.y /= factor
      }
    }
    guard point.x.isFinite, point.y.isFinite, scale.isFinite, scale > 0, rotation.isFinite else {
      return
    }
    if phase < 2 {
      lastGestures[kind] = (point, scale, rotation)
    } else {
      lastGestures.removeValue(forKey: kind)
    }
    emit(kind, phase, point, scale, rotation)
  }
}
#if os(macOS)
  extension NativeCanvasInput: NSGestureRecognizerDelegate {
    func gestureRecognizer(
      _ gestureRecognizer: NSGestureRecognizer,
      shouldRecognizeSimultaneouslyWith other: NSGestureRecognizer
    ) -> Bool { recognizers.contains { $0 === other } }
  }
#else
  extension NativeCanvasInput: UIGestureRecognizerDelegate {
    func gestureRecognizer(
      _ gestureRecognizer: UIGestureRecognizer,
      shouldRecognizeSimultaneouslyWith other: UIGestureRecognizer
    ) -> Bool { recognizers.contains { $0 === other } }
    func gestureRecognizer(
      _ gestureRecognizer: UIGestureRecognizer, shouldRequireFailureOf other: UIGestureRecognizer
    ) -> Bool { flags & 2 == 0 && other.view is UIScrollView }
    func gestureRecognizer(
      _ gestureRecognizer: UIGestureRecognizer, shouldBeRequiredToFailBy other: UIGestureRecognizer
    ) -> Bool { flags & 2 != 0 && other.view is UIScrollView }
  }
#endif
