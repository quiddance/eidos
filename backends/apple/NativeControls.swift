import Foundation
#if os(macOS)
  import AppKit
#else
  import UIKit
#endif

struct NativeSliderState {
  var revision: UInt64 = 1
  var min = 0.0, max = 1.0, value = 0.0, step = 0.0
  init() {}
  init(_ bytes: Data) {
    var input = NativeControlReader(bytes)
    revision = input.u64(); min = input.number(); max = input.number(); value = input.number(); step = input.number(); input.end()
    let span = max - min
    precondition(revision != 0 && [min, max, value, step].allSatisfy(\.isFinite)
      && min < max && span.isFinite && value >= min && value <= max && step >= 0, "Invalid slider properties")
    if step != 0 {
      let magnitude = Swift.max(Swift.max(abs(min), abs(max)), span)
      precondition(ceil(span / step) <= 1_048_576 && step >= magnitude.ulp
        && min + step > min && max - step < max, "Unrepresentable slider step")
    }
  }
  func snapped(_ proposed: Double) -> Double {
    let value = Swift.min(max, Swift.max(min, proposed))
    guard step > 0 else { return value }
    let index = floor((value - min) / step)
    let lower = Swift.min(max, Swift.max(min, min + index * step))
    let upper = Swift.min(max, Swift.max(min, min + (index + 1) * step))
    return value - lower < upper - value ? lower : upper
  }
  func increment(_ forward: Bool) -> Double {
    let delta = step > 0 ? step : (max - min) / 100
    var next = value + (forward ? delta : -delta)
    if next == value { next = forward ? value.nextUp : value.nextDown }
    return snapped(next)
  }
  var accessibleValue: String { "\(value), \(min) to \(max)" }
  func event(_ value: Double) -> Data {
    var revision = revision.littleEndian, bits = value.bitPattern.littleEndian
    var result = withUnsafeBytes(of: &revision) { Data($0) }
    result.append(withUnsafeBytes(of: &bits) { Data($0) })
    return result
  }
}
struct NativeChoiceState {
  let revision: UInt64
  let items: [(String, String)]
  let selected: Int?
  init(_ bytes: Data) {
    var input = NativeControlReader(bytes)
    revision = input.u64()
    let count = Int(input.u32()), selected = input.u32()
    precondition(revision != 0 && count <= 4096 && (selected == UInt32.max || Int(selected) < count), "Invalid choice properties")
    self.selected = selected == UInt32.max ? nil : Int(selected)
    var values: [(String, String)] = [], keys = Set<Data>()
    for _ in 0..<count {
      let keySize = Int(input.u32()), labelSize = Int(input.u32())
      precondition((1...256).contains(keySize) && labelSize <= 4096, "Invalid choice text size")
      let key = input.text(keySize), label = input.text(labelSize)
      precondition(keys.insert(Data(key.utf8)).inserted, "Duplicate choice key")
      values.append((key, label))
    }
    input.end(); items = values
  }
  func event(_ index: Int) -> Data {
    var revision = revision.littleEndian, index = UInt32(index).littleEndian
    var result = withUnsafeBytes(of: &revision) { Data($0) }
    result.append(withUnsafeBytes(of: &index) { Data($0) })
    return result
  }
}

struct NativeProgressState {
  let indeterminate: Bool
  let decorative: Bool
  let animated: Bool
  let fraction: Double
  init(_ bytes: Data, options: Bool) {
    var input = NativeControlReader(bytes)
    let mode = input.u32(); fraction = input.number(); input.end()
    indeterminate = mode != 0 && mode != 2
    decorative = mode >= 2
    animated = mode == 1 || mode == 3
    precondition(mode <= (options ? 4 : 1) && fraction.isFinite && (0...1).contains(fraction)
      && (!indeterminate || fraction == 0), "Invalid progress properties")
  }
}

#if os(macOS)
final class BuiltinSlider: NSSlider {
  var model = NativeSliderState()
  var emit: (Data) -> Void = { _ in }
  init(label: String) {
    super.init(frame: .zero)
    minValue = 0; maxValue = 1; isContinuous = true
    target = self; action = #selector(changed)
    setAccessibilityLabel(label)
  }
  required init?(coder: NSCoder) { fatalError("init(coder:)") }
  func update(_ bytes: Data) {
    model = NativeSliderState(bytes)
    doubleValue = (model.value - model.min) / (model.max - model.min)
  }
  func edit(_ proposed: Double) {
    guard isEnabled, proposed.isFinite else { return }
    let value = model.snapped(proposed)
    guard value != model.value else {
      doubleValue = (model.value - model.min) / (model.max - model.min); return
    }
    let payload = model.event(value)
    model.value = value
    doubleValue = (value - model.min) / (model.max - model.min)
    emit(payload)
  }
  @objc private func changed() { edit(model.min + doubleValue * (model.max - model.min)) }
  override func keyDown(with event: NSEvent) {
    guard isEnabled else { return }
    switch event.keyCode {
    case 123: edit(model.increment(userInterfaceLayoutDirection == .rightToLeft))
    case 124: edit(model.increment(userInterfaceLayoutDirection != .rightToLeft))
    case 125: edit(model.increment(false))
    case 126: edit(model.increment(true))
    case 115: edit(model.min)
    case 119: edit(model.max)
    default: super.keyDown(with: event)
    }
  }
  override func accessibilityValue() -> Any? { model.value }
  override func accessibilityMinValue() -> Any? { model.min }
  override func accessibilityMaxValue() -> Any? { model.max }
  override func accessibilityPerformIncrement() -> Bool { guard isEnabled else { return false }; edit(model.increment(true)); return true }
  override func accessibilityPerformDecrement() -> Bool { guard isEnabled else { return false }; edit(model.increment(false)); return true }
  override func setAccessibilityValue(_ value: Any?) { if let value = value as? NSNumber, value.doubleValue.isFinite { edit(value.doubleValue) } }
}
final class BuiltinChoice: NSPopUpButton {
  var model: NativeChoiceState?
  var emit: (Data) -> Void = { _ in }
  private var actions: [ChoiceAction] = []
  init(label: String) { super.init(frame: .zero, pullsDown: false); setAccessibilityLabel(label) }
  required init?(coder: NSCoder) { fatalError("init(coder:)") }
  func update(_ bytes: Data) {
    let next = NativeChoiceState(bytes)
    if model?.revision != next.revision {
      menu?.cancelTracking(); removeAllItems(); actions.removeAll()
      for (index, item) in next.items.enumerated() {
        let action = ChoiceAction { [weak self] in
          guard let self, self.isEnabled, self.model?.revision == next.revision else { return }
          self.emit(next.event(index))
        }
        let entry = NSMenuItem(title: item.1, action: #selector(ChoiceAction.run), keyEquivalent: "")
        entry.target = action; menu?.addItem(entry); actions.append(action)
      }
    }
    model = next
    selectItem(at: next.selected ?? -1)
    if next.selected == nil { title = "—" }
  }
  override var isEnabled: Bool { didSet { if !isEnabled { menu?.cancelTracking() } } }
  func dispose() { menu?.cancelTracking(); actions.removeAll(); emit = { _ in } }
}
private final class ChoiceAction: NSObject {
  let action: () -> Void
  init(_ action: @escaping () -> Void) { self.action = action }
  @objc func run() { action() }
}
final class BuiltinProgress: NSProgressIndicator {
  private lazy var defaultDisplayWhenStopped = isDisplayedWhenStopped
  var spinning = false
  var disposed = false
  var suspended = false
  override init(frame: NSRect) { super.init(frame: frame); minValue = 0; maxValue = 1; style = .bar }
  required init?(coder: NSCoder) { fatalError("init(coder:)") }
  func update(_ model: NativeProgressState) {
    spinning = model.animated
    isIndeterminate = model.indeterminate
    isDisplayedWhenStopped = defaultDisplayWhenStopped || (model.indeterminate && !spinning)
    doubleValue = model.fraction
    setAccessibilityElement(!model.decorative)
    refresh()
  }
  func refresh() {
    if spinning && !disposed && !suspended && window != nil && !isHiddenOrHasHiddenAncestor { startAnimation(nil) }
    else { stopAnimation(nil) }
  }
  override func viewDidMoveToWindow() { super.viewDidMoveToWindow(); refresh() }
  override func viewDidMoveToSuperview() { super.viewDidMoveToSuperview(); refresh() }
  override func viewDidHide() { super.viewDidHide(); refresh() }
  override func viewDidUnhide() { super.viewDidUnhide(); refresh() }
  func dispose() { disposed = true; stopAnimation(nil) }
}
#else
final class BuiltinSlider: UISlider {
  var model = NativeSliderState()
  var emit: (Data) -> Void = { _ in }
  init(label: String) {
    super.init(frame: .zero); minimumValue = 0; maximumValue = 1
    accessibilityLabel = label; addTarget(self, action: #selector(changed), for: .valueChanged)
  }
  required init?(coder: NSCoder) { fatalError("init(coder:)") }
  func update(_ bytes: Data) {
    model = NativeSliderState(bytes)
    value = Float((model.value - model.min) / (model.max - model.min))
    accessibilityValue = model.accessibleValue
  }
  func edit(_ proposed: Double) {
    guard isEnabled, proposed.isFinite else { return }
    let next = model.snapped(proposed)
    guard next != model.value else {
      value = Float((model.value - model.min) / (model.max - model.min)); return
    }
    let payload = model.event(next); model.value = next
    value = Float((next - model.min) / (model.max - model.min))
    accessibilityValue = model.accessibleValue; emit(payload)
  }
  @objc private func changed() { edit(model.min + Double(value) * (model.max - model.min)) }
  override func pressesBegan(_ presses: Set<UIPress>, with event: UIPressesEvent?) {
    guard isEnabled else { return }
    var unhandled = Set<UIPress>()
    for press in presses {
      switch press.key?.keyCode {
      case .keyboardLeftArrow: edit(model.increment(effectiveUserInterfaceLayoutDirection == .rightToLeft))
      case .keyboardRightArrow: edit(model.increment(effectiveUserInterfaceLayoutDirection != .rightToLeft))
      case .keyboardDownArrow: edit(model.increment(false))
      case .keyboardUpArrow: edit(model.increment(true))
      case .keyboardHome: edit(model.min)
      case .keyboardEnd: edit(model.max)
      default: unhandled.insert(press)
      }
    }
    if !unhandled.isEmpty { super.pressesBegan(unhandled, with: event) }
  }
  override func accessibilityIncrement() { edit(model.increment(true)) }
  override func accessibilityDecrement() { edit(model.increment(false)) }
}
final class BuiltinChoice: UIButton {
  var model: NativeChoiceState?
  var emit: (Data) -> Void = { _ in }
  init(label: String) {
    super.init(frame: .zero); accessibilityLabel = label; showsMenuAsPrimaryAction = true
    setTitleColor(.link, for: .normal); titleLabel?.font = .preferredFont(forTextStyle: .body)
  }
  required init?(coder: NSCoder) { fatalError("init(coder:)") }
  func dismissMenu() { for interaction in interactions { (interaction as? UIContextMenuInteraction)?.dismissMenu() } }
  func update(_ bytes: Data) {
    let next = NativeChoiceState(bytes)
    if model?.revision != next.revision { dismissMenu() }
    model = next
    setTitle(next.selected.map { next.items[$0].1 } ?? "—", for: .normal)
    accessibilityValue = next.selected.map { next.items[$0].1 } ?? "None"
    menu = UIMenu(children: next.items.enumerated().map { index, item in
      UIAction(title: item.1, state: next.selected == index ? .on : .off) { [weak self] _ in
        guard let self, self.isEnabled, self.model?.revision == next.revision else { return }
        self.emit(next.event(index))
      }
    })
  }
  override var isEnabled: Bool { didSet { if !isEnabled { dismissMenu() } } }
  override func didMoveToWindow() { super.didMoveToWindow(); if window == nil { dismissMenu() } }
  func dispose() { dismissMenu(); menu = nil; emit = { _ in } }
}
final class BuiltinProgressBar: UIProgressView {
  override var accessibilityValue: String? {
    get {
      super.accessibilityValue ?? NumberFormatter.localizedString(
        from: NSNumber(value: progress), number: .percent)
    }
    set { super.accessibilityValue = newValue }
  }
}
final class BuiltinProgress: UIControl {
  let bar = BuiltinProgressBar(progressViewStyle: .default)
  let spinner = UIActivityIndicatorView(style: .medium)
  var spinning = false, disposed = false, suspended = false
  private var observers: [NSObjectProtocol] = []
  private var barTraits: UIAccessibilityTraits = []
  private var spinnerTraits: UIAccessibilityTraits = []
  override init(frame: CGRect) {
    super.init(frame: frame); addSubview(bar); addSubview(spinner)
    isAccessibilityElement = false
    bar.isUserInteractionEnabled = false; spinner.isUserInteractionEnabled = false
    barTraits = bar.accessibilityTraits; spinnerTraits = spinner.accessibilityTraits
    bar.isAccessibilityElement = true; spinner.isAccessibilityElement = false
    for name in [UIApplication.didEnterBackgroundNotification, UIApplication.didBecomeActiveNotification] {
      observers.append(NotificationCenter.default.addObserver(forName: name, object: nil, queue: .main) { [weak self] _ in self?.refresh() })
    }
  }
  required init?(coder: NSCoder) { fatalError("init(coder:)") }
  deinit { for observer in observers { NotificationCenter.default.removeObserver(observer) } }
  func update(_ model: NativeProgressState) {
    spinning = model.animated
    bar.progress = Float(model.fraction)
    bar.isHidden = model.indeterminate
    spinner.hidesWhenStopped = !model.indeterminate || spinning
    spinner.isHidden = !model.indeterminate
    accessibilityElementsHidden = model.decorative
    bar.isAccessibilityElement = !model.decorative && !model.indeterminate
    spinner.isAccessibilityElement = !model.decorative && model.indeterminate
    spinner.accessibilityValue = spinner.isAccessibilityElement ? "In progress" : nil
    refresh()
  }
  override func layoutSubviews() { super.layoutSubviews(); bar.frame = CGRect(x: 0, y: bounds.midY - 1, width: bounds.width, height: 2); spinner.center = CGPoint(x: bounds.midX, y: bounds.midY) }
  override var isHidden: Bool { didSet { refresh() } }
  override var accessibilityLabel: String? {
    didSet { bar.accessibilityLabel = accessibilityLabel; spinner.accessibilityLabel = accessibilityLabel }
  }
  override var isEnabled: Bool {
    didSet {
      bar.isUserInteractionEnabled = false; spinner.isUserInteractionEnabled = false
      bar.accessibilityTraits = isEnabled ? barTraits : barTraits.union(.notEnabled)
      spinner.accessibilityTraits = isEnabled ? spinnerTraits : spinnerTraits.union(.notEnabled)
    }
  }
  override func didMoveToWindow() { super.didMoveToWindow(); refresh() }
  override func didMoveToSuperview() { super.didMoveToSuperview(); refresh() }
  func refresh() {
    if spinning && !disposed && !suspended && window != nil && !isHidden && UIApplication.shared.applicationState != .background { spinner.startAnimating() }
    else { spinner.stopAnimating() }
  }
  func dispose() { disposed = true; spinner.stopAnimating(); for observer in observers { NotificationCenter.default.removeObserver(observer) }; observers.removeAll() }
}
#endif

func builtinControlFactory(_ name: String, _ version: UInt32) -> EidosNativeRegistry.Factory? {
  guard version == 1 else { return nil }
  switch name {
  case "dev.eidos.tabs", "dev.eidos.toolbar":
    return { label, properties, emit, _ in
      let view = NativeBar(tabs: name == "dev.eidos.tabs", label: label)
      view.emit = emit
      view.update(properties)
      return EidosNativeComponent(view: view, update: view.update, measure: view.measure,
        requestFocus: view.focusButton, keyboardState: { .navigation }, dispose: { view.emit = { _ in } })
    }
  case "dev.eidos.slider":
    return { label, properties, emit, _ in
      let view = BuiltinSlider(label: label); view.emit = emit; view.update(properties)
      return EidosNativeComponent(view: view, update: view.update, measure: { size in CGSize(width: min(240, size.width), height: 32) }, dispose: { view.emit = { _ in } })
    }
  case "dev.eidos.segmented":
    return { label, properties, emit, _ in
      let binding = SegmentBinding(label: label)
      binding.emit = emit
      binding.update(properties)
      return EidosNativeComponent(view: binding.view, update: binding.update,
        measure: binding.measure, dispose: binding.dispose)
    }
  case "dev.eidos.choice":
    return { label, properties, emit, _ in
      let view = BuiltinChoice(label: label); view.emit = emit; view.update(properties)
      return EidosNativeComponent(view: view, update: view.update, measure: { size in
        #if os(macOS)
          let intrinsic = view.intrinsicContentSize
        #else
          let intrinsic = view.sizeThatFits(size)
        #endif
        return CGSize(width: min(size.width, max(80, intrinsic.width)), height: max(32, intrinsic.height))
      }, dispose: view.dispose)
    }
  case "dev.eidos.progress", "dev.eidos.progress-options":
    return { label, properties, _, _ in
      let view = BuiltinProgress(frame: .zero)
      #if os(macOS)
        view.setAccessibilityLabel(label)
      #else
        view.accessibilityLabel = label
      #endif
      func update(_ bytes: Data) {
        view.update(NativeProgressState(bytes, options: name == "dev.eidos.progress-options"))
      }
      update(properties)
      return EidosNativeComponent(view: view, update: update, measure: { size in CGSize(width: min(200, size.width), height: 24) }, dispose: view.dispose)
    }
  default: return nil
  }
}

#if os(macOS)
  final class NativeScrim: NSView {
    var dismiss: (() -> Void)?
    var dismissalEnabled = true { didSet { if !dismissalEnabled { down = false } } }
    private var down = false
    override var acceptsFirstResponder: Bool { false }
    override var mouseDownCanMoveWindow: Bool { false }
    override func isAccessibilityElement() -> Bool { false }
    override func viewDidHide() { super.viewDidHide(); down = false }
    override func viewWillMove(toWindow newWindow: NSWindow?) {
      down = false
      super.viewWillMove(toWindow: newWindow)
    }
    override func mouseDown(with event: NSEvent) {
      down = dismissalEnabled && !event.modifierFlags.contains(.control)
    }
    override func mouseDragged(with event: NSEvent) { down = false }
    override func mouseUp(with event: NSEvent) {
      let started = down
      down = false
      guard started, let content = window?.contentView,
        content.hitTest(content.superview?.convert(event.locationInWindow, from: nil)
          ?? event.locationInWindow) === self else { return }
      dismiss?()
    }
    override func rightMouseDown(with event: NSEvent) {}
    override func rightMouseDragged(with event: NSEvent) {}
    override func rightMouseUp(with event: NSEvent) {}
    override func otherMouseDown(with event: NSEvent) {}
    override func otherMouseDragged(with event: NSEvent) {}
    override func otherMouseUp(with event: NSEvent) {}
    override func scrollWheel(with event: NSEvent) {}
  }
#else
  final class NativeScrim: UIView {
    var dismiss: (() -> Void)?
    override var canBecomeFocused: Bool { false }
    private lazy var tap = UITapGestureRecognizer(target: self, action: #selector(tapped))
    var dismissalEnabled: Bool {
      get { tap.isEnabled }
      set { if tap.isEnabled != newValue { tap.isEnabled = newValue } }
    }
    override init(frame: CGRect) {
      super.init(frame: frame)
      isAccessibilityElement = false
      addGestureRecognizer(tap)
    }
    required init?(coder: NSCoder) { fatalError() }
    @objc private func tapped() { dismiss?() }
  }
#endif
