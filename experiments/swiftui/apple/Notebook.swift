import SwiftUI
import TrialPages

// The trial has a fixed set of pages. The tab selection is still the Eidos
// choice binding, including the revision check when the event reaches Rust.
private final class Page: Identifiable {
  let id: Data
  let title: String
  let symbol: String
  let host: EidosHost

  init(index: Int, key: String, title: String) {
    id = Data(key.utf8)
    self.title = title
    symbol = ["note.text", "checklist", "link"][index]
    let registry = EidosNativeRegistry()
    registerInlineControls(registry)
    guard let app = trial_page_create(UInt32(index)) else { preconditionFailure("Unknown notebook page") }
    host = EidosHost(application: app, registry: registry)
    host.lifecycle(UInt32(EIDOS_LAUNCH))
  }
}

private final class Notebook: ObservableObject {
  @Published private(set) var model: NativeChoiceState
  let pages: [Page]
  var emit: ((Data) -> Void)?
  let symbols = ProcessInfo.processInfo.environment["EIDOS_TAB_SYMBOLS"] == "1"

  init(_ bytes: Data, emit: @escaping (Data) -> Void) {
    let state = NativeChoiceState(bytes)
    model = state
    self.emit = emit
    pages = state.items.enumerated().map { Page(index: $0.offset, key: $0.element.0, title: $0.element.1) }
  }

  var selection: Binding<Data> {
    Binding(get: { self.pages[self.model.selected ?? 0].id }, set: { key in
      guard let index = self.pages.firstIndex(where: { $0.id == key }),
            index != self.model.selected else { return }
      self.emit?(self.model.event(index))
    })
  }

  func update(_ bytes: Data) {
    let next = NativeChoiceState(bytes)
    precondition(next.items.map { Data($0.0.utf8) } == pages.map(\.id))
    model = next
  }

  func close() {
    emit = nil
    for page in pages { _ = page.host.close() }
  }
}

// A page may disappear from SwiftUI and be reinserted. The notebook keeps
// its Eidos host alive until the entire container is disposed.
private final class PageSlot: NativeView {
  weak var host: EidosHost?
  func attach(_ page: Page) {
    guard host !== page.host else { return }
    host = page.host
    addSubview(page.host.root)
    resizePage()
  }
  private func resizePage() {
    guard let host, !host.closed, !bounds.isEmpty, host.root.frame.size != bounds.size else { return }
    host.resize(bounds.size)
  }
  #if os(macOS)
    override func layout() { super.layout(); resizePage() }
  #else
    override func layoutSubviews() { super.layoutSubviews(); resizePage() }
  #endif
}

#if os(macOS)
private struct PageContent: NSViewRepresentable {
  let page: Page
  func makeNSView(context: Context) -> PageSlot { PageSlot() }
  func updateNSView(_ view: PageSlot, context: Context) { view.attach(page) }
}
#else
private struct PageContent: UIViewRepresentable {
  let page: Page
  func makeUIView(context: Context) -> PageSlot { PageSlot() }
  func updateUIView(_ view: PageSlot, context: Context) { view.attach(page) }
}
#endif

private struct NotebookPage: View {
  let page: Page
  @State private var details = false
  var body: some View {
    Group {
      #if os(macOS)
        // AppKit owns the window toolbar. Keep the actions local to the tab.
        VStack(spacing: 0) {
          HStack {
            Text(page.title).font(.title2.bold())
            Spacer()
            Button("Details") { details = true }
          }
          .padding([.horizontal, .top], 20)
          PageContent(page: page).frame(maxWidth: .infinity, maxHeight: .infinity)
        }
      #else
        NavigationStack {
          PageContent(page: page)
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .navigationTitle(page.title)
            .toolbar {
              ToolbarItem(placement: .primaryAction) { Button("Details") { details = true } }
            }
        }
      #endif
    }
    .sheet(isPresented: $details) {
      VStack(spacing: 20) {
        Text("Travel journal").font(.headline)
        Button("Done") { details = false }.keyboardShortcut(.defaultAction)
      }
      .padding(32)
      #if !os(macOS)
        .presentationDetents([.medium])
      #endif
    }
  }
}

private struct NotebookView: View {
  @ObservedObject var notebook: Notebook
  var body: some View {
    TabView(selection: notebook.selection) {
      ForEach(notebook.pages) { page in
        NotebookPage(page: page)
          .tabItem {
            if notebook.symbols { Label(page.title, systemImage: page.symbol) }
            else { Text(verbatim: page.title) }
          }
          .tag(page.id)
      }
    }
  }
}

#if !os(macOS)
private final class ShellSlot: UIView {
  let controller: UIHostingController<NotebookView>
  init(_ notebook: Notebook) {
    controller = UIHostingController(rootView: NotebookView(notebook: notebook))
    super.init(frame: .zero)
  }
  required init?(coder: NSCoder) { fatalError("init(coder:)") }

  override func didMoveToWindow() {
    super.didMoveToWindow()
    var responder: UIResponder? = window == nil ? nil : self
    while let current = responder, !(current is UIViewController) { responder = current.next }
    let owner = responder as? UIViewController
    guard owner !== controller.parent else { return }
    detach()
    guard let owner else { return }
    owner.addChild(controller)
    controller.view.frame = bounds
    controller.view.autoresizingMask = [.flexibleWidth, .flexibleHeight]
    addSubview(controller.view)
    controller.didMove(toParent: owner)
  }

  func detach() {
    guard controller.parent != nil else { return }
    controller.willMove(toParent: nil)
    controller.view.removeFromSuperview()
    controller.removeFromParent()
  }
}
#endif

func registerTrial(_ registry: EidosNativeRegistry) {
  switch ProcessInfo.processInfo.environment["EIDOS_TRIAL"] {
  case "inline": registerInlineControls(registry)
  case "shell":
    registry.register("dev.eidos.tabs", version: 1) { _, bytes, emit, _ in
      let notebook = Notebook(bytes, emit: emit)
      #if os(macOS)
        let slot = NSHostingView(rootView: NotebookView(notebook: notebook))
        slot.sizingOptions = []
      #else
        let slot = ShellSlot(notebook)
      #endif
      return EidosNativeComponent(view: slot, update: notebook.update, measure: { _ in .zero },
        dispose: {
          #if !os(macOS)
            slot.detach()
          #endif
          notebook.close()
        })
    }
  default: break
  }
}
