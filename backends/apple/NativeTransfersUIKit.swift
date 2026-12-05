#if !os(macOS)
  import UIKit
  import UniformTypeIdentifiers
  import Darwin

  extension NativeTransfers {
    final class Binding: NSObject, UIDragInteractionDelegate, UIDropInteractionDelegate {
      weak var owner: NativeTransfers?
      weak var view: UIView?
      let id: UInt32
      var drag: UIDragInteraction?, drop: UIDropInteraction?
      init(_ owner: NativeTransfers, _ id: UInt32, _ view: UIView) {
        self.owner = owner
        self.id = id
        self.view = view
        super.init()
        let drag = UIDragInteraction(delegate: self)
        drag.isEnabled = true
        let drop = UIDropInteraction(delegate: self)
        view.addInteraction(drag)
        view.addInteraction(drop)
        self.drag = drag
        self.drop = drop
      }
      func detach() {
        if let drag { view?.removeInteraction(drag) }
        if let drop { view?.removeInteraction(drop) }
        drag = nil
        drop = nil
        owner = nil
        view = nil
      }
      func dragInteraction(
        _ interaction: UIDragInteraction, itemsForBeginning session: UIDragSession
      ) -> [UIDragItem] {
        guard let owner, owner.eligible(id), let source = owner.sources[id] else { return [] }
        if let text = source.data.text {
          let provider = NSItemProvider()
          let snapshot = source.data
          let lifetime = owner.lifetime
          provider.registerDataRepresentation(
            forTypeIdentifier: UTType.utf8PlainText.identifier, visibility: .all
          ) { completion in
            let progress = Progress(totalUnitCount: 1)
            guard let reader = snapshot.reservation.admit(reader: true) else {
              completion(nil, NativeTransferFailure.busy)
              return progress
            }
            DispatchQueue.global(qos: .userInitiated).async {
              defer { _ = reader }
              guard lifetime.active, !progress.isCancelled else {
                completion(nil, CocoaError(.userCancelled))
                return
              }
              completion(Data(text.utf8), nil)
              progress.completedUnitCount = 1
              _ = snapshot
            }
            return progress
          }
          return [UIDragItem(itemProvider: provider)]
        }
        return source.data.files.map { file in
          let content = ProviderFile(source.data, file, owner.lifetime)
          let provider = NSItemProvider()
          provider.suggestedName = file.name
          provider.registerFileRepresentation(
            forTypeIdentifier: UTType.data.identifier, fileOptions: [], visibility: .all
          ) { completion in content.provide(completion) }
          return UIDragItem(itemProvider: provider)
        }
      }
      func dragInteraction(
        _ interaction: UIDragInteraction, sessionAllowsMoveOperation session: UIDragSession
      ) -> Bool { false }
      func dragInteraction(
        _ interaction: UIDragInteraction,
        sessionIsRestrictedToDraggingApplication session: UIDragSession
      ) -> Bool { false }
      func dropInteraction(_ interaction: UIDropInteraction, canHandle session: UIDropSession)
        -> Bool
      {
        guard let owner, owner.eligible(id), let target = owner.targets[id], session.items.count > 0
        else { return false }
        return
          (target.kinds & 1 != 0 && session.items.count == 1
          && session.hasItemsConforming(toTypeIdentifiers: [
            UTType.utf8PlainText.identifier, UTType.plainText.identifier,
          ]))
          || (target.kinds & 2 != 0 && session.items.count <= target.count
            && session.hasItemsConforming(toTypeIdentifiers: [UTType.data.identifier]))
      }
      func dropInteraction(
        _ interaction: UIDropInteraction, sessionDidUpdate session: UIDropSession
      ) -> UIDropProposal {
        UIDropProposal(
          operation: dropInteraction(interaction, canHandle: session) ? .copy : .forbidden)
      }
      func dropInteraction(_ interaction: UIDropInteraction, performDrop session: UIDropSession) {
        guard dropInteraction(interaction, canHandle: session), let owner,
          let target = owner.targets[id], let load = owner.begin(target)
        else { return }
        let providers = session.items.map(\.itemProvider)
        let text =
          target.kinds & 1 != 0 && providers.count == 1
          && (providers[0].hasItemConformingToTypeIdentifier(UTType.utf8PlainText.identifier)
            || providers[0].hasItemConformingToTypeIdentifier(UTType.plainText.identifier))
        owner.readProviders(providers, target, load, text: text)
      }
    }
    final class ProviderFile {
      let snapshot: NativeTransferData, file: NativeTransferFile, lifetime: NativeTransferLifetime
      private let lock = NSLock()
      private var directory: URL?, representation: NativeTransferAdmission?
      init(
        _ snapshot: NativeTransferData, _ file: NativeTransferFile,
        _ lifetime: NativeTransferLifetime
      ) {
        self.snapshot = snapshot
        self.file = file
        self.lifetime = lifetime
      }
      deinit { if let directory { try? FileManager.default.removeItem(at: directory) } }
      private func representationURL() throws -> URL {
        lock.lock()
        defer { lock.unlock() }
        if let directory { return directory.appendingPathComponent(file.name) }
        guard let permit = snapshot.reservation.admit(reader: false) else {
          throw NativeTransferFailure.busy
        }
        let folder = FileManager.default.temporaryDirectory.appendingPathComponent(
          "eidos-drag-" + UUID().uuidString, isDirectory: true)
        do {
          try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: false)
          let url = folder.appendingPathComponent(file.name)
          try file.bytes.write(to: url, options: .withoutOverwriting)
          directory = folder
          representation = permit
          return url
        } catch {
          try? FileManager.default.removeItem(at: folder)
          throw error
        }
      }
      func provide(_ completion: @escaping (URL?, Bool, Error?) -> Void) -> Progress {
        let progress = Progress(totalUnitCount: 1)
        guard let reader = snapshot.reservation.admit(reader: true) else {
          completion(nil, false, NativeTransferFailure.busy)
          return progress
        }
        DispatchQueue.global(qos: .userInitiated).async { [self] in
          defer { _ = reader }
          guard lifetime.active, !progress.isCancelled else {
            completion(nil, false, CocoaError(.userCancelled))
            return
          }
          do {
            let url = try representationURL()
            guard lifetime.active, !progress.isCancelled else { throw CocoaError(.userCancelled) }
            completion(url, false, nil)
            progress.completedUnitCount = 1
          } catch { completion(nil, false, error) }
        }
        return progress
      }
    }

    func readProviders(_ providers: [NSItemProvider], _ target: Target, _ load: Load, text: Bool) {
      let collection = ProviderCollection(providers, target, load, text)
      readNext(collection)
    }
    private final class ProviderCollection {
      let providers: [NSItemProvider], target: Target, load: Load, text: Bool
      var packet: Data, total = 0, index = 0
      init(_ providers: [NSItemProvider], _ target: Target, _ load: Load, _ text: Bool) {
        self.providers = providers
        self.target = target
        self.load = load
        self.text = text
        packet = NativeTransfers.packet(
          target, load, kind: text ? 1 : 2, count: text ? 1 : providers.count)
      }
    }
    private func readNext(_ state: ProviderCollection) {
      guard state.load.active else { return }
      if state.index == state.providers.count {
        let packet = state.packet
        state.packet = Data()
        finish(state.target, state.load, packet, 0)
        return
      }
      let provider = state.providers[state.index]
      let type =
        state.text
        ? (provider.hasItemConformingToTypeIdentifier(UTType.utf8PlainText.identifier)
          ? UTType.utf8PlainText.identifier : UTType.plainText.identifier) : UTType.data.identifier
      let progress = provider.loadFileRepresentation(forTypeIdentifier: type) {
        [weak self] url, error in
        guard let self else { return }
        guard let url, error == nil, state.load.active else {
          self.finish(state.target, state.load, nil, 6)
          return
        }
        // The provider URL expires when this completion returns. Open the exact file now;
        // its descriptor and security scope remain owned by the bounded worker.
        let scoped = url.startAccessingSecurityScopedResource()
        let descriptor = Darwin.open(url.path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK)
        var info = stat()
        guard descriptor >= 0, fstat(descriptor, &info) == 0, (info.st_mode & S_IFMT) == S_IFREG
        else {
          if descriptor >= 0 { Darwin.close(descriptor) }
          if scoped { url.stopAccessingSecurityScopedResource() }
          self.finish(state.target, state.load, nil, 6)
          return
        }
        let handle = FileHandle(fileDescriptor: descriptor, closeOnDealloc: true)
        let name = provider.suggestedName ?? url.lastPathComponent
        self.worker.addOperation { [weak self] in
          defer { if scoped { url.stopAccessingSecurityScopedResource() } }
          guard let self else {
            try? handle.close()
            return
          }
          do {
            let limit =
              state.text
              ? min(state.target.maximum, NativeTransferData.textMaximum)
              : state.target.maximum - state.total
            guard info.st_size >= 0, UInt64(info.st_size) <= UInt64(limit) else {
              throw CocoaError(.fileReadTooLarge)
            }
            if !state.text && !NativeTransferData.name(name, export: false) {
              throw CocoaError(.fileReadInvalidFileName)
            }
            let offset: Int
            if state.text {
              offset = state.packet.count
              Self.add(UInt32(0), to: &state.packet)
            } else {
              offset = Self.fileHeader(name, to: &state.packet)
            }
            let contentStart = state.packet.count
            let count = try Self.append(handle, maximum: limit, load: state.load, to: &state.packet)
            if state.text {
              let valid = state.packet.withUnsafeBytes { raw -> Bool in
                let bytes = raw.bindMemory(to: UInt8.self)[contentStart..<contentStart + count]
                guard !bytes.contains(0) else { return false }
                return String(bytes: bytes, encoding: .utf8) != nil
              }
              guard valid else { throw CocoaError(.fileReadInapplicableStringEncoding) }
              var length = UInt32(count).littleEndian
              withUnsafeBytes(of: &length) {
                state.packet.replaceSubrange(offset..<offset + 4, with: $0)
              }
              let packet = state.packet
              state.packet = Data()
              self.finish(state.target, state.load, packet, 0)
            } else {
              state.total += count
              Self.fileLength(count, at: offset, in: &state.packet)
              state.index += 1
              self.readNext(state)
            }

          } catch {
            try? handle.close()
            self.finish(
              state.target, state.load, nil,
              (error as? CocoaError)?.code == .fileReadTooLarge ? 4 : 6)
          }
        }
      }
      state.load.retain(progress)
    }
  }
#endif
