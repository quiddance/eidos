import AppKit
import CoreMedia
import ScreenCaptureKit

@available(macOS 14.0, *)
final class WindowComposition: NSObject, SCStreamOutput, SCStreamDelegate, @unchecked Sendable {
    private let lock = NSLock()
    private let queue = DispatchQueue(label: "dev.eidos.window-composition")
    private var stream: SCStream?
    private var samples: [[String: Any]] = []
    private var markers: [[String: Any]] = []
    private var errors: [String] = []
    private var omitted = 0
    private var windowID: CGWindowID = 0

    @MainActor
    static func start(window: NSWindow) async throws -> WindowComposition {
        guard #available(macOS 14.4, *) else {
            throw NSError(domain: "EidosWindowComposition", code: 2,
                          userInfo: [NSLocalizedDescriptionKey: "Current-process capture requires macOS 14.4"])
        }
        let content = try await SCShareableContent.currentProcess
        guard let ownWindow = content.windows.first(where: {
            $0.windowID == CGWindowID(window.windowNumber)
                && $0.owningApplication?.processID == ProcessInfo.processInfo.processIdentifier
        }) else {
            throw NSError(domain: "EidosWindowComposition", code: 1,
                          userInfo: [NSLocalizedDescriptionKey: "Harness window unavailable in current-process capture content"])
        }
        let result = WindowComposition()
        result.windowID = ownWindow.windowID
        let configuration = SCStreamConfiguration()
        configuration.width = 64
        configuration.height = 64
        configuration.minimumFrameInterval = .zero
        configuration.queueDepth = 8
        configuration.capturesAudio = false
        configuration.showsCursor = false
        configuration.includeChildWindows = false
        let stream = SCStream(filter: SCContentFilter(desktopIndependentWindow: ownWindow),
                              configuration: configuration, delegate: result)
        try stream.addStreamOutput(result, type: .screen, sampleHandlerQueue: result.queue)
        result.stream = stream
        do { try await stream.startCapture() } catch {
            try? stream.removeStreamOutput(result, type: .screen)
            result.stream = nil
            throw error
        }
        result.mark("capture_started")
        return result
    }

    func mark(_ name: String) {
        let timestamp = mach_absolute_time()
        lock.lock()
        markers.append(["name": name, "mach_time": timestamp])
        lock.unlock()
    }

    func stream(_ stream: SCStream, didOutputSampleBuffer buffer: CMSampleBuffer,
                of type: SCStreamOutputType) {
        guard type == .screen, CMSampleBufferIsValid(buffer),
              let attachments = CMSampleBufferGetSampleAttachmentsArray(buffer, createIfNecessary: false)
                as? [[SCStreamFrameInfo: Any]], let info = attachments.first else { return }
        var sample: [String: Any] = ["received_mach_time": mach_absolute_time(),
                                    "status": (info[.status] as? NSNumber)?.intValue ?? -1]
        if let displayTime = info[.displayTime] as? NSNumber {
            sample["display_mach_time"] = displayTime.uint64Value
        }
        lock.lock()
        if samples.count < 100_000 { samples.append(sample) } else { omitted += 1 }
        lock.unlock()
    }

    func stream(_ stream: SCStream, didStopWithError error: Error) {
        record(error)
    }

    private func record(_ error: Error) {
        lock.lock()
        errors.append(String(describing: error))
        lock.unlock()
    }

    func stop() async -> [String: Any] {
        if let stream {
            do { try await stream.stopCapture() } catch { record(error) }
            do { try stream.removeStreamOutput(self, type: .screen) } catch { record(error) }
            self.stream = nil
        }
        await withCheckedContinuation { continuation in
            queue.async { continuation.resume() }
        }
        mark("capture_stopped")
        return snapshot()
    }

    private func snapshot() -> [String: Any] {
        var timebase = mach_timebase_info_data_t()
        mach_timebase_info(&timebase)
        lock.lock()
        defer { lock.unlock() }
        return ["scope": "ScreenCaptureKit current-process harness window only",
                "measurement": "WindowServer composition timestamps; not physical panel scanout",
                "window_id": windowID, "buffer_pixels": [64, 64],
                "minimum_frame_interval": "native refresh (.zero)",
                "images_stored": false, "audio_captured": false,
                "mach_timebase_numer": timebase.numer, "mach_timebase_denom": timebase.denom,
                "status_values": ["complete": 0, "idle": 1, "blank": 2, "suspended": 3,
                                  "started": 4, "stopped": 5],
                "samples": samples, "markers": markers,
                "omitted_metadata_samples": omitted, "errors": errors]
    }
}
