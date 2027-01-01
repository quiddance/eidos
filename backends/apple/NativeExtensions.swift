import Foundation

#if os(macOS)
  import AppKit
#else
  import UIKit
#endif

func data(_ bytes: EidosBytes) -> Data {
  guard let pointer = bytes.data, bytes.len > 0 else { return Data() }
  return Data(bytes: pointer, count: bytes.len)
}

public enum EidosKeyboardState: UInt32 { case unknown = 0, navigation = 1, textInput = 2, composing = 3 }

public final class EidosNativeComponent {
  public let view: NativeView
  let update: (Data) -> Void
  let measure: (CGSize) -> CGSize
  let dispose: () -> Void
  let requestFocus: () -> Bool
  let keyboardState: (() -> EidosKeyboardState)?
  var iosInputFocused = false
  var focusChanged: ((Bool) -> Void)?
  public func iosInputFocusChanged(_ focused: Bool) {
    precondition(Thread.isMainThread)
    iosInputFocused = focused
    focusChanged?(focused)
  }
  public init(
    view: NativeView, update: @escaping (Data) -> Void,
    measure: @escaping (CGSize) -> CGSize, requestFocus: (() -> Bool)? = nil,
    keyboardState: (() -> EidosKeyboardState)? = nil,
    dispose: @escaping () -> Void
  ) {
    self.view = view
    self.update = update
    self.measure = measure
    self.dispose = dispose
    self.keyboardState = keyboardState
    self.requestFocus = requestFocus ?? { [weak view] in view.map(requestNativeFocus) ?? false }
  }
}

public final class EidosNativeRegistry {
  public typealias Factory = (String, Data, @escaping (Data) -> Void, @escaping () -> Void) ->
    EidosNativeComponent
  private var factories: [String: [UInt32: Factory]] = [:]
  #if os(macOS)
    private(set) var templateImages: [String: NSImage] = [:]
    public func registerTemplateImage(_ key: String, image: NSImage) {
      precondition(Thread.isMainThread)
      precondition(!key.isEmpty && templateImages[key] == nil, "Invalid or duplicate template image key")
      let template = image.copy() as! NSImage
      template.isTemplate = true
      template.accessibilityDescription = nil
      templateImages[key] = template
    }
  #else
    private(set) var templateImages: [String: UIImage] = [:]
    public func registerTemplateImage(_ key: String, image: UIImage) {
      precondition(Thread.isMainThread)
      precondition(!key.isEmpty && templateImages[key] == nil, "Invalid or duplicate template image key")
      templateImages[key] = image.withRenderingMode(.alwaysTemplate)
    }
  #endif
  public init() {}
  public func hasTemplateImage(_ key: String) -> Bool {
    precondition(Thread.isMainThread)
    return templateImages[key] != nil
  }
  public func register(_ name: String, version: UInt32, factory: @escaping Factory) {
    precondition(Thread.isMainThread)
    precondition(factories[name]?[version] == nil, "Duplicate native extension registration")
    factories[name, default: [:]][version] = factory
  }
  func factory(_ name: String, _ version: UInt32, fallback: Factory? = nil) -> Factory {
    guard let factory = factories[name]?[version] ?? fallback ?? builtinControlFactory(name, version) ?? builtinEditorFactory(name, version) ?? builtinPickerFactory(name, version) ?? builtinSplitFactory(name, version) else {
      preconditionFailure("Unsupported native extension \(name) version \(version)")
    }
    return factory
  }
}

final class EidosWakeToken {
  private let lock = NSLock()
  private var active = true
  private var scheduled = false
  private weak var host: EidosHost?
  init(host: EidosHost) { self.host = host }
  func schedule() {
    lock.lock()
    guard active, !scheduled else {
      lock.unlock()
      return
    }
    scheduled = true
    lock.unlock()
    DispatchQueue.main.async { [self] in
      lock.lock()
      let deliver = active
      scheduled = false
      lock.unlock()
      if deliver { host?.drain() }
    }
  }
  func cancel() {
    lock.lock()
    active = false
    lock.unlock()
  }
}

extension EidosHost {
  func makeExtension(_ command: EidosCommand) -> NativeView {
    let id = command.id
    let spec = command.native_extension
    let name = string(spec.name)
    let isImage = name == "dev.eidos.image" && spec.version == 1
    let fallback = isImage ? images.factory() : pageFactory(name, spec.version, parent: command.parent)
    let factory = registry.factory(name, spec.version, fallback: fallback)
    let ready: (@escaping () -> Void) -> Void = { [weak self] action in
      if isImage { self?.images.onReady(action) } else { DispatchQueue.main.async(execute: action) }
    }
    let component = factory(
      string(command.label), data(spec.properties),
      { [weak self] payload in
        // Always defer: factories, updates and native measurement can emit while Rust arrays are borrowed.
        let owned = Data(payload)
        ready { [weak self] in
          guard let self, !self.closed, self.components[id] != nil else { return }
          owned.withUnsafeBytes { buffer in
            self.check(
              eidos_ui_extension_event(
                self.app, id,
                EidosBytes(data: buffer.bindMemory(to: UInt8.self).baseAddress, len: buffer.count)))
          }
          self.flush()
        }
      },
      { [weak self] in
        ready { [weak self] in
          guard let self, !self.closed, self.components[id] != nil else { return }
          self.check(eidos_ui_invalidate_node(self.app, id))
          self.flush()
        }
      })
    if let progress = component.view as? NativeProgressLifecycle {
      progress.suspended = controlsSuspended; progress.refresh()
    }
    components[id] = component
    return component.view
  }
}
