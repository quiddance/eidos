import XCTest

@MainActor final class InteractionsUITests: XCTestCase {
  override func setUpWithError() throws {
    continueAfterFailure = false
    print("EIDOS_XCTEST_BUILD \(eidosFixtureSourceDigest)")
  }
  override func tearDownWithError() throws {
    XCUIApplication(bundleIdentifier: "dev.eidos.interactionlab").terminate()
    XCUIApplication(bundleIdentifier: "dev.eidos.transferlab").terminate()
  }
  func viewport(_ app: XCUIApplication) -> CGRect {
    app.scrollViews.firstMatch.frame.intersection(app.windows.firstMatch.frame).insetBy(dx: 4, dy: 16)
  }
  func reveal(_ app: XCUIApplication, _ element: XCUIElement) {
    let scroll = app.scrollViews.firstMatch
    for _ in 0..<8 {
      let visible = viewport(app), frame = element.frame
      if visible.contains(frame) && element.isHittable { return }
      XCTAssertGreaterThan(visible.height, frame.height, "Canvas fits the owned scroll viewport")
      let upward = frame.maxY > visible.maxY
      let distance = min(visible.height * 0.45,
        (upward ? frame.maxY - visible.maxY : visible.minY - frame.minY) + 24)
      let x = scroll.frame.minX + 5
      let y = upward ? visible.maxY - 24 : visible.minY + 24
      // The gutter lies outside the exclusive canvas, so this scroll belongs to its parent.
      let origin = scroll.coordinate(withNormalizedOffset: .zero)
      let start = origin.withOffset(CGVector(dx: x - scroll.frame.minX, dy: y - scroll.frame.minY))
      let end = origin.withOffset(CGVector(dx: x - scroll.frame.minX,
        dy: y - scroll.frame.minY + (upward ? -distance : distance)))
      print("Reveal canvas=\(frame) viewport=\(visible) scrollDistance=\(distance)")
      start.press(forDuration: 0.05, thenDragTo: end)
    }
    XCTAssertTrue(viewport(app).contains(element.frame), "Full canvas lies inside the owned viewport")
    XCTAssertTrue(element.isHittable, "Owned canvas reachable")
  }
  func status(_ app: XCUIApplication, _ prefix: String) -> XCUIElement {
    app.staticTexts.matching(NSPredicate(format: "label BEGINSWITH %@", prefix)).firstMatch
  }
  func log(_ app: XCUIApplication, _ name: String) {
    print("Gesture step \(name): \(status(app, "Artwork:").label); \(status(app, "Last gesture:").label)")
  }
  func changed(_ app: XCUIApplication, _ element: XCUIElement, from old: String, step: String) {
    let predicate = NSPredicate { _, _ in element.exists && element.label != old }
    let result = XCTWaiter.wait(for: [XCTNSPredicateExpectation(predicate: predicate, object: nil)], timeout: 4)
    log(app, "\(step) after")
    XCTAssertEqual(result, .completed, "\(step) changes real Artwork state; before=\(old)")
  }
  func testRealMultiTouchTransforms() throws {
    let app = XCUIApplication(bundleIdentifier: "dev.eidos.interactionlab")
    app.launch()
    XCTAssertTrue(app.staticTexts["Interaction Lab"].waitForExistence(timeout: 8))
    let exclusive = app.switches["Exclusive manipulation on next mount"]
    if exclusive.exists && (exclusive.value as? String) == "0" { exclusive.tap() }
    app.buttons["Apply options and remount"].tap()
    let canvas = app.otherElements[
      "Contact canvas; use Zoom in and Zoom out for accessible scaling"]
    reveal(app, canvas)
    let artwork = status(app, "Artwork:")
    XCTAssertTrue(artwork.waitForExistence(timeout: 3), "Real reactive transform state is rendered")
    var previous = artwork.label
    log(app, "pinch before")
    canvas.pinch(withScale: 1.35, velocity: 0.8)
    changed(app, artwork, from: previous, step: "pinch")
    previous = artwork.label
    reveal(app, canvas)
    log(app, "rotation before")
    canvas.rotate(.pi / 5, withVelocity: 0.8)
    changed(app, artwork, from: previous, step: "rotation")
    previous = artwork.label
    reveal(app, canvas)
    let frame = canvas.frame
    let safe = frame.intersection(viewport(app)).insetBy(dx: 12, dy: 12)
    let start = CGPoint(x: frame.minX + frame.width * 0.35, y: frame.midY)
    let end = CGPoint(x: frame.minX + frame.width * 0.65, y: frame.midY)
    XCTAssertTrue(safe.contains(start) && safe.contains(end), "Pan endpoints are inside visible canvas: \(safe)")
    print("Pan frame=\(frame) viewport=\(viewport(app)) start=\(start) end=\(end)")
    log(app, "pan before")
    let origin = canvas.coordinate(withNormalizedOffset: .zero)
    origin.withOffset(CGVector(dx: start.x - frame.minX, dy: start.y - frame.minY)).press(
      forDuration: 0.05,
      thenDragTo: origin.withOffset(CGVector(dx: end.x - frame.minX, dy: end.y - frame.minY)))
    changed(app, artwork, from: previous, step: "pan")
    XCTAssertTrue(
      app.staticTexts["Active contacts: 0"].waitForExistence(timeout: 3),
      "Native multi-touch streams retire")
    reveal(app, canvas)
    log(app, "long press before")
    canvas.press(forDuration: 0.8)
    log(app, "long press after")
    XCTAssertTrue(
      app.staticTexts.matching(
        NSPredicate(
          format: "label BEGINSWITH %@ AND label CONTAINS %@", "Last gesture:", "LongPress")
      ).firstMatch.waitForExistence(timeout: 3), "Native hold crosses long-press threshold")
  }
  func revealTransferPair(_ app: XCUIApplication, _ source: XCUIElement, _ target: XCUIElement) {
    let scroll = app.scrollViews.firstMatch
    for _ in 0..<6 {
      let visible = viewport(app), pair = source.frame.union(target.frame)
      if visible.contains(pair) && source.isHittable && target.isHittable { return }
      XCTAssertLessThan(pair.height, visible.height, "Both owned transfer surfaces fit together")
      let upward = pair.maxY > visible.maxY
      let distance = min(visible.height * 0.45,
        (upward ? pair.maxY - visible.maxY : visible.minY - pair.minY) + 20)
      let y = upward ? visible.maxY - 24 : visible.minY + 24
      let origin = scroll.coordinate(withNormalizedOffset: .zero)
      origin.withOffset(CGVector(dx: 5, dy: y - scroll.frame.minY)).press(
        forDuration: 0.05,
        thenDragTo: origin.withOffset(CGVector(dx: 5,
          dy: y - scroll.frame.minY + (upward ? -distance : distance))))
    }
    XCTAssertTrue(viewport(app).contains(source.frame.union(target.frame)),
      "Both transfer surfaces are fully inside the owned scroll viewport")
    XCTAssertTrue(source.isHittable && target.isHittable)
  }
  func nativeTransfer(_ app: XCUIApplication, expected: String) {
    let source = app.descendants(matching: .any).matching(
      NSPredicate(format: "label == %@", "Drag this labeled surface")).firstMatch
    let target = app.descendants(matching: .any).matching(
      NSPredicate(format: "label == %@", "Drop text or files here")).firstMatch
    let sourceExists = source.waitForExistence(timeout: 3)
    let targetExists = target.waitForExistence(timeout: 3)
    if !sourceExists || !targetExists {
      print("Missing owned transfer surface: source=\(sourceExists) target=\(targetExists)\n\(app.debugDescription)")
    }
    XCTAssertTrue(sourceExists && targetExists, "Exact labeled native transfer surfaces exist")
    print("Owned transfer AX: source type=\(source.elementType.rawValue) frame=\(source.frame); target type=\(target.elementType.rawValue) frame=\(target.frame)")
    revealTransferPair(app, source, target)
    let sourcePoint = CGPoint(x: source.frame.midX, y: source.frame.midY)
    let targetPoint = CGPoint(x: target.frame.midX, y: target.frame.midY)
    XCTAssertTrue(viewport(app).contains(sourcePoint) && viewport(app).contains(targetPoint))
    print("Native transfer before: source=\(source.frame) target=\(target.frame); \(status(app, "Target availability:").label)")
    source.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.5)).press(
      forDuration: 0.8,
      thenDragTo: target.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.5)))
    let received = status(app, expected)
    let completed = app.staticTexts.matching(NSPredicate(
      format: "label BEGINSWITH %@ AND label CONTAINS %@", "Target availability:", "state: Complete")).firstMatch
    let delivered = received.waitForExistence(timeout: 4)
    print("Native transfer after: received=\(received.exists ? received.label : "missing"); \(status(app, "Target availability:").label)")
    XCTAssertTrue(delivered, "Native drop reaches the real Rust callback: \(expected)")
    XCTAssertTrue(completed.waitForExistence(timeout: 2), "Native drop completes the real target state")
  }
  func testNativeTextAndFileTransfers() throws {
    let app = XCUIApplication(bundleIdentifier: "dev.eidos.transferlab")
    app.launch()
    XCTAssertTrue(app.staticTexts["Transfer Lab"].waitForExistence(timeout: 8))
    XCTAssertTrue(status(app, "Source availability: Some(Ok").waitForExistence(timeout: 3))
    XCTAssertTrue(status(app, "Target availability: Some(Ok").waitForExistence(timeout: 3))
    nativeTransfer(app, expected: "Received \("A native copy transfer from Eidos".utf8.count) text bytes")
    let generated = app.buttons["Use generated file"]
    reveal(app, generated)
    generated.tap()
    nativeTransfer(app, expected: "Received files: eidos-note.txt")
  }

}
