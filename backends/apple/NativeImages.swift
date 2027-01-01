import Foundation
import ImageIO
import CoreGraphics
#if os(macOS)
import AppKit
#else
import UIKit
#endif

// These reservations track owned encoded/pixel buffers, not codec scratch or GPU copies.
final class NativeImages {
  static let encodedLimit = 64 * 1024 * 1024
  static let decodedLimit = 128 * 1024 * 1024
  final class Cancellation {
    private let lock = NSLock()
    private var value = false
    var cancelled: Bool { lock.lock(); defer { lock.unlock() }; return value }
    func cancel() { lock.lock(); value = true; lock.unlock() }
  }
  final class Work {
    let encoded: Data
    let format: UInt32
    let cancellation: Cancellation
    init(_ resource: Resource) { encoded = resource.encoded!; format = resource.format; cancellation = resource.cancellation }
  }
  final class Resource {
    let id: UInt32
    let format: UInt32
    let cancellation = Cancellation()
    var encoded: Data?
    var image: CGImage?
    var bindings: [ObjectIdentifier: Binding] = [:]
    var state: UInt32 = 0, error: UInt32 = 0
    var width = 0, height = 0, encodedSize = 0, reserved = 0
    var accepted = false
    var work: Work?
    init(_ id: UInt32, _ format: UInt32) { self.id = id; self.format = format }
  }
  struct Plan {
    let source: CGImageSource
    let width: Int, height: Int, orientation: Int, rawBytes: Int, outputStride: Int, reservation: Int
  }
  struct Failure: Error { let code: UInt32 }
  private weak var host: EidosHost?
  private let worker = DispatchQueue(label: "dev.eidos.image-decode", qos: .userInitiated)
  private(set) var resources: [UInt32: Resource] = [:]
  private var queued: [Resource] = []
  private var active: Resource?
  private var held: [() -> Void] = []
  private(set) var encodedBytes = 0, decodedBytes = 0, accepted = 0
  private(set) var closed = false
  init(host: EidosHost) { self.host = host }
  func onReady(_ action: @escaping () -> Void) {
    DispatchQueue.main.async { [weak self] in
      guard let self, !self.closed, let host = self.host, !host.closed else { return }
      if host.applying || host.pumping { self.held.append(action) } else { action() }
    }
  }
  func resume() {
    guard !held.isEmpty, !closed, let host, !host.closed, !host.applying, !host.pumping else { return }
    let ready = held; held.removeAll()
    for action in ready { onReady(action) }
  }
  func command(_ command: EidosCommand) {
    if command.op == 12 {
      precondition(command.text.len == 0, "Image release has unexpected payload")
      release(command.id); return
    }
    precondition(command.id != 0 && resources[command.id] == nil, "Invalid image resource identity")
    let resource = Resource(command.id, command.kind); resources[command.id] = resource
    var error: UInt32 = 0
    if command.index != 1 || !(1...2).contains(command.kind) { error = 2 }
    else if command.text.len == 0 || command.text.data == nil { error = 1 }
    else if command.text.len > 16 * 1024 * 1024 { error = 3 }
    else if accepted >= 256 || queued.count >= 64 || command.text.len > Self.encodedLimit - encodedBytes { error = 4 }
    if error != 0 { resource.state = 2; resource.error = error; return }
    resource.encoded = data(command.text)
    guard Self.signature(resource.encoded!, resource.format) else { resource.encoded = nil; resource.state = 2; resource.error = 1; return }
    resource.encodedSize = command.text.len; encodedBytes += resource.encodedSize
    resource.accepted = true; accepted += 1; queued.append(resource)
    onReady { [weak self] in self?.startNext() }
  }
  static func signature(_ bytes: Data, _ format: UInt32) -> Bool {
    if format == 2 { return bytes.count >= 3 && bytes[0] == 255 && bytes[1] == 216 && bytes[2] == 255 }
    return bytes.starts(with: [137, 80, 78, 71, 13, 10, 26, 10])
  }
  func release(_ id: UInt32) {
    guard let resource = resources.removeValue(forKey: id) else { return }
    resource.cancellation.cancel(); queued.removeAll { $0 === resource }
    for binding in resource.bindings.values { binding.clearImage() }
    resource.bindings.removeAll(); resource.image = nil
    if active !== resource { retire(resource) }
  }
  private func retire(_ resource: Resource) {
    encodedBytes -= resource.encodedSize; resource.encodedSize = 0; resource.encoded = nil
    decodedBytes -= resource.reserved; resource.reserved = 0
    if resource.accepted { accepted -= 1; resource.accepted = false }
  }
  private func notify(_ resource: Resource) {
    for binding in resource.bindings.values {
      let id = binding.resourceID, revision = binding.revision
      onReady { [weak binding] in
        guard let binding, !binding.disposed, binding.resource === resource,
          binding.resourceID == id, binding.revision == revision else { return }
        binding.observe(resource)
      }
    }
  }
  private func startNext() {
    guard !closed, active == nil, !queued.isEmpty else { return }
    let resource = queued.removeFirst()
    let work = Work(resource); resource.work = work; active = resource
    worker.async { [weak self] in
      let result: Result<Plan, Failure>
      do { result = .success(try Self.probe(work)) }
      catch let error as Failure { result = .failure(error) }
      catch { result = .failure(Failure(code: 6)) }
      DispatchQueue.main.async { [weak self] in self?.probed(work, result) }
    }
  }
  static func probe(_ work: Work) throws -> Plan {
    guard !work.cancellation.cancelled else { throw Failure(code: 6) }
    guard let source = CGImageSourceCreateWithData(work.encoded as CFData, [kCGImageSourceShouldCache: false] as CFDictionary),
      CGImageSourceGetCount(source) > 0,
      let properties = CGImageSourceCopyPropertiesAtIndex(source, 0, nil) as? [CFString: Any],
      let width = (properties[kCGImagePropertyPixelWidth] as? NSNumber)?.intValue,
      let height = (properties[kCGImagePropertyPixelHeight] as? NSNumber)?.intValue, width > 0, height > 0 else { throw Failure(code: 1) }
    guard width <= 8192, height <= 8192, width * height <= 16_777_216 else { throw Failure(code: 3) }
    guard let type = CGImageSourceGetType(source) as String?, type == (work.format == 1 ? "public.png" : "public.jpeg") else { throw Failure(code: 2) }
    let rawOrientation = work.format == 2 ? ((properties[kCGImagePropertyOrientation] as? NSNumber)?.intValue ?? 1) : 1
    let orientation = (1...8).contains(rawOrientation) ? rawOrientation : 1
    let depth = (properties[kCGImagePropertyDepth] as? NSNumber)?.intValue ?? 16
    guard depth <= 16 else { throw Failure(code: 2) }
    let rawStride = (width * (depth > 8 ? 8 : 4) + 63) & ~63
    let outputWidth = orientation >= 5 ? height : width
    let outputHeight = orientation >= 5 ? width : height
    let outputStride = (outputWidth * 4 + 63) & ~63
    let rawBytes = rawStride * height
    return Plan(source: source, width: width, height: height, orientation: orientation,
      rawBytes: rawBytes, outputStride: outputStride,
      reservation: rawBytes + outputStride * outputHeight)
  }
  private func probed(_ work: Work, _ result: Result<Plan, Failure>) {
    guard let resource = active, resource.work === work else { return }
    guard !closed, !work.cancellation.cancelled else { finish(work, .failure(Failure(code: 6))); return }
    guard case .success(let plan) = result else {
      if case .failure(let error) = result { finish(work, .failure(error)) }; return
    }
    guard plan.reservation <= Self.decodedLimit - decodedBytes else { finish(work, .failure(Failure(code: 4))); return }
    resource.reserved = plan.reservation; decodedBytes += plan.reservation
    worker.async { [weak self] in
      let result: Result<CGImage, Failure>
      do { result = .success(try Self.decode(work, plan)) }
      catch let error as Failure { result = .failure(error) }
      catch { result = .failure(Failure(code: 6)) }
      DispatchQueue.main.async { [weak self] in self?.finish(work, result) }
    }
  }
  static func orientationTransform(_ orientation: Int, _ width: Int, _ height: Int) -> CGAffineTransform {
    let w = CGFloat(width), h = CGFloat(height)
    switch orientation {
    case 2: return CGAffineTransform(a: -1, b: 0, c: 0, d: 1, tx: w, ty: 0)
    case 3: return CGAffineTransform(a: -1, b: 0, c: 0, d: -1, tx: w, ty: h)
    case 4: return CGAffineTransform(a: 1, b: 0, c: 0, d: -1, tx: 0, ty: h)
    case 5: return CGAffineTransform(a: 0, b: -1, c: -1, d: 0, tx: h, ty: w)
    case 6: return CGAffineTransform(a: 0, b: -1, c: 1, d: 0, tx: 0, ty: w)
    case 7: return CGAffineTransform(a: 0, b: 1, c: 1, d: 0, tx: 0, ty: 0)
    case 8: return CGAffineTransform(a: 0, b: 1, c: -1, d: 0, tx: h, ty: 0)
    default: return .identity
    }
  }
  static func decode(_ work: Work, _ plan: Plan) throws -> CGImage {
    guard !work.cancellation.cancelled else { throw Failure(code: 6) }
    guard let image = CGImageSourceCreateImageAtIndex(plan.source, 0,
      [kCGImageSourceShouldCacheImmediately: true, kCGImageSourceShouldAllowFloat: false] as CFDictionary) else { throw Failure(code: 1) }
    guard image.width == plan.width, image.height == plan.height,
      image.bytesPerRow * image.height <= plan.rawBytes else { throw Failure(code: 3) }
    guard !work.cancellation.cancelled else { throw Failure(code: 6) }
    let width = plan.orientation >= 5 ? plan.height : plan.width
    let height = plan.orientation >= 5 ? plan.width : plan.height
    let outputBytes = plan.outputStride * height
    let bitmapInfo = CGImageAlphaInfo.premultipliedLast.rawValue | CGBitmapInfo.byteOrder32Big.rawValue
    guard let pixels = calloc(1, outputBytes) else { throw Failure(code: 4) }
    guard let color = CGColorSpace(name: CGColorSpace.sRGB), let context = CGContext(data: pixels, width: width, height: height,
      bitsPerComponent: 8, bytesPerRow: plan.outputStride, space: color, bitmapInfo: bitmapInfo) else {
      free(pixels); throw Failure(code: 4)
    }
    context.interpolationQuality = .none
    context.concatenate(orientationTransform(plan.orientation, plan.width, plan.height))
    context.draw(image, in: CGRect(x: 0, y: 0, width: plan.width, height: plan.height))
    context.flush()
    guard let provider = CGDataProvider(dataInfo: nil, data: pixels, size: outputBytes, releaseData: { _, data, _ in
      free(UnsafeMutableRawPointer(mutating: data))
    }) else { free(pixels); throw Failure(code: 4) }
    guard let result = CGImage(width: width, height: height, bitsPerComponent: 8, bitsPerPixel: 32,
      bytesPerRow: plan.outputStride, space: color, bitmapInfo: CGBitmapInfo(rawValue: bitmapInfo), provider: provider,
      decode: nil, shouldInterpolate: true, intent: .defaultIntent) else { throw Failure(code: 4) }
    return result
  }
  private func finish(_ work: Work, _ result: Result<CGImage, Failure>) {
    guard let resource = active, resource.work === work else { return }
    active = nil; resource.work = nil
    if closed || work.cancellation.cancelled { retire(resource) }
    else {
      switch result {
      case .failure(let failure):
        retire(resource); resource.state = 2; resource.error = failure.code
      case .success(let image):
        encodedBytes -= resource.encodedSize; resource.encodedSize = 0; resource.encoded = nil
        let actual = image.bytesPerRow * image.height
        decodedBytes -= resource.reserved - actual; resource.reserved = actual
        resource.image = image; resource.width = image.width; resource.height = image.height; resource.state = 1
      }
      notify(resource)
    }
    if !closed { onReady { [weak self] in self?.startNext() } }
  }
  func factory() -> EidosNativeRegistry.Factory {
    { [unowned self] _, properties, emit, invalidate in
      let binding = Binding(pool: self, emit: emit, invalidate: invalidate)
      binding.update(properties)
      return EidosNativeComponent(view: binding.view, update: binding.update,
        measure: { _ in binding.naturalSize }, dispose: binding.dispose)
    }
  }
  func close() {
    guard !closed else { return }; closed = true
    for id in Array(resources.keys) { release(id) }
    queued.removeAll(); held.removeAll(); host = nil
  }
  final class Binding {
    let pool: NativeImages
    let view = NativeImageView(frame: .zero)
    var emit: ((Data) -> Void)?, invalidate: (() -> Void)?
    var resource: Resource?
    var resourceID: UInt32 = 0, revision: UInt64 = 0
    var lastState: UInt32?
    var disposed = false
    init(pool: NativeImages, emit: @escaping (Data) -> Void, invalidate: @escaping () -> Void) {
      self.pool = pool; self.emit = emit; self.invalidate = invalidate
    }
    var naturalSize: CGSize {
      guard let resource, resource.state == 1 else { return .zero }
      return CGSize(width: resource.width, height: resource.height)
    }
    func update(_ bytes: Data) {
      var input = NativeControlReader(bytes)
      let id = input.u32(), revision = input.u64(), fit = input.u32(), flags = input.u32(), count = Int(input.u32())
      precondition(id != 0 && revision != 0 && fit <= 2 && flags <= 1 && count <= 4096 && (flags == 0 || count == 0), "Invalid image binding")
      let description = input.text(count); input.end()
      view.setFit(fit)
      #if os(macOS)
      let visible = flags == 0 && !view.buttonDecoration
      view.setAccessibilityElement(visible)
      view.cell?.setAccessibilityElement(visible)
      view.setAccessibilityLabel(visible ? description : nil)
      view.cell?.setAccessibilityLabel(visible ? description : nil)
      view.refusesFirstResponder = true
      #else
      view.isAccessibilityElement = flags == 0; view.accessibilityLabel = flags == 0 ? description : nil
      view.accessibilityTraits = .image
      #endif
      guard resourceID != id || self.revision != revision else { return }
      resource?.bindings.removeValue(forKey: ObjectIdentifier(self))
      resourceID = id; self.revision = revision; lastState = nil; clearImage()
      guard let next = pool.resources[id] else { preconditionFailure("Unknown image resource") }
      resource = next; next.bindings[ObjectIdentifier(self)] = self
      pool.onReady { [weak self] in
        guard let self, !self.disposed, self.resource === next, self.resourceID == id, self.revision == revision else { return }
        self.observe(next)
      }
    }
    func observe(_ resource: Resource) {
      guard !disposed, self.resource === resource, !resource.cancellation.cancelled, lastState != resource.state else { return }
      lastState = resource.state; view.setDecodedImage(resource.state == 1 ? resource.image : nil)
      var bytes = Data()
      func word(_ value: UInt32) { var value = value.littleEndian; bytes.append(withUnsafeBytes(of: &value) { Data($0) }) }
      word(resourceID); var captured = revision.littleEndian; bytes.append(withUnsafeBytes(of: &captured) { Data($0) })
      word(resource.state); word(UInt32(resource.width)); word(UInt32(resource.height)); word(resource.error)
      invalidate?(); emit?(bytes)
    }
    func clearImage() { view.setDecodedImage(nil) }
    func dispose() {
      disposed = true; resource?.bindings.removeValue(forKey: ObjectIdentifier(self)); resource = nil
      clearImage(); emit = nil; invalidate = nil
    }
  }
}

#if os(macOS)
final class NativeImageView: NativeSymbol {
  var buttonDecoration = false
  var fit: UInt32 = 0
  override init(frame: NSRect) { super.init(frame: frame); setAccessibilityRole(.image) }
  required init?(coder: NSCoder) { fatalError("init(coder:)") }
  func setFit(_ value: UInt32) { fit = value; needsDisplay = true }
  func setDecodedImage(_ value: CGImage?) {
    image = value.map { NSImage(cgImage: $0, size: NSSize(width: $0.width, height: $0.height)) }; needsDisplay = true
  }
  override func draw(_ dirtyRect: NSRect) {
    guard let image else { return }
    NSGraphicsContext.saveGraphicsState(); NSBezierPath(rect: bounds).addClip()
    let rect = Self.geometry(image.size, bounds, fit)
    image.draw(in: rect, from: .zero, operation: .sourceOver, fraction: 1, respectFlipped: true, hints: nil)
    NSGraphicsContext.restoreGraphicsState()
  }
  static func geometry(_ natural: CGSize, _ bounds: CGRect, _ fit: UInt32) -> CGRect {
    guard natural.width > 0, natural.height > 0, fit != 2 else { return bounds }
    let scale = fit == 0 ? min(bounds.width / natural.width, bounds.height / natural.height) : max(bounds.width / natural.width, bounds.height / natural.height)
    let size = CGSize(width: natural.width * scale, height: natural.height * scale)
    return CGRect(x: bounds.midX - size.width / 2, y: bounds.midY - size.height / 2, width: size.width, height: size.height)
  }
}
#else
final class NativeImageView: UIImageView {
  override init(frame: CGRect) { super.init(frame: frame); clipsToBounds = true; accessibilityTraits = .image }
  required init?(coder: NSCoder) { fatalError("init(coder:)") }
  func setFit(_ value: UInt32) { contentMode = value == 0 ? .scaleAspectFit : value == 1 ? .scaleAspectFill : .scaleToFill }
  func setDecodedImage(_ value: CGImage?) { image = value.map { UIImage(cgImage: $0, scale: 1, orientation: .up) } }
}
#endif
