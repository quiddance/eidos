#if !os(macOS)
  import UIKit

  // Uses real main-queue suspension so queued native scroll events reach Rust.
  @MainActor func virtualKeyboardCheck(_ host: EidosHost, _ list: NativeVirtualList) async {
    precondition(list.becomeFirstResponder(), "Virtual list cannot become first responder")
    if #available(iOS 17.0, *) {
      precondition(!list.allowsKeyboardScrolling, "Default physical keyboard scrolling is enabled")
    }
    func settle() async {
      var quiet = 0
      for _ in 0..<100 {
        try? await Task.sleep(nanoseconds: 10_000_000)
        host.layout()
        if host.pendingScroll.isEmpty && !host.scrollScheduled && !host.pumping {
          quiet += 1
          if quiet == 2 { return }
        } else {
          quiet = 0
        }
      }
      preconditionFailure("Native scroll queue did not drain")
    }
    let listID = host.kinds.first { $0.value == 7 }!.key
    func visibleRecords() -> Set<Int> {
      let viewport = list.convert(list.bounds, to: host.root)
      var records = Set<Int>()
      for (id, view) in host.views {
        guard let label = view as? UILabel, let text = label.text, text.hasPrefix("Row "),
          let number = Int(text.split(separator: ":")[0].dropFirst(4))
        else { continue }
        var rowID = id
        while let parent = host.parents[rowID], parent >= 0, parent != Int32(listID) {
          rowID = UInt32(parent)
        }
        guard host.parents[rowID] == Int32(listID), let nativeRow = host.views[rowID] else {
          continue
        }
        let row = nativeRow.convert(nativeRow.bounds, to: host.root)
        if row.maxY > viewport.minY + 0.1 && row.minY < viewport.maxY - 0.1 {
          records.insert(number)
        }
      }
      precondition(!records.isEmpty, "Native viewport has no rendered records")
      return records
    }
    let count = host.views.values.compactMap { $0 as? UITextField }.first {
      $0.accessibilityLabel == "Record count: 1000, 100000 or 1000000"
    }!
    count.text = "1000000"
    count.sendActions(for: .editingChanged)
    host.views.values.compactMap { $0 as? UIButton }.first {
      $0.title(for: .normal) == "Apply count"
    }!.sendActions(for: .touchUpInside)
    await settle()
    func key(_ input: String) {
      let command = list.keyCommands!.first { $0.input == input }!
      precondition(
        UIApplication.shared.sendAction(command.action!, to: nil, from: command, for: nil),
        "Native key command did not route through the first responder")
    }
    precondition(list.extent > 1_000_000, "Keyboard fixture needs the compressed scroll track")
    key(UIKeyCommand.inputHome)
    await settle()
    precondition(list.logicalOffset == 0 && visibleRecords().contains(0))
    key(UIKeyCommand.inputPageUp)
    precondition(list.logicalOffset == 0, "Page Up escaped the beginning")
    key(UIKeyCommand.inputDownArrow)
    precondition(
      abs(list.logicalOffset - 24) < 0.01, "Arrow key used the compressed physical scale")
    key(UIKeyCommand.inputUpArrow)
    precondition(list.logicalOffset == 0)
    let page = Double(list.bounds.height)
    key(UIKeyCommand.inputPageDown)
    precondition(
      abs(list.logicalOffset - page) < 0.01, "Page Down jumped more than one logical page")
    await settle()
    precondition(list.logicalOffset < page * 2, "Measured page scroll jumped across the dataset")
    precondition(
      visibleRecords().min()! > 0 && visibleRecords().max()! < 100,
      "Page command did not update the native rows")
    key(UIKeyCommand.inputHome)
    await settle()
    precondition(!list.accessibilityScroll(.up), "Accessibility scrolled above the first row")
    precondition(!list.accessibilityScroll(.left), "Vertical list accepted a horizontal AX page")
    precondition(list.accessibilityScroll(.down))
    precondition(
      abs(list.logicalOffset - page) < 0.01, "Accessibility used the physical scroll scale")
    await settle()
    precondition(
      visibleRecords().min()! > 0 && visibleRecords().max()! < 100,
      "AX page did not update native rows")
    key(UIKeyCommand.inputEnd)
    await settle()
    precondition(abs(list.logicalOffset - max(0, list.extent - page)) < 1)
    precondition(visibleRecords().contains(999999), "End did not render the final record")
    precondition(!list.accessibilityScroll(.down), "Accessibility scrolled past the last row")
    key(UIKeyCommand.inputDownArrow)
    precondition(abs(list.logicalOffset - max(0, list.extent - page)) < 1)
    key(UIKeyCommand.inputHome)
    await settle()
    precondition(visibleRecords().contains(0), "Home did not restore the first native record")
    let midpoint = max(0, list.contentSize.height - list.bounds.height) / 2
    list.setContentOffset(CGPoint(x: 0, y: midpoint), animated: false)
    await settle()
    precondition(
      visibleRecords().min()! > 100000 && visibleRecords().max()! < 900000,
      "Native scrollbar position did not reach the middle of the dataset")
    key(UIKeyCommand.inputHome)
    await settle()
    precondition(visibleRecords().contains(0))
    let command = list.keyCommands!.first { $0.input == UIKeyCommand.inputDownArrow }!
    let editor = UITextField(frame: CGRect(x: 0, y: 0, width: 160, height: 40))
    list.addSubview(editor)
    precondition(editor.becomeFirstResponder(), "Native child editor cannot receive input")
    precondition(list.keyCommands == nil, "Focused list intercepts a child editor's keys")
    precondition(
      !list.canPerformAction(command.action!, withSender: command),
      "Cached scroll command overrides editing")
    editor.insertText("editable")
    precondition(editor.text == "editable", "Native child editing failed")
    editor.resignFirstResponder()
    editor.removeFromSuperview()
    list.resignFirstResponder()
    precondition(
      list.keyCommands == nil || list.isFocused, "Unfocused list intercepts editing keys")
    print("PASS: UIKit responder keyboard and accessibility logical pages at one million records")
  }
#endif
