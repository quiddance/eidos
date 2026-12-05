import Foundation
#if os(macOS)
import AppKit
#else
import UIKit
#endif

#if !os(macOS)
@MainActor private enum PresentationAdmission { static var claimed=false }
@MainActor var presentationFinalCloseCheck:(()->Void)?
@MainActor func presentationCheckCandidate(_ host:EidosHost) async {
  func diagnostics(_ stage:String){
    let windows=UIApplication.shared.connectedScenes.compactMap{$0 as? UIWindowScene}.flatMap{scene in scene.windows.map{"session=\(scene.session.persistentIdentifier) state=\(scene.activationState.rawValue) key=\($0.isKeyWindow) hidden=\($0.isHidden) hasRoot=\($0.rootViewController != nil)"}}
    FileHandle.standardError.write(Data("PRESENTATION admission \(stage) candidate=\(host.root.window?.windowScene?.session.persistentIdentifier ?? "detached") key=\(host.root.window?.isKeyWindow == true) state=\(String(describing:host.root.window?.windowScene?.activationState.rawValue)) claimed=\(PresentationAdmission.claimed) windows=\(windows)\n".utf8))
  }
  diagnostics("candidate")
  let deadline=ProcessInfo.processInfo.systemUptime+3
  while !PresentationAdmission.claimed && ProcessInfo.processInfo.systemUptime<deadline {
    let selected=UIApplication.shared.connectedScenes.compactMap{$0 as? UIWindowScene}.filter{$0.activationState == .foregroundActive}.flatMap{$0.windows}.filter{$0.isKeyWindow && !$0.isHidden}.compactMap{($0.rootViewController as? ViewController)?.host}.first{!$0.closed && eidos_ui_window_token($0.app) == 0 && $0.root.window?.isKeyWindow == true}
    if let selected {
      PresentationAdmission.claimed=true;diagnostics("claimed attached root")
      FileHandle.standardError.write(Data("PRESENTATION selected session=\(selected.root.window?.windowScene?.session.persistentIdentifier ?? "detached")\n".utf8))
      do{try await presentationCheck(selected);exit(0)}catch{FileHandle.standardError.write(Data("PRESENTATION FAIL \(error)\n".utf8));exit(1)}
    }
    try? await Task.sleep(nanoseconds:80_000_000)
  }
  if PresentationAdmission.claimed{return}
  diagnostics("timeout");FileHandle.standardError.write(Data("PRESENTATION FAIL no active key owned scene admitted\n".utf8));exit(1)
}
#endif

@MainActor func presentationCheck(_ host:EidosHost) async throws {
  func settle() async throws {try await Task.sleep(nanoseconds:80_000_000)}
  func text(_ view:NativeView)->String{
    #if os(macOS)
    if let value=view as? NSTextField{return value.stringValue};if let value=view as? NSButton{return value.title}
    #else
    if let value=view as? UILabel{return value.text ?? ""};if let value=view as? UIButton{return value.title(for:.normal) ?? ""}
    #endif
    return ""
  }
  func has(_ host:EidosHost,_ label:String)->Bool{host.views.values.contains{text($0)==label}}
  func require(_ condition:Bool,_ label:String){FileHandle.standardError.write(Data("PRESENTATION \(condition ? "PASS":"FAIL") \(label)\n".utf8));precondition(condition,label)}
  func click(_ host:EidosHost,_ title:String){guard let view=host.views.values.first(where:{text($0)==title}) else{preconditionFailure("Missing \(title)")}
    #if os(macOS)
    (view as! NSButton).performClick(nil)
    #else
    (view as! UIButton).sendActions(for:.touchUpInside)
    #endif
  }
  func dialogBytes(_ fields:[String])->Data { var data=Data();var version=UInt32(1).littleEndian;withUnsafeBytes(of:&version){data.append(contentsOf:$0)};for field in fields{var count=UInt32(field.utf8.count).littleEndian;withUnsafeBytes(of:&count){data.append(contentsOf:$0)};data.append(contentsOf:field.utf8)};return data }
  require(NativeDialogs.Input.decode(dialogBytes(["Title","Line\n\t\u{2028}separator","OK",""]),confirm:false) != nil,"dialog message whitespace contract")
  require(NativeDialogs.Input.decode(dialogBytes(["Bad\nTitle","message","OK",""]),confirm:false) == nil,"single-line title validation")
  require(NativeDialogs.Input.decode(dialogBytes(["Title","message","OK",""]),confirm:true) == nil,"confirmation requires cancel label")
  func ownerReady()->Bool{
    #if os(macOS)
    return host.root.window?.isKeyWindow == true
    #else
    return host.root.window?.isKeyWindow == true && host.root.window?.windowScene?.activationState == .foregroundActive
    #endif
  }
  let deadline=ProcessInfo.processInfo.systemUptime+3
  while !ownerReady() && ProcessInfo.processInfo.systemUptime<deadline{try await settle()}
  require(ownerReady(),"owned window attached/key and active scene")
  let identifier=string(eidos_ui_identifier(host.app))
  if identifier.hasSuffix("dialoglab"){
    click(host,"Cancel queued dialog");try await settle()
    require(has(host,"Status: Queued dialog cancelled without callback"),"same-batch cancellation suppresses presentation and callback")
    click(host,"Show confirmation");try await settle()
    #if !os(macOS)
    var dialogResponder:UIResponder?=host.root;var dialogOwner:UIViewController?
    while let value=dialogResponder{if let controller=value as? UIViewController{dialogOwner=controller;break};dialogResponder=value.next}
    let alertDeadline=ProcessInfo.processInfo.systemUptime+3
    while !(dialogOwner?.presentedViewController is UIAlertController) && ProcessInfo.processInfo.systemUptime<alertDeadline{try await settle()}
    require(dialogOwner?.presentedViewController is UIAlertController,"actual UIAlertController ready before competing picker")
    #endif
    var pickerStatus: UInt32?
    let competing = FileDialogs(host: host) { _, status, _ in pickerStatus=status }
    var maximum=UInt32(1024).littleEndian
    let operand=withUnsafeBytes(of:&maximum){Data($0)}
    competing.start(999_991,7,operand)
    #if !os(macOS)
    let statuses=host.views.values.compactMap{view->String? in let value=text(view);return value.hasPrefix("Status:") ? value:nil}
    FileHandle.standardError.write(Data("PRESENTATION pickerStatus=\(String(describing:pickerStatus)) key=\(host.root.window?.isKeyWindow == true) scene=\(String(describing:host.root.window?.windowScene?.activationState.rawValue)) owner=\(String(describing:dialogOwner.map{type(of:$0)})) presented=\(String(describing:(dialogOwner?.presentedViewController).map{String(describing:type(of:$0))})) status=\(statuses)\n".utf8))
    #endif
    require(pickerStatus == 8,"file picker and dialog share actual owner lease")
    competing.close()
    #if os(macOS)
    func buttons(_ view:NSView)->[NSButton]{(view as? NSButton).map{[$0]} ?? view.subviews.flatMap(buttons)}
    func sheetButton(_ title:String) async throws -> (NSWindow,NSButton){
      let deadline=ProcessInfo.processInfo.systemUptime+3
      repeat {
        if let sheet=host.root.window?.attachedSheet,let content=sheet.contentView {
          let candidates=buttons(content)
          if let button=candidates.first(where:{$0.title == title}){
            for item in candidates where ["Cancel","Continue","OK"].contains(item.title){
              FileHandle.standardError.write(Data("PRESENTATION button title=\(item.title) key=\(String(reflecting:item.keyEquivalent)) default=\(sheet.defaultButtonCell === item.cell)\n".utf8))
            }
            return (sheet,button)
          }
        }
        try await settle()
      }while ProcessInfo.processInfo.systemUptime<deadline
      require(false,"native sheet button ready: "+title)
      throw NSError(domain:"PresentationCheck",code:1)
    }
    func completed(_ status:String) async throws {
      let deadline=ProcessInfo.processInfo.systemUptime+3
      while (!has(host,status) || host.root.window?.attachedSheet != nil) && ProcessInfo.processInfo.systemUptime<deadline{try await settle()}
      require(has(host,status),"native dismissal reaches Rust: "+status)
      require(host.root.window?.attachedSheet == nil,"native sheet retired after result")
    }
    let (sheet,cancel)=try await sheetButton("Cancel")
    require(sheet.defaultButtonCell === cancel.cell,"Cancel owns native default button")
    cancel.performClick(nil);try await completed("Status: Cancelled")
    click(host,"Show confirmation");try await settle()
    let (_,accept)=try await sheetButton("Continue")
    accept.performClick(nil);try await completed("Status: Confirmed")
    click(host,"Chain dialogs");try await settle()
    let (_,first)=try await sheetButton("OK");first.performClick(nil);try await settle()
    let (_,second)=try await sheetButton("Continue")
    require(host.root.window?.attachedSheet != nil,"callback can present successor after sheet dismissal")
    second.performClick(nil);try await completed("Status: Chain confirmed")
    #else
    var responder:UIResponder?=host.root;var owner:UIViewController?
    while let current=responder{if let value=current as? UIViewController{owner=value;break};responder=current.next}
    require(owner?.presentedViewController is UIAlertController,"real UIAlertController presented")
    func awaitController(_ label:String,_ condition:()->Bool) async throws{
      let deadline=ProcessInfo.processInfo.systemUptime+3
      while !condition() && ProcessInfo.processInfo.systemUptime<deadline{try await settle()}
      require(condition(),label)
    }
    #endif
    click(host,"Cancel pending request")
    #if !os(macOS)
    try await awaitController("previous alert dismissed before new request"){owner?.presentedViewController == nil}
    #else
    try await settle()
    #endif
    click(host,"Show alert")
    #if !os(macOS)
    try await awaitController("new alert fully presented before cancellation"){owner?.presentedViewController is UIAlertController && owner?.presentedViewController?.isBeingPresented == false}
    #else
    try await settle()
    #endif
    click(host,"Cancel pending request")
    #if !os(macOS)
    try await awaitController("cancel dismisses exact alert"){owner?.presentedViewController == nil}
    #else
    try await settle()
    #endif
    #if os(macOS)
    let cancelledDeadline=ProcessInfo.processInfo.systemUptime+3
    while host.root.window?.attachedSheet != nil && ProcessInfo.processInfo.systemUptime<cancelledDeadline{try await settle()}
    require(host.root.window?.attachedSheet == nil,"cancel dismisses exact sheet")
    #else
    require(owner?.presentedViewController == nil,"cancel dismisses exact alert")
    var fileCallbacks=0
    var lifecyclePicker:FileDialogs?=FileDialogs(host:host){_,_,_ in fileCallbacks += 1}
    lifecyclePicker!.start(999_992,7,operand)
    try await awaitController("owned file picker fully presented for cancellation lifetime"){owner?.presentedViewController is UIDocumentPickerViewController && owner?.presentedViewController?.isBeingPresented == false}
    lifecyclePicker!.close();lifecyclePicker=nil
    if let owner,owner.presentedViewController != nil{require(PresentationLease.acquire(owner) == nil,"file cancellation retains lease during native dismissal")}
    let deadline=ProcessInfo.processInfo.systemUptime+3
    while owner?.presentedViewController != nil && ProcessInfo.processInfo.systemUptime<deadline{try await settle()}
    require(owner?.presentedViewController == nil && fileCallbacks == 0,"file picker close retires without callback")
    if let owner{let lease=PresentationLease.acquire(owner);require(lease != nil,"file picker dismissal releases owner lease");lease?.release()}
    #endif
    click(host,"Show alert")
    #if !os(macOS)
    try await awaitController("final alert fully presented before host close"){owner?.presentedViewController is UIAlertController && owner?.presentedViewController?.isBeingPresented == false}
    #else
    try await settle()
    #endif
    host.close()
    #if !os(macOS)
    try await awaitController("host close dismisses exact owned alert"){owner?.presentedViewController == nil}
    #else
    try await settle()
    #endif
    require(host.closed,"close with active dialog retires host")
  }else if identifier.hasSuffix("menulab"){
    #if os(macOS)
    // A run-loop timer runs in AppKit's nested event-tracking loop; main-queue work may not.
    var selectionAttempted=false
    let selectionTimer=Timer(timeInterval:0.2,repeats:false){_ in
      let menu=Mirror(reflecting:host.menus).children.first(where:{$0.label=="popup"}).flatMap({Mirror(reflecting:$0.value).children.first?.value as? NSMenu})
      let anchor=host.views.values.first{text($0)=="Menu anchor"}
      FileHandle.standardError.write(Data("PRESENTATION menu tracking popup=\(menu != nil) active=\(NSApp.isActive) key=\(host.root.window?.isKeyWindow == true) anchorAttached=\(anchor?.window != nil) anchorHidden=\(anchor?.isHiddenOrHasHiddenAncestor ?? true)\n".utf8))
      guard let menu else{return}
      defer{menu.cancelTracking()}
      if let index=menu.items.firstIndex(where:{$0.title=="Count action"}){
        let item=menu.items[index]
        FileHandle.standardError.write(Data("PRESENTATION Count action enabled=\(item.isEnabled) target=\(item.target != nil) action=\(item.action.map{NSStringFromSelector($0)} ?? "nil")\n".utf8))
        selectionAttempted=true;menu.performActionForItem(at:index)
      }
    }
    RunLoop.main.add(selectionTimer,forMode:.common);RunLoop.main.add(selectionTimer,forMode:.eventTracking)
    defer{selectionTimer.invalidate()}
    click(host,"Show anchored menu")
    let actionDeadline=ProcessInfo.processInfo.systemUptime+3
    while !has(host,"Action count: 1") && ProcessInfo.processInfo.systemUptime<actionDeadline{try await settle()}
    require(selectionAttempted,"native menu selection timer reached owned action")
    require(has(host,"Action count: 1"),"native menu action reaches Rust")
    func barItem(_ path:[String])->NSMenuItem?{
      var menu=NSApp.mainMenu;var result:NSMenuItem?
      for title in path{result=menu?.items.first{$0.title == title};menu=result?.submenu}
      return result
    }
    let barDeadline=ProcessInfo.processInfo.systemUptime+3
    while barItem(["Actions","Options","Checked option"]) == nil && ProcessInfo.processInfo.systemUptime<barDeadline{try await settle()}
    require(barItem(["Actions","Options","Checked option"]) != nil,"native Actions menu installed")
    click(host,"Checked option")
    let checkedDeadline=ProcessInfo.processInfo.systemUptime+3
    while barItem(["Actions","Options","Checked option"])?.state != .on && ProcessInfo.processInfo.systemUptime<checkedDeadline{try await settle()}
    require(barItem(["Actions","Options","Checked option"])?.state == .on,"reactive checked state rebuilds native menu bar")
    require((host.views.values.first{text($0)=="Checked option"} as? NSButton)?.state == .on,"real Rust checked control remains on")
    click(host,"Show extra submenu")
    let extraDeadline=ProcessInfo.processInfo.systemUptime+3
    while barItem(["Actions","More actions","Count extra action"]) == nil && ProcessInfo.processInfo.systemUptime<extraDeadline{try await settle()}
    require(barItem(["Actions","More actions","Count extra action"]) != nil,"reactive submenu appears in native menu bar")
    #else
    func menuDiagnostics(_ stage:String){
      let fields=Mirror(reflecting:host.menus).children.filter{["serial","presentationSerials","showing","pendingShow","held","scheduled","dismissalBarrier"].contains($0.label ?? "")}.map{"\($0.label ?? "?")=\(String(describing:$0.value))"}.joined(separator:" ")
      let labels=host.views.values.map{text($0)}.filter{$0.hasPrefix("Menu") || $0.hasPrefix("Status:") || $0.hasPrefix("Action count:")}
      FileHandle.standardError.write(Data("PRESENTATION menu \(stage) key=\(host.root.window?.isKeyWindow == true) scene=\(String(describing:host.root.window?.windowScene?.activationState.rawValue)) applying=\(host.applying) pumping=\(host.pumping) \(fields) labels=\(labels)\n".utf8))
    }
    // Supplemental binary native-model check; subsequent nonempty presentation uses the real Rust button.
    let nativeModels=Mirror(reflecting:host.menus).children.first{$0.label == "models"}!.value as! [UInt32:NativeMenus.Model]
    guard let original=nativeModels.values.first(where:{$0.mode == 0}),let anchorEntry=host.views.first(where:{text($0.value)=="Menu anchor"}) else{preconditionFailure("Missing anchored native model")}
    func modelBytes(_ empty:Bool)->Data{
      var data=Data();func add<T:FixedWidthInteger>(_ value:T){var little=value.littleEndian;withUnsafeBytes(of:&little){data.append(contentsOf:$0)}}
      add(original.revision);add(UInt32(empty ? 0:original.entries.count))
      if !empty{for entry in original.entries{add(entry.kind);add(entry.action);add(entry.depth);add(entry.flags);add(UInt32(entry.label.utf8.count));data.append(contentsOf:entry.label.utf8)}}
      return data
    }
    func injectMenu(_ op:UInt32,_ parent:UInt32,_ data:Data){data.withUnsafeBytes{bytes in var command=EidosCommand();command.op=op;command.id=original.id;command.parent=Int32(parent);command.kind=0;command.index=1;command.text=EidosBytes(data:bytes.bindMemory(to:UInt8.self).baseAddress,len:bytes.count);host.menus.command(command)}}
    injectMenu(17,original.parent,modelBytes(true))
    var emptyShow=Data();for value in [original.revision,UInt64(1)]{var little=value.littleEndian;withUnsafeBytes(of:&little){emptyShow.append(contentsOf:$0)}}
    injectMenu(18,anchorEntry.key,emptyShow)
    func emptyWorkDrained()->Bool{let fields=Mirror(reflecting:host.menus).children;let count=fields.first{$0.label == "held"}.map{Mirror(reflecting:$0.value).children.count} ?? -1;return count == 0 && fields.first{$0.label == "scheduled"}?.value as? Bool == false}
    let emptyDeadline=ProcessInfo.processInfo.systemUptime+3
    while !emptyWorkDrained() && ProcessInfo.processInfo.systemUptime<emptyDeadline{try await settle()}
    require(emptyWorkDrained(),"empty native menu command completed")
    require(!anchorEntry.value.interactions.contains{$0 is UIEditMenuInteraction},"empty native menu creates no interaction")
    var emptyResponder:UIResponder?=host.root;var emptyOwner:UIViewController?
    while let value=emptyResponder{if let controller=value as? UIViewController{emptyOwner=controller;break};emptyResponder=value.next}
    guard let emptyOwner else{preconditionFailure("Missing empty-menu owner")}
    let emptyLease=PresentationLease.acquire(emptyOwner);require(emptyLease != nil,"empty native menu leaves owner lease free");emptyLease?.release()
    var emptySubmenu=Data()
    func appendEmpty<T:FixedWidthInteger>(_ value:T){var little=value.littleEndian;withUnsafeBytes(of:&little){emptySubmenu.append(contentsOf:$0)}}
    appendEmpty(original.revision);appendEmpty(UInt32(1))
    for value in [UInt32(2),0,0,1,5]{appendEmpty(value)};emptySubmenu.append(contentsOf:"Empty".utf8)
    injectMenu(17,original.parent,emptySubmenu);injectMenu(18,anchorEntry.key,emptyShow)
    let submenuDeadline=ProcessInfo.processInfo.systemUptime+3
    while !emptyWorkDrained() && ProcessInfo.processInfo.systemUptime<submenuDeadline{try await settle()}
    require(emptyWorkDrained() && !anchorEntry.value.interactions.contains{$0 is UIEditMenuInteraction},"empty submenu creates no native interaction")
    let submenuLease=PresentationLease.acquire(emptyOwner);require(submenuLease != nil,"empty submenu leaves owner lease free");submenuLease?.release()
    injectMenu(17,original.parent,modelBytes(false));try await settle()
    click(host,"Show anchored menu");click(host,"Show anchored menu")
    let queued=Mirror(reflecting:host.menus).children.first{$0.label == "presentationSerials"}!.value as! [UInt32:UInt64]
    let ticket=queued.max{$0.value < $1.value}!;require(ticket.value > 1,"newer native show is held")
    var stale=(ticket.value-1).littleEndian
    withUnsafeBytes(of:&stale){bytes in var command=EidosCommand();command.op=19;command.id=ticket.key;command.text=EidosBytes(data:bytes.bindMemory(to:UInt8.self).baseAddress,len:bytes.count);host.menus.command(command)}
    guard let anchor=host.views.values.first(where:{text($0)=="Menu anchor"}) else{preconditionFailure("Missing menu anchor")}
    let presentationDeadline=ProcessInfo.processInfo.systemUptime+3
    while !anchor.interactions.contains(where:{$0 is UIEditMenuInteraction}) && ProcessInfo.processInfo.systemUptime<presentationDeadline{try await settle()}
    menuDiagnostics("held-show readiness")
    require(anchor.interactions.contains{$0 is UIEditMenuInteraction},"held newer native show survives stale dismissal")
    click(host,"Show anchored menu");click(host,"Dismiss menu")
    let dismissalDeadline=ProcessInfo.processInfo.systemUptime+3
    while anchor.interactions.contains(where:{$0 is UIEditMenuInteraction}) && ProcessInfo.processInfo.systemUptime<dismissalDeadline{try await settle()}
    require(!anchor.interactions.contains{$0 is UIEditMenuInteraction},"replacement followed by dismissal retires earlier native menu")
    click(host,"Show anchored menu")
    func hasPresented()->Bool{guard let interaction=anchor.interactions.first(where:{$0 is UIEditMenuInteraction}) as? UIEditMenuInteraction,let delegate=interaction.delegate else{return false};return Mirror(reflecting:delegate).children.first(where:{$0.label=="presented"})?.value as? Bool == true}
    let willPresentDeadline=ProcessInfo.processInfo.systemUptime+3
    while !hasPresented() && ProcessInfo.processInfo.systemUptime<willPresentDeadline{try await settle()}
    menuDiagnostics("willPresent readiness")
    require(hasPresented(),"native willPresent delivered before close")
    guard let native=anchor.interactions.first(where:{$0 is UIEditMenuInteraction}) as? UIEditMenuInteraction else{preconditionFailure("Missing native presentation lifetime")}
    var responder:UIResponder?=host.root;var owner:UIViewController?
    while let value=responder{if let controller=value as? UIViewController{owner=controller;break};responder=value.next}
    guard let owner else{preconditionFailure("Missing native menu owner")}
    host.close()
    if anchor.interactions.contains(where:{$0 === native}){require(PresentationLease.acquire(owner) == nil,"close keeps owner lease until native dismissal completion")}
    let closeDeadline=ProcessInfo.processInfo.systemUptime+3
    while anchor.interactions.contains(where:{$0 === native}) && ProcessInfo.processInfo.systemUptime<closeDeadline{try await settle()}
    require(!anchor.interactions.contains(where:{$0 === native}),"exact native interaction retired after close")
    let released=PresentationLease.acquire(owner);require(released != nil,"native dismissal retires owner lease");released?.release()
    require(host.closed && !anchor.interactions.contains{$0 is UIEditMenuInteraction},"close retires exact interaction without host callback")
    #endif
  }else if identifier.hasSuffix("windowlab"){
    click(host,"Increment shared count");try await settle();require(has(host,"Shared count: 1"),"initial shared signal")
    #if os(macOS)
    let priorWindowCount=NSApp.windows.count;EidosWindowOwner.open(UInt64.max)
    require(NSApp.windows.count == priorWindowCount,"stale claim does not create phantom window")
    #endif
    click(host,"Open window")
    var child:EidosHost?
    for _ in 0..<30{try await settle()
      #if os(macOS)
      child=NSApp.windows.compactMap{($0 as? EidosChildWindow)?.host}.first
      #else
      child=UIApplication.shared.connectedScenes.compactMap{$0 as? UIWindowScene}.flatMap{$0.windows}.compactMap{($0.rootViewController as? ViewController)?.host}.first{$0 !== host && eidos_ui_window_token($0.app) != 0}
      if !UIApplication.shared.supportsMultipleScenes{break}
      #endif
      if child != nil{break}
    }
    #if !os(macOS)
    if !UIApplication.shared.supportsMultipleScenes{require(child == nil,"unsupported independent scenes create no overlay");FileHandle.standardError.write(Data("PASS: native presentation fixture (scene capability refusal)\n".utf8));return}
    #endif
    guard let child else{preconditionFailure("Independent native child did not attach")}
    for _ in 0..<30 { if has(host,"Children: [Open]") { break }; try await settle() }
    require(has(host,"Children: [Open]"),"retained child state observes native attachment")
    require(child.app != host.app && has(child,"Shared count: 1"),"independent root shares signal")
    click(child,"Increment shared count");try await settle();require(has(host,"Shared count: 2")&&has(child,"Shared count: 2"),"cross-window reactive fanout")
    func closeDiagnostics(_ stage:String){
      #if !os(macOS)
      let scenes=UIApplication.shared.connectedScenes.map{"\($0.session.persistentIdentifier):\($0.activationState.rawValue)"}.sorted()
      let openerLabels=host.views.values.compactMap{($0 as? UILabel)?.text}.sorted()
      let childLabels=child.views.values.compactMap{($0 as? UILabel)?.text}.sorted()
      FileHandle.standardError.write(Data("PRESENTATION window labels opener=\(openerLabels) child=\(childLabels)\n".utf8))
      FileHandle.standardError.write(Data("PRESENTATION scene \(stage) openerClosed=\(host.closed) childClosed=\(child.closed) openerSession=\(host.root.window?.windowScene?.session.persistentIdentifier ?? "detached") childSession=\(child.root.window?.windowScene?.session.persistentIdentifier ?? "detached") connected=\(scenes)\n".utf8))
      #endif
    }
    #if !os(macOS)
    let openerWindow=host.root.window
    let childWindow=child.root.window
    let backgroundDeadline=ProcessInfo.processInfo.systemUptime+5
    while openerWindow?.windowScene?.activationState != .background && ProcessInfo.processInfo.systemUptime<backgroundDeadline{try await settle()}
    closeDiagnostics("already-background close readiness")
    require(openerWindow?.windowScene?.activationState == .background,"opener already background before explicit close")
    #endif
    click(host,"Close this window")
    let openerDeadline=ProcessInfo.processInfo.systemUptime+5
    while !host.closed && ProcessInfo.processInfo.systemUptime<openerDeadline{
      if child.closed{require(false,"child remains alive throughout opener destruction")};try await settle()
    }
    closeDiagnostics("opener destruction")
    require(host.closed && !child.closed,"opener close preserves child")
    #if !os(macOS)
    require(openerWindow?.isHidden == true && openerWindow?.rootViewController == nil,"explicit close hides and detaches opener UI")
    #endif
    #if !os(macOS)
    presentationFinalCloseCheck = {
      guard child.closed else{return}
      require(host.closed,"opener remains closed at final child retirement")
      require(childWindow?.isHidden == true && childWindow?.rootViewController == nil,"final native callback confirms hidden detached child root")
      presentationFinalCloseCheck=nil
      FileHandle.standardError.write(Data("PASS: native presentation fixture\n".utf8));exit(0)
    }
    #endif
    click(child,"Close this window")
    let childDeadline=ProcessInfo.processInfo.systemUptime+5
    while !child.closed && ProcessInfo.processInfo.systemUptime<childDeadline{try await settle()}
    closeDiagnostics("child destruction")
    require(child.closed,"child close retires independent application root")
    #if !os(macOS)
    require(childWindow?.isHidden == true && childWindow?.rootViewController == nil,"explicit close hides and detaches child UI")
    #endif
  }
  FileHandle.standardError.write(Data("PASS: native presentation fixture\n".utf8))
}
