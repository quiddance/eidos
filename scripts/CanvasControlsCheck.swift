import AppKit

// Exercise the registry and native event payloads without an application or window.
@main
@MainActor
struct CanvasControlsCheck {
  static func main() {
    let registry = EidosNativeRegistry()
    registry.registerStepTrack()
    registry.registerColorGradient()
    checkCanvasExit()
    checkTrack(registry)
    checkGradient(registry)
    print("Canvas controls passed")
  }

  private static func mouse(_ type: NSEvent.EventType, in view: NSView, x: CGFloat, y: CGFloat) -> NSEvent {
    precondition(view.window == nil)
    return NSEvent.mouseEvent(
      with: type, location: view.convert(CGPoint(x: x, y: y), to: nil),
      modifierFlags: [], timestamp: 0, windowNumber: 0, context: nil,
      eventNumber: 1, clickCount: 1, pressure: 0)!
  }

  private static func checkCanvasExit() {
    let canvas = NativeCanvas(frame: NSRect(x: 0, y: 0, width: 100, height: 80))
    var samples = [NativePointerSample]()
    canvas.input.pointer = { samples.append($0) }

    // A tracking event carries location and modifiers but has no mouse subtype.
    let exit = NSEvent.enterExitEvent(
      with: .mouseExited, location: CGPoint(x: 103, y: 20), modifierFlags: [.shift, .option],
      timestamp: 2, windowNumber: 0, context: nil, eventNumber: 2, trackingNumber: 1, userData: nil)!
    canvas.mouseMoved(with: mouse(.mouseMoved, in: canvas, x: 40, y: 20))
    canvas.mouseDown(with: mouse(.leftMouseDown, in: canvas, x: 40, y: 20))
    canvas.mouseExited(with: exit)
    canvas.mouseDragged(with: mouse(.leftMouseDragged, in: canvas, x: 95, y: 20))
    canvas.mouseUp(with: mouse(.leftMouseUp, in: canvas, x: 95, y: 20))
    canvas.mouseExited(with: exit)
    precondition(samples.map(\.phase) == [4, 0, 5, 1, 2, 5])
    precondition(samples.allSatisfy { $0.device == 1 && $0.pressure == nil })
    precondition(samples[2].modifiers == 5 && samples[2].time == 2)
    precondition(samples[2].point == canvas.convert(exit.locationInWindow, from: nil))
  }

  private static func checkTrack(_ registry: EidosNativeRegistry) {
    var events = [Data]()
    let component = registry.factory("dev.eidos.step-track", 1)(
      "Scale", Data([10, 90, 40, 7]) + Data("%".utf8), { events.append($0) }, {})
    defer { component.dispose() }
    let view = component.view
    precondition(view.accessibilityValueDescription() == "40%")
    precondition(view.accessibilityPerformIncrement())
    precondition(view.accessibilityPerformDecrement())
    view.setAccessibilityValue(95)
    precondition(events == [Data([4]), Data([3]), Data([5, 90])])
    events.removeAll()

    // The Rust track maps the native start, current position and live width to a value.
    func sample(_ phase: UInt8, _ current: Double, _ width: Double) -> Data {
      var result = Data([phase])
      for number in [20, current, width] {
        withUnsafeBytes(of: number.bitPattern.littleEndian) { result.append(contentsOf: $0) }
      }
      return result
    }
    view.setFrameSize(CGSize(width: 100, height: 26))
    view.mouseDown(with: mouse(.leftMouseDown, in: view, x: 20, y: 13))
    view.setFrameSize(CGSize(width: 200, height: 26))
    view.mouseDragged(with: mouse(.leftMouseDragged, in: view, x: 100, y: 13))
    view.mouseUp(with: mouse(.leftMouseUp, in: view, x: 150, y: 13))
    precondition(events == [sample(0, 20, 100), sample(0, 100, 200), sample(1, 150, 200)])
    events.removeAll()
    view.mouseDown(with: mouse(.leftMouseDown, in: view, x: 20, y: 13))
    precondition(view.resignFirstResponder())
    view.mouseUp(with: mouse(.leftMouseUp, in: view, x: 150, y: 13))
    precondition(events == [sample(0, 20, 200), Data([2])])
  }

  private static func checkGradient(_ registry: EidosNativeRegistry) {
    var events = [Data]()
    let component = registry.factory("dev.eidos.color-gradient", 1)(
      "Shade", Data([0, 100, 0, 0, 0, 128, 255, 255]), { events.append($0) }, {})
    defer { component.dispose() }
    let view = component.view
    precondition(view.accessibilityPerformIncrement())
    precondition(view.accessibilityPerformDecrement())
    // Saturation changes by one percent, preserving full brightness.
    precondition(events == [Data([143, 130, 255, 255]), Data([113, 125, 255, 255])])
    events.removeAll()
    view.setFrameSize(CGSize(width: 100, height: 50))
    view.mouseDown(with: mouse(.leftMouseDown, in: view, x: 50, y: 25))
    view.setFrameSize(CGSize(width: 200, height: 100))
    view.mouseDragged(with: mouse(.leftMouseDragged, in: view, x: 50, y: 25))
    precondition(events == [Data([0, 128, 0, 128]), Data([0, 64, 255, 191])])
    events.removeAll()
    component.update(Data([1, 100, 0, 0, 0, 0, 0, 0]))
    view.setFrameSize(CGSize(width: 200, height: 18))
    view.mouseDown(with: mouse(.leftMouseDown, in: view, x: 5, y: 9))
    view.mouseDragged(with: mouse(.leftMouseDragged, in: view, x: 195, y: 9))
    precondition(events == [Data([0, 0, 0, 128]), Data([255, 255, 0, 128])])
  }
}
