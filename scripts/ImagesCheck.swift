import Foundation
import CoreGraphics
import ImageIO
#if os(macOS)
import AppKit
#else
import UIKit
#endif

private func ownedImageBytes(width: Int = 32, height: Int = 16, orientation: Int = 1, jpeg: Bool = true) -> Data {
  var pixels = [UInt8](repeating: 255, count: width * height * 4)
  let colors: [[UInt8]] = [[240,20,20,255], [20,240,20,255], [20,20,240,255], [240,240,20,255]]
  for y in 0..<height { for x in 0..<width {
    let color = colors[(y >= height / 2 ? 2 : 0) + (x >= width / 2 ? 1 : 0)]
    for channel in 0..<4 { pixels[(y * width + x) * 4 + channel] = color[channel] }
  } }
  let data = Data(pixels)
  let provider = CGDataProvider(data: data as CFData)!
  let image = CGImage(width: width, height: height, bitsPerComponent: 8, bitsPerPixel: 32,
    bytesPerRow: width * 4, space: CGColorSpace(name: CGColorSpace.sRGB)!,
    bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.premultipliedLast.rawValue),
    provider: provider, decode: nil, shouldInterpolate: false, intent: .defaultIntent)!
  let output = NSMutableData()
  let destination = CGImageDestinationCreateWithData(output, (jpeg ? "public.jpeg" : "public.png") as CFString, 1, nil)!
  CGImageDestinationAddImage(destination, image, [kCGImagePropertyOrientation: orientation, kCGImageDestinationLossyCompressionQuality: 1] as CFDictionary)
  precondition(CGImageDestinationFinalize(destination)); return output as Data
}
private func cornerColors(_ image: CGImage) -> [Int] {
  let data = image.dataProvider!.data! as Data
  return [(image.width / 4, image.height / 4), (image.width * 3 / 4, image.height / 4),
          (image.width / 4, image.height * 3 / 4), (image.width * 3 / 4, image.height * 3 / 4)].map { x, y in
    let i = y * image.bytesPerRow + x * 4
    let r = data[i], g = data[i + 1], b = data[i + 2]
    if r > 150 && g > 150 { return 3 }; if r > g && r > b { return 0 }; if g > b { return 1 }; return 2
  }
}
#if os(macOS)
@MainActor private func imagePresentationCheck() {
  let space = CGColorSpace(name: CGColorSpace.sRGB)!
  let info = CGBitmapInfo.byteOrder32Big.rawValue | CGImageAlphaInfo.premultipliedLast.rawValue
  let source = CGContext(data: nil, width: 100, height: 50, bitsPerComponent: 8,
    bytesPerRow: 400, space: space, bitmapInfo: info)!
  source.setFillColor(CGColor(colorSpace: space, components: [1, 0, 0, 1])!); source.fill(CGRect(x: 0, y: 0, width: 25, height: 50))
  source.setFillColor(CGColor(colorSpace: space, components: [0, 1, 0, 1])!); source.fill(CGRect(x: 25, y: 0, width: 50, height: 50))
  source.setFillColor(CGColor(colorSpace: space, components: [0, 0, 1, 1])!); source.fill(CGRect(x: 75, y: 0, width: 25, height: 50))
  source.flush()
  let sharedImage = source.makeImage()!
  let sourcePixels = sharedImage.dataProvider!.data! as Data
  FileHandle.standardError.write(Data("AppKit presentation raw source=\(sharedImage.width)x\(sharedImage.height) row=\(sharedImage.bytesPerRow) bits=\(sharedImage.bitsPerComponent)/\(sharedImage.bitsPerPixel) alpha=\(sharedImage.alphaInfo.rawValue) space=\(String(describing: sharedImage.colorSpace?.name)) order=\(sharedImage.bitmapInfo.rawValue)\n".utf8))
  typealias RGBA = (r: Double, g: Double, b: Double, a: Double)
  func sample(_ pixels: Data, row: Int, x: Int, y: Int) -> RGBA {
    let offset = row * y + x * 4
    return (Double(pixels[offset]) / 255, Double(pixels[offset + 1]) / 255,
      Double(pixels[offset + 2]) / 255, Double(pixels[offset + 3]) / 255)
  }
  func red(_ c: RGBA) -> Bool { c.a > 0.95 && c.r > 0.9 && c.g < 0.1 && c.b < 0.1 }
  func green(_ c: RGBA) -> Bool { c.a > 0.95 && c.g > 0.9 && c.r < 0.1 && c.b < 0.1 }
  func blue(_ c: RGBA) -> Bool { c.a > 0.95 && c.b > 0.9 && c.r < 0.1 && c.g < 0.1 }
  func check(_ value: Bool, _ message: String, _ pixels: Data, row: Int = 400, height: Int = 100) {
    guard !value else { return }
    var detail = "FAIL AppKit raw presentation: \(message), 100x\(height), row=\(row), RGBA8 premultipliedLast byteOrder32Big sRGB\n"
    for point in [(10,10),(50,10),(90,10),(10,height / 2),(50,height / 2),(90,height / 2),(50,height - 10),(90,height - 10)] {
      detail += "  \(point): rgba=\(sample(pixels, row: row, x: point.0, y: point.1))\n"
    }
    FileHandle.standardError.write(Data(detail.utf8)); preconditionFailure(message)
  }
  check(red(sample(sourcePixels, row: sharedImage.bytesPerRow, x: 10, y: 25))
    && green(sample(sourcePixels, row: sharedImage.bytesPerRow, x: 50, y: 25))
    && blue(sample(sourcePixels, row: sharedImage.bytesPerRow, x: 90, y: 25)),
    "Source raw primaries", sourcePixels, row: sharedImage.bytesPerRow, height: 50)
  let view = NativeImageView(frame: CGRect(x: 0, y: 0, width: 100, height: 100))
  view.setDecodedImage(sharedImage)
  func rendered(_ fit: UInt32) -> Data {
    view.setFit(fit)
    let context = CGContext(data: nil, width: 100, height: 100, bitsPerComponent: 8,
      bytesPerRow: 400, space: space, bitmapInfo: info)!
    context.clear(view.bounds)
    FileHandle.standardError.write(Data("AppKit presentation fit=\(fit) before production draw; owned RGBA8 sRGB context\n".utf8))
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = NSGraphicsContext(cgContext: context, flipped: false)
    view.draw(view.bounds)
    context.flush()
    NSGraphicsContext.restoreGraphicsState()
    FileHandle.standardError.write(Data("AppKit presentation fit=\(fit) after production draw\n".utf8))
    return Data(bytes: context.data!, count: context.bytesPerRow * context.height)
  }
  let contain = rendered(0)
  check(sample(contain, row: 400, x: 50, y: 10).a < 0.05 && sample(contain, row: 400, x: 50, y: 90).a < 0.05,
    "Contain letterbox pixels", contain)
  check(red(sample(contain, row: 400, x: 10, y: 50)) && green(sample(contain, row: 400, x: 50, y: 50)) && blue(sample(contain, row: 400, x: 90, y: 50)), "Contain image colors", contain)
  let cover = rendered(1)
  check(green(sample(cover, row: 400, x: 10, y: 10)) && green(sample(cover, row: 400, x: 90, y: 90)), "Cover must crop both outer stripes", cover)
  let stretch = rendered(2)
  check(red(sample(stretch, row: 400, x: 10, y: 10)) && green(sample(stretch, row: 400, x: 50, y: 50)) && blue(sample(stretch, row: 400, x: 90, y: 90)), "Stretch fills bounds without cropping", stretch)
  view.setDecodedImage(nil)
  print("PASS: AppKit image view offscreen contain letterbox, cover crop and stretch pixels")
}
#endif

@MainActor func imagesCheck(_ host: EidosHost) async throws {
  func require(_ value: @autoclosure () -> Bool, line: UInt = #line) {
    if !value() { FileHandle.standardError.write(Data("FAIL ImagesCheck.swift:\(line)\n".utf8)); preconditionFailure("Image contract") }
  }
  func settle(_ condition: () -> Bool) async throws {
    for _ in 0..<200 { if condition() { return }; try await Task.sleep(nanoseconds: 10_000_000) }
    require(condition())
  }
  func label(_ view: NativeView) -> String {
    #if os(macOS)
    if let value = view as? NSTextField { return value.stringValue }
    if let value = view as? NSButton { return value.title }
    #else
    if let value = view as? UILabel { return value.text ?? "" }
    if let value = view as? UIButton { return value.title(for: .normal) ?? "" }
    if let value = view as? NativeToggle { return value.label.text ?? "" }
    #endif
    return ""
  }
  func click(_ text: String) {
    let view = host.views.values.first { label($0) == text }!
    #if os(macOS)
    (view as! NSButton).performClick(nil)
    #else
    if let toggle = view as? NativeToggle { toggle.control.isOn.toggle(); toggle.control.sendActions(for: .valueChanged) }
    else { (view as! UIButton).sendActions(for: .touchUpInside) }
    #endif
  }
  func ready() -> Bool { host.views.values.filter { label($0) == "Ready: 96 × 64 pixels" }.count == 2 }
  #if os(macOS)
  imagePresentationCheck()
  #endif
  try await settle(ready)
  require(host.images.resources.count == 1)
  let shared = host.images.resources.values.first!, pixels = shared.image!
  require(shared.bindings.count == 2 && shared.width == 96 && shared.height == 64)
  let views = host.components.values.compactMap { $0.view as? NativeImageView }
  require(views.count == 2)
  #if os(macOS)
  require(views.allSatisfy { $0.isAccessibilityElement() && $0.accessibilityRole() == .image })
  require(NativeImageView.geometry(CGSize(width: 100, height: 50), CGRect(x: 0, y: 0, width: 100, height: 100), 0).height == 50)
  require(NativeImageView.geometry(CGSize(width: 100, height: 50), CGRect(x: 0, y: 0, width: 100, height: 100), 1).width == 200)
  #else
  require(views.allSatisfy { $0.isAccessibilityElement && $0.accessibilityTraits.contains(.image) })
  #endif
  click("Cover"); click("Stretch"); require(shared.image === pixels && shared.bindings.count == 2)
  click("Decorative images")
  #if os(macOS)
  require(views.allSatisfy { !$0.isAccessibilityElement() })
  #else
  require(views.allSatisfy { !$0.isAccessibilityElement })
  #endif
  // Source replacement and unmount happen before newly queued decoding may start.
  click("Use JPEG"); click("Use PNG"); click("Mount images")
  require(host.images.resources.isEmpty)
  click("Mount images"); try await settle(ready)
  click("Use corrupt PNG")
  try await settle { host.views.values.filter { label($0).hasPrefix("Failed:") }.count == 2 }
  require(host.images.resources.values.first?.error == 1)
  let expected = [[0,1,2,3],[1,0,3,2],[3,2,1,0],[2,3,0,1],[0,2,1,3],[2,0,3,1],[3,1,2,0],[1,3,0,2]]
  for orientation in 1...8 {
    let resource = NativeImages.Resource(UInt32(orientation), 2)
    resource.encoded = ownedImageBytes(orientation: orientation)
    let work = NativeImages.Work(resource), plan = try NativeImages.probe(NativeImages.Work(resource))
    let image = try NativeImages.decode(work, plan)
    require(image.width == (orientation >= 5 ? 16 : 32) && image.height == (orientation >= 5 ? 32 : 16))
    require(cornerColors(image) == expected[orientation - 1])
  }
  let oversize = NativeImages.Resource(1, 1); oversize.encoded = ownedImageBytes(width: 8193, height: 1, jpeg: false)
  do { _ = try NativeImages.probe(NativeImages.Work(oversize)); require(false) }
  catch let failure as NativeImages.Failure { require(failure.code == 3) }
  let pool = NativeImages(host: host)
  func register(_ id: UInt32, _ bytes: Data, format: UInt32 = 1) {
    bytes.withUnsafeBytes { raw in
      var command = EidosCommand(); command.op = 11; command.id = id; command.kind = format; command.index = 1
      command.text = EidosBytes(data: raw.bindMemory(to: UInt8.self).baseAddress, len: raw.count); pool.command(command)
    }
  }
  let png = ownedImageBytes(jpeg: false)
  for id in 1...65 { register(UInt32(id), png) }
  require(pool.accepted == 64 && pool.resources[65]?.error == 4 && pool.decodedBytes == 0)
  for id in 1...65 { pool.release(UInt32(id)) }
  require(pool.accepted == 0 && pool.encodedBytes == 0)
  register(100, png); pool.release(100)
  require(pool.resources.isEmpty && pool.encodedBytes == 0)
  register(101, ownedImageBytes(width: 1024, height: 1024, jpeg: false))
  var closedWhileActive = false
  pool.onReady { closedWhileActive = pool.resources[101]?.work != nil; pool.close() }
  try await settle { pool.closed && pool.encodedBytes == 0 && pool.decodedBytes == 0 }
  require(closedWhileActive && pool.resources.isEmpty && pool.closed)
  require(host.close() == nil)
  print("PASS: native image shared resources, Rust callbacks, replacement/unmount, JPEG EXIF1–8, metadata limits, pool pressure and active close")
}
