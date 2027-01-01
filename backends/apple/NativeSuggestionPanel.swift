#if os(macOS)
import AppKit

private final class SuggestionWindow: NSPanel {
  override var canBecomeKey: Bool { false }
  override var canBecomeMain: Bool { false }
}

private final class SuggestionTable: NSTableView {
  override var acceptsFirstResponder: Bool { false }
  override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }
  var revision = 0
  private var trackingRevision: Int?
  var currentClick: Bool { trackingRevision == revision }

  override func mouseDown(with event: NSEvent) {
    // Native tracking can run a nested event loop while results change.
    trackingRevision = revision
    defer { trackingRevision = nil }
    super.mouseDown(with: event)
  }
}

final class NativeSuggestionPanel: NSObject, NSTableViewDataSource, NSTableViewDelegate {
  private weak var field: NSSearchField?
  private var panel: SuggestionWindow?
  var isVisible: Bool { panel?.isVisible == true }
  var didHide: (() -> Void)?
  private let table = SuggestionTable()
  private var labels: [String] = []
  private var emptyLabel: String?
  private var choose: ((Int) -> Void)?

  override init() {
    super.init()
    table.headerView = nil
    table.rowHeight = 28
    table.intercellSpacing = .zero
    table.allowsEmptySelection = true
    table.focusRingType = .none
    table.columnAutoresizingStyle = .lastColumnOnlyAutoresizingStyle
    let column = NSTableColumn(identifier: .init("suggestion"))
    column.minWidth = 0
    column.resizingMask = .autoresizingMask
    table.addTableColumn(column)
    table.dataSource = self
    table.delegate = self
    table.target = self
    table.action = #selector(clicked)
  }

  func show(_ field: NSSearchField, labels: [String], emptyLabel: String?,
            selected: Int?, choose: @escaping (Int) -> Void) {
    guard let owner = field.window, owner.isVisible, field.isEnabled,
          !field.isHiddenOrHasHiddenAncestor, !labels.isEmpty || emptyLabel != nil else {
      hide()
      return
    }
    if self.field !== field || panel?.parent !== owner {
      hide()
      self.field = field
      let window = SuggestionWindow(contentRect: field.bounds, styleMask: [.borderless, .nonactivatingPanel],
                                    backing: .buffered, defer: true)
      window.isReleasedWhenClosed = false
      window.hasShadow = true
      let scroll = NSScrollView(frame: field.bounds)
      scroll.hasVerticalScroller = true
      scroll.autohidesScrollers = true
      table.frame = scroll.contentView.bounds
      table.autoresizingMask = [.width]
      scroll.documentView = table
      window.contentView = scroll
      panel = window
      let center = NotificationCenter.default
      for name in [NSWindow.didResizeNotification, NSWindow.didMoveNotification,
                   NSWindow.didChangeScreenNotification] {
        center.addObserver(self, selector: #selector(position), name: name, object: owner)
      }
      center.addObserver(self, selector: #selector(hide), name: NSWindow.willCloseNotification, object: owner)
      var ancestor: NSView? = field
      while let view = ancestor {
        for name in [NSView.frameDidChangeNotification, NSView.boundsDidChangeNotification] {
          center.addObserver(self, selector: #selector(position), name: name, object: view)
        }
        ancestor = view.superview
      }
    }
    self.choose = choose
    self.labels = labels
    self.emptyLabel = emptyLabel
    table.revision &+= 1
    table.setAccessibilityLabel(field.accessibilityLabel())
    table.reloadData()
    table.scrollToBeginningOfDocument(nil)
    position()
    guard let panel else { return }
    if panel.parent == nil {
      owner.addChildWindow(panel, ordered: .above)
      panel.orderFront(nil)
    }
    select(selected)
  }

  @objc private func position() {
    guard let panel, let field, let owner = field.window, owner.isVisible,
          !field.isHiddenOrHasHiddenAncestor, !field.visibleRect.isEmpty,
          let screen = owner.screen?.visibleFrame else {
      hide()
      return
    }
    let anchor = owner.convertToScreen(field.convert(field.bounds, to: nil))
    let width = min(anchor.width, screen.width)
    let desired = CGFloat(min(table.numberOfRows, 8)) * table.rowHeight
    let below = anchor.minY - screen.minY
    let above = screen.maxY - anchor.maxY
    let down = below >= desired || below >= above
    let height = min(desired, down ? below : above)
    guard height > 0, width > 0 else { hide(); return }
    let x = max(screen.minX, min(anchor.minX, screen.maxX - width))
    let origin = down ? anchor.minY - height : anchor.maxY
    let y = max(screen.minY, min(origin, screen.maxY - height))
    panel.appearance = field.effectiveAppearance
    panel.setFrame(NSRect(x: x, y: y, width: width, height: height), display: true)
    table.sizeLastColumnToFit()
  }

  func select(_ index: Int?) {
    guard let index, labels.indices.contains(index) else {
      table.deselectAll(nil)
      return
    }
    table.selectRowIndexes(IndexSet(integer: index), byExtendingSelection: false)
    table.scrollRowToVisible(index)
  }

  @objc func hide() {
    NotificationCenter.default.removeObserver(self)
    field = nil
    choose = nil
    table.revision &+= 1
    if let window = panel {
      panel = nil
      didHide?()
      window.parent?.removeChildWindow(window)
      window.orderOut(nil)
      table.removeFromSuperview()
    }
    labels = []
    emptyLabel = nil
    table.reloadData()
  }

  @objc private func clicked() {
    let row = table.clickedRow
    guard table.currentClick, labels.indices.contains(row), field?.isEnabled == true else { return }
    choose?(row)
  }

  func numberOfRows(in tableView: NSTableView) -> Int {
    labels.isEmpty && emptyLabel != nil ? 1 : labels.count
  }

  func tableView(_ tableView: NSTableView, shouldSelectRow row: Int) -> Bool {
    labels.indices.contains(row)
  }

  func tableView(_ tableView: NSTableView, viewFor tableColumn: NSTableColumn?, row: Int) -> NSView? {
    let enabled = labels.indices.contains(row)
    let text = enabled ? labels[row] : emptyLabel ?? ""
    let cell = NSTableCellView(frame: tableView.rect(ofRow: row))
    let label = NSTextField(labelWithString: text)
    label.lineBreakMode = .byTruncatingTail
    label.isEnabled = enabled
    label.frame = NSRect(x: 8, y: floor((cell.bounds.height - label.frame.height) / 2),
                         width: max(0, cell.bounds.width - 16), height: label.frame.height)
    label.autoresizingMask = [.width]
    cell.addSubview(label)
    cell.textField = label
    cell.setAccessibilityLabel(text)
    cell.setAccessibilityEnabled(enabled)
    return cell
  }
}
#endif
