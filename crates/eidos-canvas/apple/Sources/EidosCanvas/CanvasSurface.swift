import QuartzCore

/// One presentation target per view. The layer stays alive until its renderer detaches.
@MainActor
public final class CanvasSurface {
    private let layer = CAMetalLayer()
    private let detach: @convention(c) (OpaquePointer?) -> Void
    private var handle: OpaquePointer?

    public init(detach: @escaping @convention(c) (OpaquePointer?) -> Void) {
        self.detach = detach
    }

    public struct Frame {
        public let renderer: OpaquePointer
        public let width: UInt16
        public let height: UInt16
        public let scale: CGFloat
    }

    public func prepare(
        in parent: CALayer, bounds: CGRect, scale: CGFloat,
        attach: (UInt32, UnsafeMutableRawPointer?, UnsafeMutableRawPointer) -> OpaquePointer?
    ) -> Frame? {
        guard bounds.origin.x.isFinite, bounds.origin.y.isFinite,
            bounds.size.width.isFinite, bounds.size.height.isFinite,
            bounds.size.width > 0, bounds.size.height > 0,
            scale.isFinite, scale > 0 else { return nil }
        let longest = max(bounds.width, bounds.height)
        let factor = min(scale, 8192 / longest)
        let width = max(1, (bounds.width * factor).rounded())
        let height = max(1, (bounds.height * factor).rounded())
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        defer { CATransaction.commit() }
        if layer.superlayer !== parent { parent.insertSublayer(layer, at: 0) }
        layer.frame = bounds
        layer.contentsScale = factor
        if handle == nil { handle = attach(1, nil, Unmanaged.passUnretained(layer).toOpaque()) }
        guard let handle else {
            layer.removeFromSuperlayer()
            return nil
        }
        return Frame(renderer: handle, width: UInt16(width), height: UInt16(height), scale: factor)
    }

    public func close() {
        if let handle { detach(handle) }
        handle = nil
        layer.removeFromSuperlayer()
    }

    isolated deinit { close() }
}
