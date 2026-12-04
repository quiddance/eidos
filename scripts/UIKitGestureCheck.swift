import UIKit

func featureCheck(_ host: EidosHost) {
  func input(_ label: String, _ value: String) {
    let field = host.views.values.compactMap { $0 as? UITextField }.first {
      $0.accessibilityLabel == label
    }!
    field.text = value
    field.sendActions(for: .editingChanged)
  }
  func click(_ title: String) {
    host.views.values.compactMap { $0 as? UIButton }.first { $0.title(for: .normal) == title }!
      .sendActions(for: .touchUpInside)
  }
  input("Record count: 1000, 100000 or 1000000", "1000000")
  click("Apply count")
  input("Jump to visible index", "500000")
  click("Jump")
  host.layout()
  host.root.layoutIfNeeded()
  let list = host.views.values.compactMap { $0 as? NativeVirtualList }.first!
  let before = list.logicalOffset
  let frame = list.convert(list.bounds, to: nil)
  let folder = FileManager.default.urls(for: .cachesDirectory, in: .userDomainMask)[0]
  let value: [String: Any] = [
    "frame": [frame.minX, frame.minY, frame.width, frame.height], "offset": before,
  ]
  try! JSONSerialization.data(withJSONObject: value).write(
    to: folder.appendingPathComponent("eidos-gesture-ready.json"))
  DispatchQueue.main.asyncAfter(deadline: .now() + 10) {
    let delta = list.logicalOffset - before
    let result: [String: Any] = [
      "before": before, "after": list.logicalOffset, "delta": delta, "mounted": host.views.count,
      "decelerating": list.isDecelerating,
    ]
    try! JSONSerialization.data(withJSONObject: result).write(
      to: folder.appendingPathComponent("eidos-gesture-result.json"))
    precondition(delta > 20 && delta < 5000, "Native pan moved an implausible logical distance")
    precondition(host.views.count < 200)
    print("PASS: native UIKit pan/deceleration boundedtrack delta=\(delta)")
    exit(0)
  }
}
