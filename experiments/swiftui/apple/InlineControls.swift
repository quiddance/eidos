import SwiftUI

#if os(macOS)
  typealias InlineBase = NSControl
#else
  typealias InlineBase = UIControl
#endif

private struct InlineItem: Identifiable {
  let id: Data
  let title: String
}

private struct InlinePicker: View {
  let label: String
  let segmented: Bool
  let items: [InlineItem]
  let selection: Binding<Data?>
  let enabled: Bool

  var body: some View {
    let picker = Picker(selection: selection) {
      if !segmented && selection.wrappedValue == nil {
        Text("—").tag(nil as Data?).disabled(true)
      }
      ForEach(items) { item in
        Text(verbatim: item.title).tag(Optional(item.id))
      }
    } label: {
      Text(verbatim: label)
    }
    Group {
      if segmented {
        picker.pickerStyle(.segmented)
      } else {
        picker.pickerStyle(.menu)
      }
    }
    .labelsHidden()
    .accessibilityLabel(Text(verbatim: label))
    .disabled(!enabled || items.isEmpty)
  }
}

@available(macOS 13, iOS 16, *)
final class InlineControl: InlineBase {
  private(set) var model: NativeChoiceState
  private let label: String
  private let segmented: Bool
  private var emit: ((Data) -> Void)?
  private var invalidate: (() -> Void)?
  private var items: [InlineItem] = []
  #if os(macOS)
    private var host: NSHostingView<InlinePicker>?
  #else
    private var host: (UIView & UIContentView)?
  #endif

  init(label: String, segmented: Bool, bytes: Data, emit: @escaping (Data) -> Void,
       invalidate: @escaping () -> Void) {
    self.label = label
    self.segmented = segmented
    self.emit = emit
    self.invalidate = invalidate
    model = NativeChoiceState(bytes)
    super.init(frame: .zero)
    reload()
  }

  required init?(coder: NSCoder) { fatalError("init(coder:)") }

  override var isEnabled: Bool {
    didSet { if oldValue != isEnabled { render() } }
  }

  var selection: Binding<Data?> {
    let snapshot = model
    let keys = items.map(\.id)
    return Binding(get: { snapshot.selected.map { keys[$0] } }, set: { [weak self] key in
      guard let self, self.isEnabled, self.model.revision == snapshot.revision,
            let key, let index = keys.firstIndex(of: key), index != snapshot.selected else { return }
      self.emit?(snapshot.event(index))
    })
  }

  func update(_ bytes: Data) {
    model = NativeChoiceState(bytes)
    reload()
  }

  private func reload() {
    items = model.items.map { InlineItem(id: Data($0.0.utf8), title: $0.1) }
    render()
  }

  private func render() {
    guard emit != nil else { return }
    let picker = InlinePicker(label: label, segmented: segmented, items: items,
                              selection: selection, enabled: isEnabled)
    #if os(macOS)
      if let host { host.rootView = picker; return }
      let child = NSHostingView(rootView: picker)
      child.autoresizingMask = [.width, .height]
    #else
      let configuration = UIHostingConfiguration { picker }.margins(.all, 0)
      if let host { host.configuration = configuration; return }
      let child = configuration.makeContentView()
      child.autoresizingMask = [.flexibleWidth, .flexibleHeight]
    #endif
    child.frame = bounds
    addSubview(child)
    host = child
  }

  func measure(_ size: CGSize) -> CGSize {
    guard let host else { return .zero }
    #if os(macOS)
      let ideal = host.fittingSize
    #else
      let ideal = host.sizeThatFits(CGSize(width: CGFloat.greatestFiniteMagnitude, height: CGFloat.greatestFiniteMagnitude))
    #endif
    return CGSize(width: min(size.width, ceil(ideal.width)), height: ceil(ideal.height))
  }

  #if !os(macOS)
    override func traitCollectionDidChange(_ previous: UITraitCollection?) {
      super.traitCollectionDidChange(previous)
      if previous?.preferredContentSizeCategory != traitCollection.preferredContentSizeCategory {
        invalidate?()
      }
    }
  #endif

  func dispose() {
    emit = nil
    invalidate = nil
    host?.removeFromSuperview()
    host = nil
  }
}

func registerInlineControls(_ registry: EidosNativeRegistry) {
  guard #available(macOS 13, iOS 16, *) else { return }
  for name in ["dev.eidos.segmented", "dev.eidos.choice"] {
    registry.register(name, version: 1) { label, bytes, emit, invalidate in
      let view = InlineControl(label: label, segmented: name == "dev.eidos.segmented",
                               bytes: bytes, emit: emit, invalidate: invalidate)
      return EidosNativeComponent(view: view, update: view.update, measure: view.measure,
                                  dispose: view.dispose)
    }
  }
}
