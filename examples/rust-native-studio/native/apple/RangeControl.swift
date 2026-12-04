import Foundation

#if os(macOS)
  import AppKit
#else
  import UIKit
#endif

private func rangeValues(_ bytes: Data) -> (Double, Double, Double) {
  precondition(bytes.count == 24, "Range properties require three little-endian doubles")
  let values = (0..<3).map { index -> Double in
    let bits = bytes.withUnsafeBytes {
      $0.loadUnaligned(fromByteOffset: index * 8, as: UInt64.self)
    }
    return Double(bitPattern: UInt64(littleEndian: bits))
  }
  precondition(
    values.allSatisfy(\.isFinite) && values[0] < values[1] && values[2] >= values[0]
      && values[2] <= values[1], "Invalid range properties")
  return (values[0], values[1], values[2])
}
private final class RangeTarget: NSObject {
  let emit: (Data) -> Void
  #if os(macOS)
    let control = NSSlider()
  #else
    let control = UISlider()
  #endif
  init(label: String, emit: @escaping (Data) -> Void) {
    self.emit = emit
    super.init()
    #if os(macOS)
      control.setAccessibilityLabel(label)
      control.target = self
      control.action = #selector(changed)
      control.isContinuous = true
    #else
      control.accessibilityLabel = label
      control.addTarget(self, action: #selector(changed), for: .valueChanged)
    #endif
  }
  func update(_ bytes: Data) {
    let (minimum, maximum, value) = rangeValues(bytes)
    #if os(macOS)
      control.minValue = minimum
      control.maxValue = maximum
      control.doubleValue = value
    #else
      control.minimumValue = Float(minimum)
      control.maximumValue = Float(maximum)
      control.value = Float(value)
    #endif
  }
  @objc func changed() {
    #if os(macOS)
      let value = control.doubleValue
    #else
      let value = Double(control.value)
    #endif
    var bits = value.bitPattern.littleEndian
    emit(withUnsafeBytes(of: &bits) { Data($0) })
  }
  func dispose() {
    #if os(macOS)
      control.target = nil
      control.action = nil
    #else
      control.removeTarget(self, action: nil, for: .allEvents)
    #endif
  }
}
func registerRangeControl(_ registry: EidosNativeRegistry) {
  registry.register("dev.eidos.example.range", version: 1) { label, properties, emit, _ in
    let target = RangeTarget(label: label, emit: emit)
    target.update(properties)
    return EidosNativeComponent(
      view: target.control, update: target.update,
      measure: { proposal in
        #if os(macOS)
          let size = target.control.fittingSize
        #else
          let size = target.control.sizeThatFits(proposal)
        #endif
        return CGSize(width: min(240, proposal.width), height: max(32, size.height))
      }, dispose: target.dispose)
  }
}
