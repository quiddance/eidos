import Foundation
#if os(macOS)
  import AppKit
#else
  import UIKit
#endif

@MainActor func checkOverlays(_ host: EidosHost) async {
  var failures = [UInt]()
  func check(_ t: Bool, _ l: UInt = #line) { if !t { failures.append(l) } }
  func press(_ button: BarButton) {
    #if os(macOS)
      _ = button.sendAction(button.action, to: button.target)
    #else
      button.sendActions(for: .touchUpInside)
    #endif
  }
  func button(_ title: String) -> NativeButton {
    host.views.values.compactMap { $0 as? NativeButton }.first {
      #if os(macOS)
        return $0.title == title
      #else
        return $0.currentTitle == title
      #endif
    }!
  }
  func pause(_ milliseconds: UInt64 = 360) async {
    try? await Task.sleep(nanoseconds: milliseconds * 1_000_000)
  }
  await pause()
  let open = button("Open")
  let count = host.views.count
  #if os(macOS)
    check(open.gestureRecognizers.contains { ($0 as? NSClickGestureRecognizer)?.buttonMask == 2 })
  #else
    check(open.interactions.contains { $0 is UIContextMenuInteraction })
    check(button("Actions").showsMenuAsPrimaryAction && button("Actions").menu != nil)
  #endif
  press(open)
  await pause()
  check(host.overlays.hasModal && !open.isEnabled)
  let done = button("Done")
  check(done.isEnabled)
  #if os(macOS)
    check(done.window?.sheetParent === host.root.window)
    check(done.window?.contentView?.bounds.width ?? 0 > 100)
  #else
    let presenter = host.root.window?.rootViewController
    check(presenter?.presentedViewController?.isModalInPresentation == true)
    check(presenter?.presentedViewController?.view.isDescendant(of: host.root) == false)
    check(presenter?.presentedViewController.map { done.isDescendant(of: $0.view) } == true)
  #endif
  press(done)
  await pause()
  check(!host.overlays.hasModal && open.isEnabled && host.views.count == count)
  for title in ["Preview", "Edit"] {
    press(button(title))
    await pause()
    check(host.overlays.hasModal && !open.isEnabled)
    #if !os(macOS)
      check(presenter?.presentedViewController != nil)
      check(presenter?.presentedViewController?.preferredContentSize.width ?? 0 > 100)
    #endif
    if title == "Preview" {
      #if os(macOS)
        let content = host.views.values.first { ($0 as? NSTextField)?.stringValue == "Preview content" }
        check(content?.window != nil && content?.window !== host.root.window)
        check(host.overlays.escape())
      #else
        let presented = presenter?.presentedViewController
        check(presented?.modalPresentationStyle == .popover)
        if presenter?.traitCollection.horizontalSizeClass == .regular {
          check(presented?.popoverPresentationController?.sourceView === button("Preview"))
        }
        check(presented?.accessibilityPerformEscape() == true)
      #endif
    } else {
      #if os(macOS)
        check((host.root.window?.attachedSheet?.firstResponder as? NSText)?.isFieldEditor == true)
      #else
        check(presenter?.presentedViewController?.sheetPresentationController != nil)
        check(host.views.values.contains { $0 is UITextField && $0.isFirstResponder })
      #endif
      check(host.overlays.escape())
    }
    await pause()
    check(!host.overlays.hasModal && open.isEnabled && host.views.count == count)
  }
  // An embedded host must keep presentations inside its own root.
  host.managesWindows = false
  press(button("Preview"))
  await pause()
  let panel = host.views[0]!.subviews.last!
  check(panel.bounds.width > 100 && panel.bounds.height > 40)
  let shield = host.views[0]!.subviews.dropLast().last!
  #if os(macOS)
    let event = NSEvent.mouseEvent(with: .leftMouseDown, location: .zero, modifierFlags: [],
      timestamp: 0, windowNumber: host.root.window!.windowNumber, context: nil,
      eventNumber: 0, clickCount: 1, pressure: 1)!
    shield.mouseDown(with: event)
  #else
    (shield as? UIControl)?.sendActions(for: .touchUpInside)
  #endif
  await pause()
  check(!host.overlays.hasModal && open.isEnabled && host.views.count == count)
  host.managesWindows = true
  press(button("Save"))
  await pause()
  check(!host.overlays.hasModal && open.isEnabled && host.views.count > count)
  await pause(650)
  check(host.views.count == count)
  let result = failures.isEmpty ? "PASS: native overlays" : "FAIL: \(failures)"
  #if os(macOS)
    print(result)
  #else
    let status = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
    try! result.write(
      to: status.appendingPathComponent("result"), atomically: true, encoding: .utf8)
  #endif
  exit(failures.isEmpty ? 0 : 1)
}
