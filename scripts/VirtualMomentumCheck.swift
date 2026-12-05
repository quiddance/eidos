import AppKit

// Overriding scrollWheel opts the real adapter out of responsive scrolling.
private final class SynchronousScrollView: NSScrollView {
  override class var isCompatibleWithResponsiveScrolling: Bool { false }
}

func virtualMomentumCheck() {
  setbuf(stdout, nil)
  func require(_ condition: @autoclosure () -> Bool, _ message: String) {
    if !condition() {
      fputs("FAIL: " + message + "\n", stderr)
      exit(1)
    }
  }
  _ = NSApplication.shared
  let frame = NSRect(x: 0, y: 0, width: 400, height: 300)
  let list = NativeVirtualList(frame: frame)
  let native = SynchronousScrollView(frame: frame)
  native.documentView = FlippedView(frame: NSRect(x: 0, y: 0, width: 400, height: 100_000))
  let window = NSWindow(
    contentRect: NSRect(x: 0, y: 0, width: 800, height: 300),
    styleMask: .borderless, backing: .buffered, defer: false)
  window.contentView!.addSubview(list)
  native.frame.origin.x = 400
  window.contentView!.addSubview(native)
  native.hasVerticalScroller = true
  native.verticalScrollElasticity = .none
  var nativeSessions: [String] = []
  var virtualSessions: [String] = []
  let observations = [
    NSScrollView.willStartLiveScrollNotification,
    NSScrollView.didEndLiveScrollNotification,
  ].flatMap { name in
    [
      NotificationCenter.default.addObserver(forName: name, object: native, queue: .main) { _ in
        nativeSessions.append(name.rawValue)
      },
      NotificationCenter.default.addObserver(forName: name, object: list, queue: .main) { _ in
        virtualSessions.append(name.rawValue)
      },
    ]
  }
  defer { observations.forEach(NotificationCenter.default.removeObserver) }
  // The owned window stays hidden; events are never posted globally.
  func metrics(_ extent: Double, _ offset: Double) {
    list.setMetrics(
      EidosVirtual(extent: extent, offset: offset, viewport_height: 300, item_count: 1_000_000))
  }
  func wheel(_ delta: Int32, phase: Int64 = 0, momentum: Int64 = 0, precise: Bool = true) -> NSEvent
  {
    let event = CGEvent(
      scrollWheelEvent2Source: nil, units: precise ? .pixel : .line, wheelCount: 1,
      wheel1: delta, wheel2: 0, wheel3: 0)!
    event.timestamp = DispatchTime.now().uptimeNanoseconds
    event.setIntegerValueField(.scrollWheelEventScrollPhase, value: phase)
    event.setIntegerValueField(.scrollWheelEventMomentumPhase, value: momentum)
    let result = NSEvent(cgEvent: event)!
    require(result.timestamp > 0, "Synthetic wheel timestamp is zero")
    return result
  }
  func settle(_ duration: Double = 0.03) {
    RunLoop.main.run(until: Date().addingTimeInterval(duration))
  }
  var notifications = 0
  var lastReportedOffset = 0.0
  list.changed = { offset, _, _ in
    notifications += 1
    lastReportedOffset = offset
  }
  for extent in [100_000.0, 100_000_000.0] {
    metrics(extent, extent / 5)
    native.contentView.scroll(to: NSPoint(x: 0, y: 50_000))
    let sequence: [(Int32, Int64, Int64)] = [
      (0, 1, 0), (-24, 2, 0), (-18, 2, 0), (0, 4, 0),
      (0, 0, 1), (-12, 0, 2), (-8, 0, 2), (-3, 0, 2), (0, 0, 3),
    ]
    var nativeMovements: [Double] = []
    var virtualMovements: [Double] = []
    var momentumCallbacks = 0
    // Each scroll view gets its own complete gesture; AppKit tracks one momentum target.
    for scroll in [native as NSScrollView, list] {
      var activeExtent = extent
      for (delta, phase, momentum) in sequence {
        let old = scroll === list ? list.logicalOffset : Double(native.contentView.bounds.minY)
        let event = wheel(delta, phase: phase, momentum: momentum)
        require(phase != 2 || event.phase.contains(.changed), "CG changed phase did not decode")
        require(phase != 4 || event.phase.contains(.ended), "CG ended phase did not decode")
        require(
          momentum != 2 || event.momentumPhase.contains(.changed),
          "CG momentum changed did not decode")
        require(
          momentum != 3 || event.momentumPhase.contains(.ended), "CG momentum ended did not decode")
        let oldPhysical = scroll.contentView.bounds.minY
        let beforeCallbacks = notifications
        scroll.scrollWheel(with: event)
        settle()
        if scroll === list {
          let movement = list.logicalOffset - old
          virtualMovements.append(movement)
          if event.phase.contains(.changed) || event.momentumPhase.contains(.changed) {
            require(
              abs(movement - Double(list.physicalOffset - oldPhysical)) < 0.000001,
              "Native clip movement was scaled or counted twice in logical coordinates")
            require(
              abs(lastReportedOffset - list.logicalOffset) < 0.000001,
              "Viewport callback did not report the latest native movement")
            let range = activeExtent - Double(list.contentView.bounds.height)
            require(
              abs(list.verticalScroller!.doubleValue - list.logicalOffset / range) < 0.000001,
              "Live scrollbar thumb lost the logical range")
          }
          if event.momentumPhase.contains(.changed) {
            momentumCallbacks += notifications - beforeCallbacks
          }
          if momentum == 2 && delta == -12 {
            activeExtent += 200
            let anchored = list.logicalOffset + 100
            metrics(activeExtent, anchored)
            require(list.logicalOffset == anchored, "Mid-momentum height correction was lost")
          } else if momentum == 2 && delta == -8 {
            activeExtent -= 300
            let anchored = list.logicalOffset - 50
            metrics(activeExtent, anchored)
            require(list.logicalOffset == anchored, "Mid-momentum shrink correction was lost")
          } else {
            metrics(activeExtent, list.logicalOffset)
          }
        } else {
          nativeMovements.append(Double(native.contentView.bounds.minY) - old)
        }
      }
    }
    require(momentumCallbacks >= 3, "Momentum did not notify the reactive viewport")
    let settledOffset = list.logicalOffset
    settle(0.15)
    require(
      list.logicalOffset == settledOffset,
      "Asynchronous native scrolling changed the logical offset")
    metrics(extent, list.logicalOffset)
    require(nativeMovements.suffix(4).reduce(0, +) > 0, "Native fixture did not continue momentum")
    require(
      virtualMovements.suffix(4).reduce(0, +) > 0, "Momentum did not continue after gesture end")
    let range = extent - Double(list.contentView.bounds.height)
    let track = list.rows.bounds.height - list.contentView.bounds.height
    list.contentView.scroll(to: NSPoint(x: 0, y: track * 0.75))
    require(abs(list.logicalOffset - range * 0.75) < 1, "Thumb jump lost logical range")
    let offset = list.logicalOffset
    let before = notifications
    metrics(extent, offset)
    require(notifications == before, "Metrics fed back into scroll callback")
    metrics(extent + 200, offset + 100)
    require(list.logicalOffset == offset + 100, "Height/anchor correction was lost")
    for atEnd in [false, true] {
      metrics(extent, atEnd ? range - 10 : 10)
      let nativeRange = native.documentView!.bounds.height - native.contentView.bounds.height
      native.contentView.scroll(to: NSPoint(x: 0, y: atEnd ? nativeRange - 10 : 10))
      let delta: Int32 = atEnd ? -24 : 24
      for scroll in [native as NSScrollView, list] {
        scroll.scrollWheel(with: wheel(0, phase: 1))
        settle()
        scroll.scrollWheel(with: wheel(delta, phase: 2))
        settle()
        scroll.scrollWheel(with: wheel(0, phase: 4))
        scroll.scrollWheel(with: wheel(0, momentum: 1))
        scroll.scrollWheel(with: wheel(0, momentum: 3))
        settle(0.5)
      }
      require(
        abs(native.contentView.bounds.minY - (atEnd ? nativeRange : 0)) < 1,
        "Native fixture did not reach its edge")
      require(
        list.logicalOffset == (atEnd ? range : 0),
        "Compressed physical clipping prevented reaching the logical edge")
      metrics(extent, list.logicalOffset)
      metrics(extent, atEnd ? range - 10 : 10)
      list.scrollWheel(with: wheel(atEnd ? -1 : 1, precise: false))
      require(
        list.logicalOffset == (atEnd ? range : 0),
        "Discrete wheel lost its existing logical edge behavior")
      metrics(extent, list.logicalOffset)
    }
    print("PASS: native momentum, logical deltas, bounds and anchoring; extent \(extent)")
  }
  for endingPhase: Int64 in [4, 8] {
    metrics(100_000_000, 20_000_000)
    for scroll in [native as NSScrollView, list] {
      scroll.scrollWheel(with: wheel(0, phase: 1))
      settle()
      scroll.scrollWheel(with: wheel(-12, phase: 2))
      settle()
      scroll.scrollWheel(with: wheel(0, phase: endingPhase))
      settle(0.5)
    }
    let range = list.extent - Double(list.contentView.bounds.height)
    let track = list.rows.bounds.height - list.contentView.bounds.height
    list.contentView.scroll(to: NSPoint(x: 0, y: track * 0.25))
    require(
      abs(list.logicalOffset - range * 0.25) < 1,
      "Ended/cancelled phase \(endingPhase) thumb mismatch: logical \(list.logicalOffset), expected \(range * 0.25), physical \(list.physicalOffset), native sessions \(nativeSessions.count), virtual sessions \(virtualSessions.count)"
    )
  }
  metrics(100, 0)
  list.scrollWheel(with: wheel(-24))
  settle(0.15)
  require(
    list.logicalOffset == 0 && list.physicalOffset == 0,
    "Content-fitting list scrolled outside its range: logical \(list.logicalOffset), physical \(list.physicalOffset)"
  )
  require(!nativeSessions.isEmpty, "Fixture did not exercise native live scrolling")
  let endName = NSScrollView.didEndLiveScrollNotification.rawValue
  let startName = NSScrollView.willStartLiveScrollNotification.rawValue
  let completed = nativeSessions.filter { $0 == endName }.count
  require(
    completed > 0 && virtualSessions.filter { $0 == endName }.count == completed,
    "Virtual list bypassed AppKit live-scroll completion")
  require(
    virtualSessions.filter { $0 == startName }.count >= completed,
    "Virtual list bypassed AppKit live-scroll start")
  metrics(0, 0)
  metrics(10_000, 0)
  list.scrollWheel(with: wheel(0, phase: 1))
  settle()
  list.scrollWheel(with: wheel(-24, phase: 2))
  settle()
  list.scrollWheel(with: wheel(0, phase: 4))
  list.scrollWheel(with: wheel(0, momentum: 1))
  list.scrollWheel(with: wheel(0, momentum: 3))
  settle(0.15)
  require(list.logicalOffset > 0, "Empty-to-populated list did not resume native scrolling")
  print("PASS: native session completion, cancellation and empty-list growth")

}
