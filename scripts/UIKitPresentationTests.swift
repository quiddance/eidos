import XCTest

@MainActor final class PresentationUITests: XCTestCase {
  override func setUpWithError() throws { continueAfterFailure = false }
  override func tearDownWithError() throws {
    XCUIApplication(bundleIdentifier:"dev.eidos.dialoglab").terminate()
    XCUIApplication(bundleIdentifier:"dev.eidos.menulab").terminate()
  }
  func tap(_ app: XCUIApplication, _ label: String) {
    let button=app.buttons[label]
    if !button.isHittable,app.scrollViews.firstMatch.exists {
      for _ in 0..<4 { if button.isHittable { break }; app.scrollViews.firstMatch.swipeUp() }
    }
    XCTAssertTrue(button.isHittable,"Owned button is reachable: \(label)");button.tap()
  }
  func menuAction(_ app: XCUIApplication, _ label: String) -> XCUIElement {
    let button=app.buttons[label]
    if button.waitForExistence(timeout:1) { XCTAssertTrue(button.isHittable);return button }
    let item=app.menuItems[label];XCTAssertTrue(item.waitForExistence(timeout:3));XCTAssertTrue(item.isHittable);return item
  }
  func testNativeDialogs() throws {
    let app=XCUIApplication(bundleIdentifier:"dev.eidos.dialoglab");app.launch()
    XCTAssertTrue(app.buttons["Show confirmation"].waitForExistence(timeout:8))
    tap(app,"Show confirmation")
    let alert=app.alerts.firstMatch;XCTAssertTrue(alert.waitForExistence(timeout:3))
    alert.buttons["Cancel"].tap()
    XCTAssertTrue(app.staticTexts["Status: Cancelled"].waitForExistence(timeout:3))
    tap(app,"Show confirmation");XCTAssertTrue(alert.waitForExistence(timeout:3))
    alert.buttons["Continue"].tap()
    XCTAssertTrue(app.staticTexts["Status: Confirmed"].waitForExistence(timeout:3))
    tap(app,"Chain dialogs")
    let first=app.alerts["First dialog"];XCTAssertTrue(first.waitForExistence(timeout:3));first.buttons["OK"].tap()
    let second=app.alerts["Second dialog"];XCTAssertTrue(second.waitForExistence(timeout:3));second.buttons["Continue"].tap()
    XCTAssertTrue(app.staticTexts["Status: Chain confirmed"].waitForExistence(timeout:3))
    tap(app,"Cancel queued dialog")
    XCTAssertTrue(app.staticTexts["Status: Queued dialog cancelled without callback"].waitForExistence(timeout:3))
    XCTAssertFalse(app.alerts.firstMatch.exists)
  }
  func testNativeAnchoredMenu() throws {
    let app=XCUIApplication(bundleIdentifier:"dev.eidos.menulab");app.launch()
    XCTAssertTrue(app.buttons["Show anchored menu"].waitForExistence(timeout:8))
    tap(app,"Show anchored menu")
    // UIEditMenuInteraction exposes native menu actions through its accessibility tree.
    menuAction(app,"Count action").tap()
    XCTAssertTrue(app.staticTexts["Action count: 1"].waitForExistence(timeout:3))
    tap(app,"Show anchored menu")
    menuAction(app,"Options").tap()
    menuAction(app,"Checked option").tap()
    let checked=app.switches["Checked option"]
    let changed=XCTNSPredicateExpectation(predicate:NSPredicate(format:"value == %@", "1"),object:checked)
    XCTAssertEqual(XCTWaiter.wait(for:[changed],timeout:3),.completed,"Native action updates the real Rust checked signal")
    XCTAssertFalse(app.alerts.firstMatch.exists)
  }
}
