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
