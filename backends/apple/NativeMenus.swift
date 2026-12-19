import Foundation
#if os(macOS)
import AppKit
#else
import UIKit
#endif

final class NativeMenus: NSObject {
  struct Entry { let kind, action, depth, flags: UInt32; let label: String }
  final class Model {
    let id, parent, mode: UInt32; let revision: UInt64; let entries: [Entry]
    var actionSerial: UInt64 = 0
    init(_ id: UInt32, _ parent: UInt32, _ mode: UInt32, _ revision: UInt64, _ entries: [Entry]) {
      self.id=id; self.parent=parent; self.mode=mode; self.revision=revision; self.entries=entries
    }
  }
  static func word(_ bytes: Data, _ offset: Int, _ count: Int = 4) -> UInt64 {
    precondition(offset >= 0 && offset + count <= bytes.count, "Truncated menu operand")
    return bytes[offset..<(offset+count)].enumerated().reduce(UInt64(0)) { $0 | UInt64($1.element) << ($1.offset*8) }
  }
  static func decode(_ id: UInt32, _ parent: UInt32, _ mode: UInt32, _ bytes: Data) -> Model {
    precondition(id != 0 && mode <= 1 && bytes.count >= 12 && bytes.count <= 65_536)
    let revision=word(bytes,0,8), count=Int(word(bytes,8)); precondition(revision != 0 && count <= 256)
    var offset=12, entries:[Entry]=[], actions=Set<UInt32>(), depth:UInt32=0, previous:UInt32=2
    for index in 0..<count {
      precondition(offset+20 <= bytes.count)
      let kind=UInt32(word(bytes,offset)), action=UInt32(word(bytes,offset+4)), next=UInt32(word(bytes,offset+8)), flags=UInt32(word(bytes,offset+12)), size=Int(word(bytes,offset+16)); offset += 20
      precondition(kind <= 2 && next <= 8 && (index != 0 || next == 0) && next <= depth+1 && (next != depth+1 || previous == 2) && size <= 256 && offset+size <= bytes.count)
      if kind == 0 { precondition((1...256).contains(action) && actions.insert(action).inserted && flags & ~7 == 0 && (flags & 4 == 0 || flags & 2 != 0)) }
      else { precondition(action == 0 && flags == (kind == 2 ? 1 : 0)) }
      precondition((kind == 1) == (size == 0) && (mode != 1 || next != 0 || kind == 2))
      guard let label=String(data:bytes.subdata(in:offset..<(offset+size)),encoding:.utf8) else { preconditionFailure("Invalid menu UTF-8") }
      precondition(!label.unicodeScalars.contains { $0.value < 32 || (127...159).contains($0.value) || $0.value == 0x2028 || $0.value == 0x2029 })
      entries.append(Entry(kind:kind,action:action,depth:next,flags:flags,label:label));offset += size;depth=next;previous=kind
    }
    precondition(offset == bytes.count);return Model(id,parent,mode,revision,entries)
  }
  private weak var host:EidosHost?
  private var models:[UInt32:Model]=[:]
  private var held:[String:()->Void]=[:]
  private var order:[String]=[]
  private var scheduled=false
  private var queuedActions=0
  private var presentationSerials:[UInt32:UInt64]=[:]
  private var pendingShow:(Model,UInt32,UInt64)?
  private var showing:Model?
  private var dismissalBarrier:UInt64 = 0
  private weak var anchor:NativeView?
  private var serial:UInt64=0
  private var selected:UInt32=0
  private var barID:UInt32?
  private var lease:PresentationLease?
  #if os(macOS)
  private var popup:NSMenu?
  private var installedBar:NSMenu?
  private static var baselineBar:NSMenu?
  private static weak var barOwner:NativeMenus?
  private var targets:[Target]=[]
  private var barTargets:[Target]=[]
  private final class Target:NSObject {
    let invoke:()->Void
    init(_ invoke:@escaping()->Void){self.invoke=invoke}
    @objc func eidosMenuSelected(_ sender:Any?){invoke()}
  }
  #else
  private final class InteractionLifetime: NSObject, UIEditMenuInteractionDelegate {
    private static var retiring: [ObjectIdentifier: InteractionLifetime] = [:]
    weak var owner: NativeMenus?
    var interaction: UIEditMenuInteraction?
    let lease: PresentationLease
    var presented = false
    init(_ owner: NativeMenus, _ lease: PresentationLease) { self.owner=owner;self.lease=lease }
    func retire() {
      owner=nil
      if presented {
        Self.retiring[ObjectIdentifier(self)]=self
        interaction?.dismissMenu()
      } else {
        interaction?.dismissMenu(); complete()
      }
    }
    private func complete() {
      if let owner,let model=owner.showing { owner.finishPresentation(model,owner.serial) }
      if let interaction { interaction.view?.removeInteraction(interaction) }
      interaction=nil;owner=nil;lease.release();Self.retiring.removeValue(forKey:ObjectIdentifier(self))
    }
    func editMenuInteraction(_ interaction:UIEditMenuInteraction,menuFor configuration:UIEditMenuConfiguration,suggestedActions:[UIMenuElement])->UIMenu? { owner?.nativeMenu }
    func editMenuInteraction(_ interaction:UIEditMenuInteraction,willPresentMenuFor configuration:UIEditMenuConfiguration,animator:UIEditMenuInteractionAnimating) {
      presented=true
      if let owner,let model=owner.showing { owner.event(model,owner.serial,0,1) }
    }
    func editMenuInteraction(_ interaction:UIEditMenuInteraction,willDismissMenuFor configuration:UIEditMenuConfiguration,animator:UIEditMenuInteractionAnimating) {
      animator.addCompletion { [self] in complete() }
    }
  }
  private var interactionLifetime: InteractionLifetime?
  private var interaction:UIEditMenuInteraction?
  private var nativeMenu:UIMenu?
  // UIKit requests a primary or contextual menu before Rust's show batch
  // arrives. Keep its completion scoped to that exact interaction.
  private final class Request {
    let id: UInt32
    weak var interaction: UIContextMenuInteraction?
    var completion: (([UIMenuElement]) -> Void)?
    init(_ id: UInt32, _ interaction: UIContextMenuInteraction?, _ completion: @escaping ([UIMenuElement]) -> Void) {
      self.id = id
      self.interaction = interaction
      self.completion = completion
    }
    func resolve(_ entries: [UIMenuElement]) {
      let work = completion
      completion = nil
      work?(entries)
    }
  }
  private var request: Request?
  private var contexts: [UInt32: UIContextMenuInteraction] = [:]

  func bindPrimary(_ button: NativeButton, _ id: UInt32) {
    button.removeTarget(host, action: #selector(EidosHost.changed(_:)), for: .touchUpInside)
    button.menu = deferredMenu(id, context: false)
    button.showsMenuAsPrimaryAction = true
    button.menuEnded = { [weak self] animator in self?.endRequest(id, animator) }
  }

  func bindContext(_ view: UIView, _ id: UInt32) {
    guard contexts[id] == nil else { return }
    let interaction = UIContextMenuInteraction(delegate: self)
    contexts[id] = interaction
    view.isUserInteractionEnabled = true
    view.addInteraction(interaction)
  }

  private func deferredMenu(_ id: UInt32, context: Bool) -> UIMenu {
    let deferred = UIDeferredMenuElement.uncached { [weak self] completion in
      guard let self, let host = self.host, !host.closed, let view = host.views[id],
        !host.overlays.blocks(id), self.request == nil else { completion([]); return }
      let interaction = context ? self.contexts[id] : (view as? UIButton)?.contextMenuInteraction
      let pending = Request(id, interaction, completion)
      self.request = pending
      host.check(eidos_ui_event(host.app, id, context ? 6 : 0, EidosBytes(), 0))
      host.flush()
      // A disabled action or a removed model can produce no show command.
      DispatchQueue.main.asyncAfter(deadline: .now() + 3) { [weak self, weak pending] in
        guard let pending, self?.request === pending, pending.completion != nil else { return }
        self?.request = nil
        pending.resolve([])
      }
    }
    return UIMenu(children: [deferred])
  }

  private func endRequest(_ id: UInt32, _ animator: UIContextMenuInteractionAnimating?) {
    guard let pending = request, pending.id == id else { return }
    let finish = { [weak self] in
      guard let self, self.request === pending else { return }
      self.request = nil
      pending.resolve([])
      if let model = self.showing { self.finishPresentation(model, self.serial) }
    }
    if let animator { animator.addCompletion(finish) } else { DispatchQueue.main.async(execute: finish) }
  }
  #endif
  init(host:EidosHost){self.host=host;super.init()}
  private func ready(_ key:String,_ work:@escaping()->Void){guard host != nil else{return};if held[key] == nil{order.append(key)};held[key]=work;resume()}
  func resume(){guard !held.isEmpty,!scheduled,let host,!host.closed,!host.applying,!host.pumping else{return};scheduled=true
    DispatchQueue.main.async{[weak self] in guard let self else{return};self.scheduled=false;guard let host=self.host,!host.closed,!host.applying,!host.pumping else{return}
      let work=self.order.compactMap{self.held[$0]};self.held.removeAll();self.order.removeAll();for item in work{guard self.host != nil else{return};item()};self.resume()
    }
  }
  private func presentation(_ id:UInt32,_ sequence:UInt64,_ work:@escaping ()->Void){
    guard models[id] != nil,sequence >= (presentationSerials[id] ?? 0) else{return}
    presentationSerials[id]=sequence;ready("show:\(id)",work)
  }
  func command(_ command:EidosCommand){
    let op=command.op,id=command.id,parent=UInt32(bitPattern:command.parent);precondition(id != 0 && command.text.len <= 65_536)
    let bytes=data(command.text)
    switch op {
    case 17:
      precondition(command.index == 1 && command.parent >= 0);let model=Self.decode(id,parent,command.kind,bytes)
      precondition(models[id] != nil || models.count < 64)
      precondition(model.mode != 1 || !models.values.contains(where:{$0.mode == 1 && $0.id != id}))
      model.actionSerial=models[id]?.actionSerial ?? 0
      models[id]=model
      ready("model:\(id)"){[weak self] in guard let self else{return};self.dismiss(id);if model.mode == 1{self.refreshBar(model)}}
    case 18:
      precondition(command.index == 1 && command.parent >= 0 && bytes.count == 16);let revision=Self.word(bytes,0,8),sequence=Self.word(bytes,8,8);precondition(sequence != 0)
      presentation(id,sequence){[weak self] in guard let self,let model=self.models[id],model.revision == revision else{return};self.show(model,parent,sequence)}
    case 19:
      precondition(bytes.count == 8);let sequence=Self.word(bytes,0,8);presentation(id,sequence){[weak self] in if let pending=self?.pendingShow,pending.0.id == id,pending.2 <= sequence{self?.pendingShow=nil};if let self,let model=self.models[id]{if self.showing?.id == id{if self.serial <= sequence{self.dismissalBarrier=max(self.dismissalBarrier,sequence);self.selected=0;self.dismiss(id)}}else{self.event(model,sequence,0,0)}}}
    case 20:precondition(bytes.isEmpty);retire(id)
    default:preconditionFailure("Unknown menu command")
    }
  }
  private func retire(_ id:UInt32){
    models.removeValue(forKey:id);presentationSerials.removeValue(forKey:id)
    let keys=Set(["model:\(id)","show:\(id)","event:\(id):0"])
    for key in keys{held.removeValue(forKey:key)};order.removeAll{keys.contains($0)}
    if pendingShow?.0.id == id{pendingShow=nil}
    if showing?.id == id || barID == id{ready("model:\(id)"){[weak self] in self?.dismiss(id);self?.refreshBar(nil)}}
  }
  private func event(_ model:Model,_ sequence:UInt64,_ event:UInt32,_ value:UInt32){
    guard models[model.id] === model else{return}
    if event == 1 { guard queuedActions < 256 else{return};queuedActions += 1 }
    let key="event:\(model.id):\(event)" + (event == 1 ? ":\(sequence)":"")
    ready(key){[weak self] in
    if event == 1 { self?.queuedActions -= 1 }
    guard let self,let host=self.host,self.models[model.id] === model else{return}
    var bytes=Data();func add<T:FixedWidthInteger>(_ value:T){var little=value.littleEndian;withUnsafeBytes(of:&little){bytes.append(contentsOf:$0)}}
    add(UInt32(1));add(model.id);add(model.revision);add(sequence);add(event);add(value)
    bytes.withUnsafeBytes{host.check(eidos_ui_menu(host.app,EidosBytes(data:$0.bindMemory(to:UInt8.self).baseAddress,len:$0.count)))};host.flush()
  }}
  private func show(_ model:Model,_ anchorID:UInt32,_ sequence:UInt64){
    guard models[model.id] === model else{return}
    #if !os(macOS)
    if let pending = request, pending.id == anchorID, pending.completion != nil {
      guard showing == nil, let view = host?.views[anchorID], view.window != nil,
        model.entries.contains(where: { $0.kind == 0 }) else {
        request = nil
        pending.resolve([])
        event(model,sequence,0,0)
        return
      }
      showing = model
      anchor = view
      serial = sequence
      selected = 0
      dismissalBarrier = 0
      event(model,sequence,0,1)
      pending.resolve(uiMenu(model, bar: false).children)
      return
    }
    #endif
    guard model.mode == 0 else{event(model,0,0,2);return}
    if showing?.id == model.id { pendingShow=(model,anchorID,sequence);dismiss(model.id);return }
    guard let host,let view=host.views[anchorID],let window=view.window else{event(model,sequence,0,3);return}
    #if os(macOS)
    guard NSApp.isActive,window.isKeyWindow,!view.isHiddenOrHasHiddenAncestor,window.attachedSheet == nil else{event(model,sequence,0,3);return}
    let owner:AnyObject=window
    #else
    guard window.isKeyWindow,window.windowScene?.activationState == .foregroundActive,!view.isHidden,view.alpha > 0 else{event(model,sequence,0,3);return}
    var responder:UIResponder?=view;var controller:UIViewController?
    while let value=responder{if let value=value as? UIViewController{controller=value;break};responder=value.next}
    guard let controller,controller.presentedViewController == nil else{event(model,sequence,0,3);return}
    let owner:AnyObject=controller
    #endif
    #if !os(macOS)
    let builtMenu=uiMenu(model,bar:false)
    guard model.entries.contains(where:{$0.kind == 0}), !builtMenu.children.isEmpty else{event(model,sequence,0,0);return}
    #endif
    guard showing == nil,let acquired=PresentationLease.acquire(owner) else{event(model,sequence,0,4);return}
    lease=acquired;showing=model;serial=sequence;dismissalBarrier=0;anchor=view;selected=0
    #if os(macOS)
    let menu=macMenu(model,bar:false);popup=menu;event(model,sequence,0,1)
    menu.popUp(positioning:nil,at:NSPoint(x:0,y:view.bounds.maxY),in:view)
    finishPresentation(model,sequence)
    #else
    nativeMenu=builtMenu
    let lifetime=InteractionLifetime(self,acquired);let interaction=UIEditMenuInteraction(delegate:lifetime);lifetime.interaction=interaction;interactionLifetime=lifetime;self.interaction=interaction;view.addInteraction(interaction)
    interaction.presentEditMenu(with:UIEditMenuConfiguration(identifier:NSNumber(value:sequence),sourcePoint:CGPoint(x:view.bounds.midX,y:view.bounds.maxY)))
    #endif
  }
  private func finishPresentation(_ model:Model,_ sequence:UInt64){
    guard showing === model,serial == sequence else{return}
    let action=selected;showing=nil;anchor=nil;lease?.release();lease=nil
    #if os(macOS)
    popup=nil;targets.removeAll()
    #else
    if let interaction{interaction.view?.removeInteraction(interaction)};interaction=nil;interactionLifetime=nil;nativeMenu=nil
    #endif
    let barrier=dismissalBarrier;dismissalBarrier=0
    if barrier != 0{event(model,barrier,0,0)}else{event(model,sequence,action == 0 ? 0:1,action)}
    if let pending=pendingShow { pendingShow=nil;presentation(pending.0.id,pending.2){[weak self] in self?.show(pending.0,pending.1,pending.2)} }
  }
  private func choose(_ model:Model,_ action:UInt32,bar:Bool){
    guard queuedActions < 256,models[model.id] === model,model.entries.contains(where:{$0.action == action && $0.kind == 0 && $0.flags & 1 != 0}) else{return}
    if bar{
      #if os(macOS)
      guard Self.barOwner === self else{return}
      #else
      guard host?.root.window?.isKeyWindow == true,host?.root.window?.windowScene?.activationState == .foregroundActive else{return}
      #endif
      guard model.actionSerial < UInt64.max else{return};model.actionSerial += 1;event(model,model.actionSerial,1,action)}
    else if showing === model{selected=action}
  }
  func dismiss(_ id:UInt32){guard let model=showing,model.id == id else{return}
    #if os(macOS)
    popup?.cancelTracking()
    #else
    if let pending = request {
      pending.interaction?.dismissMenu()
      if pending.interaction == nil { endRequest(pending.id, nil) }
    } else if let lifetime=interactionLifetime, !lifetime.presented {
      interaction?.dismissMenu();finishPresentation(model,serial)
    } else { interaction?.dismissMenu() }
    #endif
  }
  func removed(_ id:UInt32){
    #if !os(macOS)
    if let pending = request, pending.id == id {
      pending.interaction?.dismissMenu()
      endRequest(id, nil)
    }
    if let interaction = contexts.removeValue(forKey: id) { interaction.view?.removeInteraction(interaction) }
    #endif
    for model in models.values.filter({$0.parent == id}){retire(model.id)}
    if anchor === host?.views[id],let showing{dismiss(showing.id)}
    refreshBar(nil)
  }
  func detachOwner(){if let showing{dismiss(showing.id)}}
  func close(){
    #if os(macOS)
    popup?.cancelTracking();if NSApp.mainMenu === installedBar{NSApp.mainMenu=Self.baselineBar};installedBar=nil;barID=nil;if Self.barOwner === self{Self.barOwner=nil};targets.removeAll()
    #else
    // The retirement object retains only its exact interaction/lease, never host/model callbacks.
    request?.interaction?.dismissMenu()
    request?.resolve([])
    request = nil
    for interaction in contexts.values { interaction.view?.removeInteraction(interaction) }
    contexts.removeAll()
    let lifetime=interactionLifetime
    interaction=nil;interactionLifetime=nil;nativeMenu=nil
    showing=nil;models.removeAll();presentationSerials.removeAll();held.removeAll();order.removeAll();pendingShow=nil;host=nil
    lease=nil
    lifetime?.retire()
    #endif
    #if os(macOS)
    lease?.release();lease=nil;showing=nil;models.removeAll();presentationSerials.removeAll();held.removeAll();order.removeAll();pendingShow=nil;host=nil
    #endif
  }
  #if os(macOS)
  private func macMenu(_ model:Model,bar:Bool)->NSMenu{
    let root=NSMenu();root.autoenablesItems=false
    if bar {
      let application=NSMenuItem(title:"",action:nil,keyEquivalent:"")
      if let existing=Self.baselineBar?.items.first?.submenu?.copy() as? NSMenu { application.submenu=existing }
      else {
        let menu=NSMenu(title:ProcessInfo.processInfo.processName)
        let quit=NSMenuItem(title:"Quit \(ProcessInfo.processInfo.processName)",action:#selector(NSApplication.terminate(_:)),keyEquivalent:"q")
        quit.target=NSApp;quit.keyEquivalentModifierMask=[.command];menu.addItem(quit);application.submenu=menu
      }
      root.addItem(application)
    }
    var stack=[root]
    for entry in model.entries{
      while stack.count > Int(entry.depth)+1{stack.removeLast()};let menu=stack[Int(entry.depth)]
      if entry.kind == 1{menu.addItem(.separator());continue}
      let item=NSMenuItem(title:entry.label,action:nil,keyEquivalent:"");menu.addItem(item)
      if entry.kind == 2{let child=NSMenu(title:entry.label);child.autoenablesItems=false;item.submenu=child;stack.append(child)}
      else{item.isEnabled=entry.flags & 1 != 0;item.state=entry.flags & 4 != 0 ? .on:.off
        let target=Target{[weak self] in self?.choose(model,entry.action,bar:bar)};if bar{barTargets.append(target)}else{targets.append(target)};item.target=target;item.action=#selector(Target.eidosMenuSelected(_:))}
    };return root
  }
  func refreshBar(_ updated:Model?){
    guard let host,host.ownsMenuBar else{if let updated{event(updated,0,0,2)};return};guard host.root.window?.isKeyWindow == true else{return}
    if let model=models.values.first(where:{$0.mode == 1}){
      if Self.baselineBar == nil && Self.barOwner == nil{Self.baselineBar=NSApp.mainMenu};Self.barOwner=self;installedBar?.cancelTracking();barTargets.removeAll();let menu=macMenu(model,bar:true);installedBar=menu;barID=model.id;NSApp.mainMenu=menu;event(model,0,0,1)
    }else if NSApp.mainMenu === installedBar{NSApp.mainMenu=Self.baselineBar;installedBar=nil;barID=nil;if Self.barOwner === self{Self.barOwner=nil}}
  }
  #else
  private func uiMenu(_ model:Model,bar:Bool)->UIMenu{
    var index=0
    func children(_ depth:UInt32)->[UIMenuElement]{var output:[UIMenuElement]=[],group:[UIMenuElement]=[]
      func flush(){if !group.isEmpty{output.append(UIMenu(options:.displayInline,children:group));group=[]}}
      while index < model.entries.count && model.entries[index].depth == depth{
        let entry=model.entries[index];index += 1
        if entry.kind == 1{flush();continue}
        if entry.kind == 2{group.append(UIMenu(title:entry.label,children:children(depth+1)))}
        else{group.append(UIAction(title:entry.label,attributes:entry.flags & 1 == 0 ? .disabled:[],state:entry.flags & 4 != 0 ? .on:.off){[weak self] _ in self?.choose(model,entry.action,bar:bar)})}
      };flush();return output
    }
    return UIMenu(children:children(0))
  }
  var supportsBar:Bool{if #available(iOS 26.0,*),UIDevice.current.userInterfaceIdiom == .pad{return host?.ownsMenuBar == true};return false}
  func buildMenu(_ builder:UIMenuBuilder){guard supportsBar,builder.system === UIMenuSystem.main else{return};for model in models.values where model.mode == 1{
    let menu=uiMenu(model,bar:true);for element in menu.children{if let group=element as? UIMenu{for child in group.children{if let submenu=child as? UIMenu{builder.insertSibling(submenu,afterMenu:.view)}}}}
    barID=model.id;event(model,0,0,1)
  }}
  func refreshBar(_ updated:Model?){if supportsBar{UIMenuSystem.main.setNeedsRebuild()}else if let updated{event(updated,0,0,2)}}
  #endif
}
#if !os(macOS)
extension NativeMenus: UIContextMenuInteractionDelegate {
  func contextMenuInteraction(_ interaction: UIContextMenuInteraction,
    configurationForMenuAtLocation location: CGPoint) -> UIContextMenuConfiguration? {
    guard let id = contexts.first(where: { $0.value === interaction })?.key,
          let host, !host.closed, !host.overlays.blocks(id) else { return nil }
    return UIContextMenuConfiguration(identifier: NSNumber(value: id), previewProvider: nil) {
      [weak self] _ in self?.deferredMenu(id, context: true)
    }
  }
  func contextMenuInteraction(_ interaction: UIContextMenuInteraction,
    willEndFor configuration: UIContextMenuConfiguration, animator: UIContextMenuInteractionAnimating?) {
    if let id = configuration.identifier as? NSNumber { endRequest(id.uint32Value, animator) }
  }
}
#endif
