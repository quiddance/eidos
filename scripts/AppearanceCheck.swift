let nativeApp = NSApplication.shared
nativeApp.setActivationPolicy(.accessory)
let host = EidosHost()
let window = NSWindow(contentRect: NSRect(x:0,y:0,width:760,height:780),styleMask:[.titled],backing:.buffered,defer:false)
window.contentView=host.root
host.layout()
func expect(_ condition: @autoclosure () -> Bool,_ message:String){if !condition(){print("FAIL: \(message)");fflush(stdout);exit(1)}}
func button(_ title:String)->NSButton{host.views.values.compactMap{$0 as? NSButton}.first{$0.title==title}!}
func hasText(_ text:String)->Bool{host.views.values.compactMap{$0 as? NSTextField}.contains{$0.stringValue==text}}
let preview=button("Preview action")
let input=host.views.values.compactMap{$0 as? NativeInput}.first{$0.stringValue=="Native controls"}!
let scroll=host.views.values.compactMap{$0 as? NSScrollView}.first!
expect(scroll.drawsBackground&&scroll.contentView.drawsBackground,"Styled native scroll background")
let defaultFont=host.defaultFonts[UInt32(preview.tag)]!
expect(preview.font!.pointSize==20,"Shared button font")
expect(input.font!.pointSize==18,"Shared input font")
expect(abs(preview.alphaValue-0.9)<0.001,"Shared opacity")
expect(preview.layer!.cornerRadius==10&&preview.layer!.borderWidth==2,"Shared radius/border")
let background=preview.bezelColor!.usingColorSpace(.sRGB)!
expect(abs(background.redComponent-40.0/255)<0.001&&abs(background.blueComponent-138.0/255)<0.001,"Shared background reaches native bezel")
expect(preview.bezelStyle == .rounded,"macOS native bezel extension")
preview.performClick(nil);expect(hasText("Preview clicks: 1"),"Styled native action")
button("Enable preview button").performClick(nil);expect(!preview.isEnabled,"Shared disabled")
preview.performClick(nil);expect(hasText("Preview clicks: 1"),"Disabled action gated")
input.setAccessibilityValue("Theme 🦀 state")
button("Use native defaults").performClick(nil)
expect(button("Preview action")===preview,"Style reset preserves native button")
expect(host.views[UInt32(input.tag)]===input&&input.stringValue=="Theme 🦀 state","Style reset preserves input state")
expect(preview.alphaValue==1&&preview.layer!.cornerRadius==0&&preview.layer!.borderWidth==0,"Native geometry and opacity defaults restored")
expect(preview.font!.pointSize==defaultFont.pointSize,"Native font restored")
expect(preview.bezelColor==nil,"Native background restored")
expect(!scroll.drawsBackground && !scroll.contentView.drawsBackground,"Native scroll background reset")
expect(!preview.isEnabled,"Independent disabled state retained")
button("Enable preview button").performClick(nil);preview.performClick(nil);expect(hasText("Preview clicks: 2"),"Reenabled native action")
button("Custom theme").performClick(nil);expect(preview.font!.pointSize==20&&abs(preview.alphaValue-0.9)<0.001,"Style reapply")
print("PASS: AppKit native appearance getters, colors/fonts/border/radius/opacity/enabled, native bezel, reset/reapply and retained Unicode input")
