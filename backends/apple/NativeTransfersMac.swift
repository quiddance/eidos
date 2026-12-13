#if os(macOS)
  import AppKit
  import Darwin
  import UniformTypeIdentifiers

  extension NativeTransfers {
    final class Binding: NSObject, NSDraggingSource, NSGestureRecognizerDelegate {
      weak var owner: NativeTransfers?
      weak var view: NSView?
      let id: UInt32
      var recognizer: NSPanGestureRecognizer?
      var snapshot: NativeTransferData?
      init(_ owner: NativeTransfers, _ id: UInt32, _ view: NSView) {
        self.owner = owner
        self.id = id
        self.view = view
        super.init()
        let pan = NSPanGestureRecognizer(target: self, action: #selector(start(_:)))
        pan.buttonMask = 1
        pan.delegate = self
        view.addGestureRecognizer(pan)
        recognizer = pan
      }
      func detach() {
        if let recognizer { view?.removeGestureRecognizer(recognizer) }
        recognizer = nil
        owner = nil
        view = nil
      }
      func gestureRecognizerShouldBegin(_ gestureRecognizer: NSGestureRecognizer) -> Bool {
        owner?.sources[id] != nil && owner?.eligible(id) == true
      }
      func gestureRecognizer(
        _ gestureRecognizer: NSGestureRecognizer,
        shouldRecognizeSimultaneouslyWith otherGestureRecognizer: NSGestureRecognizer
      ) -> Bool { true }
      @objc func start(_ recognizer: NSPanGestureRecognizer) {
        guard recognizer.state == .began, let owner, owner.eligible(id),
          let source = owner.sources[id], let view, let event = NSApp.currentEvent
        else { return }
        snapshot = source.data
        var items: [NSDraggingItem] = []
        if let text = source.data.text {
          items = [NSDraggingItem(pasteboardWriter: text as NSString)]
        } else {
          for file in source.data.files {
            let writer = Promise(source.data, file, owner.lifetime)
            let provider = NSFilePromiseProvider(fileType: UTType.data.identifier, delegate: writer)
            provider.userInfo = writer
            items.append(NSDraggingItem(pasteboardWriter: provider))
          }
        }
        for item in items {
          item.setDraggingFrame(
            NSRect(x: 0, y: 0, width: max(24, min(view.bounds.width, 160)), height: 32),
            contents: NSImage(size: NSSize(width: 32, height: 32)))
        }
        let session = view.beginDraggingSession(with: items, event: event, source: self)
        session.animatesToStartingPositionsOnCancelOrFail = true
      }
      func draggingSession(
        _ session: NSDraggingSession, sourceOperationMaskFor context: NSDraggingContext
      ) -> NSDragOperation { .copy }
      func draggingSession(
        _ session: NSDraggingSession, endedAt screenPoint: NSPoint, operation: NSDragOperation
      ) { snapshot = nil }
      func ignoreModifierKeys(for session: NSDraggingSession) -> Bool { true }
    }
    final class Promise: NSObject, NSFilePromiseProviderDelegate {
      let snapshot: NativeTransferData, file: NativeTransferFile, lifetime: NativeTransferLifetime
      let queue: OperationQueue
      init(
        _ snapshot: NativeTransferData, _ file: NativeTransferFile,
        _ lifetime: NativeTransferLifetime
      ) {
        self.snapshot = snapshot
        self.file = file
        self.lifetime = lifetime
        queue = OperationQueue()
        queue.maxConcurrentOperationCount = 1
        super.init()
      }
      func filePromiseProvider(
        _ filePromiseProvider: NSFilePromiseProvider, fileNameForType fileType: String
      ) -> String { file.name }
      func operationQueue(for filePromiseProvider: NSFilePromiseProvider) -> OperationQueue {
        queue
      }
      func filePromiseProvider(
        _ filePromiseProvider: NSFilePromiseProvider, writePromiseTo url: URL,
        completionHandler: @escaping (Error?) -> Void
      ) {
        guard lifetime.active else {
          completionHandler(CocoaError(.userCancelled))
          return
        }
        do {
          try file.bytes.write(to: url, options: .withoutOverwriting)
          completionHandler(nil)
        } catch { completionHandler(error) }
      }
    }
    func target(at point: NSPoint) -> Target? {
      guard let host, let hit = host.root.hitTest(point) else { return nil }
      var current: NSView? = hit
      while let view = current {
        if let pair = host.views.first(where: { $0.value === view }),
          let target = targets[pair.key], eligible(pair.key)
        {
          return target
        }
        if view === host.root { break }
        current = view.superview
      }
      return nil
    }
    func macTarget(_ info: NSDraggingInfo) -> Target? {
      guard let host, info.draggingSourceOperationMask.contains(.copy) else { return nil }
      // NSView.hitTest expects coordinates in the receiver's superview.
      let windowPoint = info.draggingLocation
      return target(at: host.root.superview?.convert(windowPoint, from: nil) ?? windowPoint)
    }
    func macOperation(_ info: NSDraggingInfo) -> NSDragOperation {
      guard let target = macTarget(info) else { return [] }
      let board = info.draggingPasteboard
      if target.kinds & 2 != 0
        && (board.canReadObject(forClasses: [NSURL.self], options: [.urlReadingFileURLsOnly: true])
          || board.canReadObject(forClasses: [NSFilePromiseReceiver.self], options: nil))
      {
        return .copy
      }
      if target.kinds & 1 != 0 && board.availableType(from: [.string]) != nil { return .copy }
      return []
    }
    func macDrop(_ info: NSDraggingInfo) -> Bool {
      guard let target = macTarget(info), macOperation(info) == .copy, let load = begin(target)
      else { return false }
      let board = info.draggingPasteboard
      if target.kinds & 2 != 0,
        let urls = board.readObjects(
          forClasses: [NSURL.self], options: [.urlReadingFileURLsOnly: true]) as? [URL],
        !urls.isEmpty
      {
        guard urls.count <= target.count else {
          finish(target, load, nil, 4)
          return true
        }
        readURLs(urls, target, load)
        return true
      }
      if target.kinds & 2 != 0,
        let promises = board.readObjects(forClasses: [NSFilePromiseReceiver.self], options: nil)
          as? [NSFilePromiseReceiver], !promises.isEmpty
      {
        guard promises.count <= target.count,
          promises.reduce(0, { $0 + $1.fileNames.count }) <= target.count
        else {
          finish(target, load, nil, 4)
          return true
        }
        receivePromises(promises, target, load)
        return true
      }
      guard target.kinds & 1 != 0, let text = board.string(forType: .string), !text.contains("\0"),
        text.utf8.prefix(min(target.maximum, NativeTransferData.textMaximum) + 1).count
          <= min(target.maximum, NativeTransferData.textMaximum)
      else {
        finish(target, load, nil, 4)
        return true
      }
      worker.addOperation { [weak self] in
        guard let self, load.active else { return }
        var packet = Self.packet(target, load, kind: 1, count: 1)
        Self.add(UInt32(text.utf8.count), to: &packet)
        packet.append(contentsOf: text.utf8)
        self.finish(target, load, packet, 0)
      }
      return true
    }
    func readURLs(_ urls: [URL], _ target: Target, _ load: Load, cleanup: URL? = nil) {
      worker.addOperation { [weak self] in
        defer { if let cleanup { try? FileManager.default.removeItem(at: cleanup) } }
        guard let self else { return }
        do {
          var packet = Self.packet(target, load, kind: 2, count: urls.count)
          var total = 0
          for url in urls {
            guard load.active, url.isFileURL,
              NativeTransferData.name(url.lastPathComponent, export: false)
            else { throw CocoaError(.fileReadInvalidFileName) }
            let granted = url.startAccessingSecurityScopedResource()
            defer { if granted { url.stopAccessingSecurityScopedResource() } }
            let descriptor = Darwin.open(url.path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK)
            var info = stat()
            guard descriptor >= 0, fstat(descriptor, &info) == 0, (info.st_mode & S_IFMT) == S_IFREG
            else {
              if descriptor >= 0 { Darwin.close(descriptor) }
              throw CocoaError(.fileReadUnsupportedScheme)
            }
            let handle = FileHandle(fileDescriptor: descriptor, closeOnDealloc: true)
            let offset = Self.fileHeader(url.lastPathComponent, to: &packet)
            let count = try Self.append(
              handle, maximum: target.maximum - total, load: load, to: &packet)
            total += count
            Self.fileLength(count, at: offset, in: &packet)
          }
          self.finish(target, load, packet, 0)
        } catch {
          self.finish(target, load, nil, (error as? CocoaError)?.code == .fileReadTooLarge ? 4 : 6)
        }
      }
    }
    private func receivePromises(
      _ promises: [NSFilePromiseReceiver], _ target: Target, _ load: Load
    ) {
      let directory = FileManager.default.temporaryDirectory.appendingPathComponent(
        "eidos-drop-" + UUID().uuidString, isDirectory: true)
      do {
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: false)
      } catch {
        finish(target, load, nil, 6)
        return
      }
      let collection = PromiseCollection(promises.reduce(0, { $0 + $1.fileNames.count }), directory)
      for promise in promises {
        promise.receivePromisedFiles(atDestination: directory, options: [:], operationQueue: worker)
        { [weak self] url, error in
          guard let self else {
            collection.cancel()
            return
          }
          if let result = collection.append(url, error: error) {
            if result.1 != nil || !load.active {
              try? FileManager.default.removeItem(at: directory)
              self.finish(target, load, nil, 6)
            } else {
              self.readURLs(result.0, target, load, cleanup: directory)
            }
          }
        }
      }
    }
    private final class PromiseCollection {
      let directory: URL
      var remaining: Int, urls: [URL] = [], error: Error?
      let lock = NSLock()
      init(_ remaining: Int, _ directory: URL) {
        self.remaining = remaining
        self.directory = directory
      }
      func append(_ url: URL, error: Error?) -> ([URL], Error?)? {
        lock.lock()
        defer { lock.unlock() }
        remaining -= 1
        urls.append(url)
        if let error { self.error = error }
        return remaining == 0 ? (urls, self.error) : nil
      }
      func cancel() { try? FileManager.default.removeItem(at: directory) }
    }
  }
#endif
