import EidosCanvas
import QuartzCore
import Testing

@MainActor
private var detached: [Int] = []

@Test @MainActor
func lifetimeAndScale() async throws {
    let parent = CALayer()
    var surface: CanvasSurface? = CanvasSurface(detach: { handle in
        MainActor.assumeIsolated { detached.append(Int(bitPattern: handle)) }
    })
    func prepare(_ value: Int) -> CanvasSurface.Frame? {
        surface?.prepare(in: parent, bounds: CGRect(x: 0, y: 0, width: 5000, height: 2500), scale: 2) {
            kind, display, _ in
            #expect(kind == 1)
            #expect(display == nil)
            return OpaquePointer(bitPattern: value)
        }
    }
    let frame = try #require(prepare(1))
    #expect(frame.width == 8192 && frame.height == 4096)
    #expect(prepare(2)?.renderer == frame.renderer)
    surface?.close()
    surface?.close()
    #expect(detached == [1])
    #expect(parent.sublayers?.isEmpty != false)
    _ = prepare(3)
    #expect(parent.sublayers?.count == 1)
    surface = nil
    for _ in 0..<10 where detached.count < 2 { await Task.yield() }
    #expect(detached == [1, 3])
    #expect(parent.sublayers?.isEmpty != false)
}

@Test @MainActor
func resizeAndChangeDisplayScale() throws {
    let parent = CALayer()
    let surface = CanvasSurface(detach: { _ in })
    var attachments = 0
    var target: CAMetalLayer?
    let cases: [(CGFloat, CGFloat, CGFloat, UInt16, UInt16, CGFloat)] = [
        (101.5, 50.25, 2, 203, 101, 2),
        (101.5, 50.25, 1.5, 152, 75, 1.5),
        (2048, 8192, 2, 2048, 8192, 1),
        (16384, 1001, 1, 8192, 501, 0.5),
        (0.25, 0.125, 1, 1, 1, 1),
    ]
    for index in 0..<250 {
        let (width, height, scale, pixelsX, pixelsY, factor) = cases[index % cases.count]
        let bounds = CGRect(x: CGFloat(index), y: -3, width: width, height: height)
        let result = surface.prepare(in: parent, bounds: bounds, scale: scale) { _, _, pointer in
            attachments += 1
            target = Unmanaged<CAMetalLayer>.fromOpaque(pointer).takeUnretainedValue()
            return OpaquePointer(bitPattern: 7)
        }
        let frame = try #require(result)
        #expect(frame.width == pixelsX && frame.height == pixelsY)
        #expect(frame.scale == factor)
        #expect(frame.renderer == OpaquePointer(bitPattern: 7))
        #expect(parent.sublayers?.count == 1)
        #expect(parent.sublayers?.first === target)
        #expect(target?.frame == bounds)
        #expect(target?.contentsScale == factor)
    }
    #expect(attachments == 1)
}

@Test @MainActor
func invalidGeometryPreservesLastFrame() throws {
    let parent = CALayer()
    let surface = CanvasSurface(detach: { _ in })
    let bounds = CGRect(x: 1, y: 2, width: 100, height: 60)
    var attachments = 0
    func prepare(_ rect: CGRect, _ scale: CGFloat) -> CanvasSurface.Frame? {
        surface.prepare(in: parent, bounds: rect, scale: scale) { _, _, _ in
            attachments += 1
            return OpaquePointer(bitPattern: 8)
        }
    }
    #expect(prepare(.zero, 1) == nil)
    #expect(attachments == 0)
    #expect(parent.sublayers?.isEmpty != false)
    let initial = try #require(prepare(bounds, 2))
    let layer = try #require(parent.sublayers?.first)
    for value in [CGFloat.zero, -1, .infinity, -.infinity, .nan] {
        #expect(prepare(bounds, value) == nil)
        #expect(prepare(CGRect(x: 0, y: 0, width: value, height: 5), 1) == nil)
        #expect(prepare(CGRect(x: 0, y: 0, width: 5, height: value), 1) == nil)
        if !value.isFinite {
            #expect(prepare(CGRect(x: value, y: 0, width: 5, height: 5), 1) == nil)
            #expect(prepare(CGRect(x: 0, y: value, width: 5, height: 5), 1) == nil)
        }
        #expect(layer.frame == bounds)
        #expect(layer.contentsScale == 2)
        #expect(layer.superlayer === parent)
    }
    #expect(prepare(bounds, 1)?.renderer == initial.renderer)
    #expect(attachments == 1)
}

@Test @MainActor
func retryFailedAttachmentAndReopen() throws {
    let parent = CALayer()
    let next = CALayer()
    let surface = CanvasSurface(detach: { _ in })
    func prepare(_ container: CALayer, _ value: Int) -> CanvasSurface.Frame? {
        surface.prepare(in: container, bounds: CGRect(x: 0, y: 0, width: 10, height: 20), scale: 1) {
            _, _, _ in OpaquePointer(bitPattern: value)
        }
    }
    #expect(prepare(parent, 0) == nil)
    #expect(parent.sublayers?.isEmpty != false)
    #expect(prepare(parent, 9)?.renderer == OpaquePointer(bitPattern: 9))
    let layer = try #require(parent.sublayers?.first)
    surface.close()
    surface.close()
    #expect(layer.superlayer == nil)
    #expect(prepare(next, 10)?.renderer == OpaquePointer(bitPattern: 10))
    #expect(next.sublayers?.count == 1)
    #expect(parent.sublayers?.isEmpty != false)
}
