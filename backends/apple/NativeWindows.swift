import Foundation
#if os(macOS)
import AppKit
#else
import UIKit
#endif

// Application-owned routing survives the opener. Each native root owns one Ui/waker.
final class NativeWindows {
  private final class Owner {
    weak var host:EidosHost?
    let activate:()->Void, close:()->Void
    init(_ host:EidosHost,_ activate:@escaping()->Void,_ close:@escaping()->Void){self.host=host;self.activate=activate;self.close=close}
  }
  private final class Pending {
    weak var host: EidosHost?
    let work: () -> Void
    init(_ host: EidosHost, _ work: @escaping () -> Void) { self.host=host; self.work=work }
    var ready: Bool { guard let host else { return true }; return !host.applying && !host.pumping }
  }
  private static var pending: [String:Pending] = [:]
  private static var scheduled = false
  private static var activeCreations = 0
  #if EIDOS_STORY_WATCH
  static var canReloadStory: Bool { owners.count == 1 && activeCreations == 0 && pending.isEmpty }
  #endif
  #if os(macOS)
  static var standaloneTermination = false
  static var mayTerminateAfterLastWindowClosed: Bool { activeCreations == 0 && !pending.keys.contains(where:{$0.hasPrefix("open:")}) }
  private static func finishTermination() {
    if standaloneTermination && owners.isEmpty && mayTerminateAfterLastWindowClosed { NSApp.terminate(nil) }
  }
  #endif
  private static func enqueue(_ key: String, _ host: EidosHost, _ work: @escaping () -> Void) { pending[key]=Pending(host,work); resume() }
  static func resume() {
    guard !scheduled,pending.values.contains(where:{$0.ready}) else{return};scheduled=true
    DispatchQueue.main.async {
      scheduled=false
      for key in Array(pending.keys) { guard let item=pending[key],item.ready else{continue};pending.removeValue(forKey:key);item.work() }
      resume()
      #if os(macOS)
      finishTermination()
      #endif
    }
  }
  private static var owners:[ObjectIdentifier:Owner]=[:]
  static let process = UUID().uuidString
  static var create:((UInt64)->Void)?
  static func attach(_ host:EidosHost,activate:@escaping()->Void,close:@escaping()->Void){
    owners[ObjectIdentifier(host)]=Owner(host,activate,close)
    let token=eidos_ui_window_token(host.app);if token != 0{_ = eidos_window_event(token,1)}
    report(host)
  }
  static func report(_ host:EidosHost){
    guard !host.closed,host.root.window != nil else{return}
    var flags:UInt32=1
    #if os(macOS)
    if host.ownsMenuBar{flags |= 2}
    if host.managesWindows && create != nil{flags |= 4}
    #else
    if #available(iOS 26.0,*),UIDevice.current.userInterfaceIdiom == .pad,host.ownsMenuBar{flags |= 2}
    if host.managesWindows && create != nil && UIApplication.shared.supportsMultipleScenes{flags |= 4}
    #endif
    let bytes:[UInt32]=[1,flags.littleEndian]
    bytes.withUnsafeBytes{host.check(eidos_ui_host_capabilities(host.app,EidosBytes(data:$0.bindMemory(to:UInt8.self).baseAddress,len:$0.count)))};host.flush()
  }
  static func closed(_ host:EidosHost){owners.removeValue(forKey:ObjectIdentifier(host));guard !host.closed else{return};let token=eidos_ui_window_token(host.app);if token != 0{_ = eidos_window_event(token,2)};host.close()}
  static func command(host:EidosHost,command:EidosCommand){
    precondition(command.id == 0 && command.index == 1 && command.text.len == 8)
    let bytes=data(command.text),token=NativeMenus.word(bytes,0,8),op=command.op
    if op == 21{
      precondition(token != 0)
      let factory=create
      #if os(macOS)
      let supported=factory != nil
      #else
      let supported=factory != nil && UIApplication.shared.supportsMultipleScenes
      #endif
      enqueue("open:\(token)",host){
        activeCreations += 1;defer{activeCreations -= 1}
        if host.managesWindows && supported,let factory{factory(token)}else{_ = eidos_window_event(token,3)}
      }
    }else{
      precondition(token == eidos_ui_window_token(host.app))
      enqueue("owner:\(ObjectIdentifier(host)):\(op)",host){[weak host] in guard let host,!host.closed,let owner=owners[ObjectIdentifier(host)] else{return};if op == 23{owner.close()}else{owner.activate()}}
    }
  }
  static func lifecycle(_ event:UInt32){for owner in Array(owners.values){if let host=owner.host,!host.closed{host.lifecycle(event)}}}
  static func shutdown(){let active=Array(owners.values);for owner in active{if let host=owner.host{closed(host)}};eidos_windows_shutdown()}
}
#if os(macOS)
final class EidosChildWindow:NSWindow{
  weak var host:EidosHost?
  override func performKeyEquivalent(with event:NSEvent)->Bool{if event.modifierFlags.contains(.command),host?.handleKeyEvent(event)==true{return true};return super.performKeyEquivalent(with:event)}
  override func sendEvent(_ event:NSEvent){if event.type == .keyDown,event.keyCode == 53,host?.handleKeyEvent(event)==true{return};super.sendEvent(event)}
}
final class EidosWindowOwner:NSObject,NSWindowDelegate{
  private static var live:[UInt64:EidosWindowOwner]=[:]
  let host:EidosHost,window:EidosChildWindow,token:UInt64
  static func open(_ token:UInt64){guard let app=eidos_window_claim(token) else{return};let owner=EidosWindowOwner(token,app);live[token]=owner;owner.window.makeKeyAndOrderFront(nil);owner.host.layout();NativeWindows.attach(owner.host,activate:{[weak owner] in owner?.window.makeKeyAndOrderFront(nil)},close:{[weak owner] in owner?.window.performClose(nil)})}
  init(_ token:UInt64,_ app:OpaquePointer){
    self.token=token;let registry=EidosNativeRegistry();registerApplicationExtensions(registry);host=EidosHost(application:app,registry:registry);host.ownsMenuBar=true;host.managesWindows=true
    let size=eidos_ui_initial_size(app);window=EidosChildWindow(contentRect:NSRect(x:0,y:0,width:CGFloat(size.width),height:CGFloat(size.height)),styleMask:[.titled,.closable,.resizable,.miniaturizable],backing:.buffered,defer:false)
    super.init();window.isReleasedWhenClosed=false;window.host=host;window.title=string(eidos_ui_title(app));window.contentView=host.root;window.delegate=self;host.lifecycle(UInt32(EIDOS_LAUNCH))
  }
  func windowWillClose(_ notification:Notification){NativeWindows.closed(host);Self.live.removeValue(forKey:token)}
  func windowDidResize(_ notification:Notification){host.layout()}
  func windowDidChangeBackingProperties(_ notification:Notification){host.invalidate()}
  func windowDidBecomeKey(_ notification:Notification){host.menus.refreshBar(nil);host.lifecycle(UInt32(EIDOS_ACTIVATE))}
  func windowDidResignKey(_ notification:Notification){host.lifecycle(UInt32(EIDOS_DEACTIVATE))}
}
#endif
