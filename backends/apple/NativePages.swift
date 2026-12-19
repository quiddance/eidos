import SwiftUI

// The page tree belongs to Eidos. SwiftUI hosts that tree in the selected
// destination and reports its available size after accounting for system bars.
private struct PageState {
  struct Item: Identifiable {
    let id: Data
    let title: String
    let symbol: String?
  }
  let holder: UInt32
  let revision: UInt64
  let items: [Item]
  let selected: Int
  let action: String

  init(_ bytes: Data, tabs: Bool) {
    var reader = NativeControlReader(bytes)
    holder = reader.u32()
    revision = reader.u64()
    let count = Int(reader.u32())
    selected = Int(reader.u32())
    precondition(count <= 4096 && (count == 0 ? tabs : selected < count))
    var entries = [Item]()
    var keys = Set<Data>()
    for _ in 0..<count {
      let keyLength = Int(reader.u32()), titleLength = Int(reader.u32()), iconLength = Int(reader.u32())
      let key = Data(reader.text(keyLength).utf8)
      precondition(!key.isEmpty && keys.insert(key).inserted)
      let title = reader.text(titleLength)
      let icon = reader.text(iconLength)
      entries.append(Item(id: key, title: title, symbol: icon.isEmpty ? nil : nativeSymbolName(icon)))
    }
    items = entries
    let actionLength = tabs ? 0 : Int(reader.u32())
    action = reader.text(actionLength)
    reader.end()
  }

  func event(_ kind: UInt32, _ value: UInt32, _ extra: UInt32 = 0) -> Data {
    var revision = revision.littleEndian
    var result = withUnsafeBytes(of: &revision) { Data($0) }
    [kind.littleEndian, value.littleEndian, extra.littleEndian].withUnsafeBytes {
      result.append(contentsOf: $0)
    }
    return result
  }
}

private final class PageModel: ObservableObject {
  @Published var state: PageState
  @Published var enabled = true
  let tabs: Bool
  let label: String
  weak var holder: NativeView?
  var emit: ((Data) -> Void)?
  private var lastSize: CGSize?
  private let slots = NSHashTable<PageSlot>.weakObjects()

  init(_ state: PageState, tabs: Bool, label: String, holder: NativeView, emit: @escaping (Data) -> Void) {
    self.state = state
    self.tabs = tabs
    self.label = label
    self.holder = holder
    self.emit = emit
  }

  func update(_ bytes: Data) {
    let next = PageState(bytes, tabs: tabs)
    precondition(next.holder == state.holder)
    state = next
    // TabView caches previously visited tabs without calling updateUIView
    // when switching back. Reattach any existing destination explicitly.
    for slot in slots.allObjects { slot.attach() }
  }

  func register(_ slot: PageSlot) {
    slots.add(slot)
    slot.attach()
  }

  func setEnabled(_ value: Bool) {
    guard enabled != value else { return }
    enabled = value
    // Rust ignores events from a covered or disabled control. A resize
    // during a sheet must be reported again when the sheet closes.
    if value {
      lastSize = nil
      for slot in slots.allObjects { slot.attach() }
    }
  }

  func send(_ snapshot: PageState, _ index: Int, action: Bool = false) {
    guard enabled, snapshot.revision == state.revision, snapshot.items.indices.contains(index),
          action || index != snapshot.selected else { return }
    emit?(snapshot.event(action ? 2 : 0, UInt32(index)))
  }

  func resize(_ size: CGSize) {
    let available = CGSize(width: size.width.rounded(.down), height: size.height.rounded(.down))
    guard enabled, available != lastSize, available.width > 0, available.height > 0,
          available.width <= 65536, available.height <= 65536 else { return }
    lastSize = available
    emit?(state.event(1, UInt32(available.width), UInt32(available.height)))
  }
}

// SwiftUI may retain an outgoing destination. Only the current slot can
// reparent the keyed holder or request a Taffy layout.
private final class PageSlot: NativeView {
  weak var model: PageModel?
  private var key = Data()

  func display(_ model: PageModel, key: Data) {
    self.key = key
    self.model = model
    model.register(self)
  }
  func attach() {
    guard let model, window != nil else { return }
    let state = model.state
    guard !state.items.isEmpty, state.items[state.selected].id == key,
          let holder = model.holder else { return }
    if holder.superview !== self { addSubview(holder) }
    report()
  }
  private func report() {
    guard let model, model.holder?.superview === self else { return }
    model.resize(bounds.size)
  }
  #if os(macOS)
    override var isFlipped: Bool { true }
    override func viewDidMoveToWindow() { super.viewDidMoveToWindow(); attach() }
    override func layout() { super.layout(); report() }
  #else
    override func didMoveToWindow() { super.didMoveToWindow(); attach() }
    override func layoutSubviews() { super.layoutSubviews(); report() }
  #endif
}

#if os(macOS)
private struct PageContent: NSViewRepresentable {
  let model: PageModel
  let key: Data
  func makeNSView(context: Context) -> PageSlot { PageSlot() }
  func updateNSView(_ view: PageSlot, context: Context) { view.display(model, key: key) }
}
#else
private struct PageContent: UIViewRepresentable {
  let model: PageModel
  let key: Data
  func makeUIView(context: Context) -> PageSlot { PageSlot() }
  func updateUIView(_ view: PageSlot, context: Context) { view.display(model, key: key) }
}
#endif

private struct NativePages: View {
  @ObservedObject var model: PageModel

  var body: some View {
    let state = model.state
    Group {
      if !state.items.isEmpty {
        if model.tabs {
          let selection = Binding<Data>(
            get: { state.items[state.selected].id },
            set: { key in
              if let index = state.items.firstIndex(where: { $0.id == key }) {
                model.send(state, index)
              }
            })
          TabView(selection: selection) {
            ForEach(state.items) { item in
              content(item)
                .tabItem {
                  if let symbol = item.symbol { Label(item.title, systemImage: symbol) }
                  else { Text(verbatim: item.title) }
                }
                .tag(item.id)
            }
          }
          .accessibilityLabel(Text(verbatim: model.label))
        } else {
          #if !os(macOS)
            navigation(state)
          #endif
        }
      }
    }
    .disabled(!model.enabled)
  }

  private func content(_ item: PageState.Item) -> some View {
    PageContent(model: model, key: item.id)
      .frame(maxWidth: .infinity, maxHeight: .infinity)
  }

  #if !os(macOS)
    private func navigation(_ state: PageState) -> some View {
      let keys = state.items.dropFirst().map(\.id)
      let path = Binding<[Data]>(get: { keys }, set: { next in
        guard next.count < keys.count, keys.starts(with: next) else { return }
        model.send(state, next.count)
      })
      return NavigationStack(path: path) {
        destination(state.items[0], state)
          .navigationDestination(for: Data.self) { key in
            if let item = state.items.first(where: { $0.id == key }) {
              destination(item, state)
            }
          }
      }
    }

    private func destination(_ item: PageState.Item, _ state: PageState) -> some View {
      content(item)
        .navigationTitle(Text(verbatim: item.title))
        .navigationBarTitleDisplayMode(.inline)
        .toolbar {
          if !state.action.isEmpty {
            ToolbarItem(placement: .primaryAction) {
              Button(state.action) { model.send(state, state.selected, action: true) }
            }
          }
        }
    }
  #endif
}

private final class PageContainer: NativeView, NativeEditingEnabled {
  let model: PageModel
  #if os(macOS)
    private let hosting: NSHostingView<NativePages>
  #else
    private let hosting: UIHostingController<NativePages>
  #endif

  init(_ model: PageModel) {
    self.model = model
    let root = NativePages(model: model)
    #if os(macOS)
      hosting = NSHostingView(rootView: root)
      hosting.sizingOptions = []
    #else
      hosting = UIHostingController(rootView: root)
    #endif
    super.init(frame: .zero)
    #if os(macOS)
      hosting.frame = bounds
      hosting.autoresizingMask = [.width, .height]
      addSubview(hosting)
    #else
      clipsToBounds = true
      hosting.view.backgroundColor = .clear
      hosting.view.autoresizingMask = [.flexibleWidth, .flexibleHeight]
    #endif
  }
  required init?(coder: NSCoder) { fatalError("init(coder:)") }

  func editingEnabled(_ enabled: Bool) {
    model.setEnabled(enabled)
  }

  #if !os(macOS)
    override func didMoveToWindow() {
      super.didMoveToWindow()
      var owner: UIResponder? = window == nil ? nil : next
      while let current = owner, !(current is UIViewController) { owner = current.next }
      let controller = owner as? UIViewController
      guard controller !== hosting.parent else { return }
      detach()
      guard let controller else { return }
      controller.addChild(hosting)
      hosting.view.frame = bounds
      addSubview(hosting.view)
      hosting.didMove(toParent: controller)
    }
    private func detach() {
      guard hosting.parent != nil else { return }
      hosting.willMove(toParent: nil)
      hosting.view.removeFromSuperview()
      hosting.removeFromParent()
    }
  #endif

  func dispose() {
    model.emit = nil
    model.holder = nil
    #if os(macOS)
      hosting.removeFromSuperview()
    #else
      detach()
    #endif
  }
}

extension EidosHost {
  func pageFactory(_ name: String, _ version: UInt32, parent: Int32) -> EidosNativeRegistry.Factory? {
    guard version == 1, name == "dev.eidos.tab-view" || name == "dev.eidos.navigation-stack" else { return nil }
    let tabs = name == "dev.eidos.tab-view"
    return { [unowned self] label, bytes, emit, _ in
      let state = PageState(bytes, tabs: tabs)
      guard let holder = self.views[state.holder], self.parents[state.holder] == parent,
            self.kinds[state.holder] == 10 else { preconditionFailure("Invalid page holder") }
      let model = PageModel(state, tabs: tabs, label: label, holder: holder, emit: emit)
      let container = PageContainer(model)
      return EidosNativeComponent(view: container, update: model.update, measure: { _ in .zero },
                                  dispose: container.dispose)
    }
  }
}
