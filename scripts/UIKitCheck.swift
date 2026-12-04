func nativeCheck(_ controller: ViewController) {
  let host=controller.host
  func expect(_ ok: @autoclosure ()->Bool,_ message:String){if !ok(){print("FAIL: \(message)");fflush(stdout);exit(1)}}
  func all(_ view:UIView)->[UIView]{[view]+view.subviews.flatMap(all)}
  func inputs(_ label:String)->[UITextField]{all(host.root).compactMap{$0 as? UITextField}.filter{$0.accessibilityLabel==label}}
  func button(_ title:String)->UIButton{all(host.root).compactMap{$0 as? UIButton}.first{$0.title(for:.normal)==title}!}
  func toggle(_ title:String)->NativeToggle{all(host.root).compactMap{$0 as? NativeToggle}.first{$0.label.text==title}!}
  func hasText(_ text:String)->Bool{all(host.root).compactMap{$0 as? UILabel}.contains{$0.text==text}}
  func edit(_ field:UITextField,_ value:String){field.text=value;field.sendActions(for:.editingChanged)}
  func tap(_ title:String){button(title).sendActions(for:.touchUpInside)}
  func switchValue(_ title:String){let control=toggle(title).control;control.isOn.toggle();control.sendActions(for:.valueChanged)}
  controller.view.layoutIfNeeded();host.layout();host.root.layoutIfNeeded()
  let identifier=string(eidos_ui_identifier(host.app))
  let appearance=identifier.contains("appearance"), profile=identifier.contains("profile")
  if appearance {
    let preview=button("Preview action"),input=inputs("Preview name")[0]
    expect(preview.titleLabel!.font.pointSize==UIFontMetrics(forTextStyle:.body).scaledValue(for:20,compatibleWith:preview.traitCollection)&&input.font!.pointSize==UIFontMetrics(forTextStyle:.body).scaledValue(for:18,compatibleWith:input.traitCollection),"Shared fonts")
    expect(abs(preview.alpha-0.9)<0.001&&preview.layer.cornerRadius==10&&preview.layer.borderWidth==2,"Shared opacity/radius/border")
    expect(preview.backgroundColor==UIColor(red:40.0/255,green:98.0/255,blue:138.0/255,alpha:1),"Shared background")
    expect(toggle("Receive updates").label.font.pointSize==UIFontMetrics(forTextStyle:.body).scaledValue(for:18,compatibleWith:preview.traitCollection),"Visible native toggle label style")
    tap("Preview action");expect(hasText("Preview clicks: 1"),"Styled control action")
    switchValue("Enable preview button");expect(!preview.isEnabled,"Shared enabled")
    edit(input,"Theme 🦀 state");tap("Use native defaults")
    expect(button("Preview action")===preview&&inputs("Preview name")[0]===input&&input.text=="Theme 🦀 state","Reset preserves native controls and Unicode state")
    expect(preview.alpha==1&&preview.layer.borderWidth==0&&preview.layer.cornerRadius==0,"Native appearance defaults")
    expect(preview.titleLabel!.font.pointSize==host.defaultFonts[UInt32(preview.tag)]!.pointSize,"Native font default")
    switchValue("Enable preview button");tap("Preview action");expect(hasText("Preview clicks: 2"),"Reenabled action")
    switchValue("Custom theme");expect(preview.titleLabel!.font.pointSize==UIFontMetrics(forTextStyle:.body).scaledValue(for:20,compatibleWith:preview.traitCollection),"Reactive style reapply")
    let styledScroll = all(host.root).compactMap { $0 as? UIScrollView }.first { host.appearances[UInt32($0.tag)] != nil }!
    let scrollID = UInt32(styledScroll.tag), savedScrollStyle = host.appearances[UInt32(styledScroll.tag)]!
    var scrollStyle = savedScrollStyle
    scrollStyle.mask = 32; scrollStyle.corner_radius = 0
    host.applyAppearance(scrollID, scrollStyle)
    expect(styledScroll.clipsToBounds, "Styled scroll keeps native clipping")
    scrollStyle.mask = 0
    host.applyAppearance(scrollID, scrollStyle)
    expect(styledScroll.clipsToBounds == UIScrollView().clipsToBounds && styledScroll.clipsToBounds, "Radius reset restores native scroll clipping")
    host.applyAppearance(scrollID, savedScrollStyle)
    if #available(iOS 17.0, *) {
      let category=controller.traitCollection.preferredContentSizeCategory
      controller.traitOverrides.preferredContentSizeCategory = .accessibilityExtraExtraExtraLarge
      controller.view.layoutIfNeeded();host.refreshFonts()
      let scaled=UIFontMetrics(forTextStyle:.body).scaledValue(for:20,compatibleWith:preview.traitCollection)
      expect(scaled>20&&abs(preview.titleLabel!.font.pointSize-scaled)<1,"Explicit style respects accessibility text size: expected=\(scaled) actual=\(preview.titleLabel!.font.pointSize) category=\(preview.traitCollection.preferredContentSizeCategory.rawValue)")
      controller.traitOverrides.preferredContentSizeCategory=category
      controller.view.layoutIfNeeded();host.refreshFonts()
    }
  } else if profile {
    expect(inputs("Name").count==1&&inputs("Email").count==1,"Native form fields")
    switchValue("Show additional notes");expect(inputs("Notes").count==1,"Conditional notes created")
    edit(inputs("Notes")[0],"Temporary notes");switchValue("Show additional notes");expect(inputs("Notes").isEmpty,"Conditional notes disposed")
    switchValue("Show additional notes");expect(inputs("Notes")[0].text=="","Conditional scope state reset")
    edit(inputs("Name")[0],"Ada 🦀");edit(inputs("Email")[0],"ada@example.test")
    switchValue("I accept the terms");expect(hasText("Ready to submit."),"Typed validation memo")
    tap("Submit");expect(hasText("Submitted Ada 🦀 <ada@example.test>; newsletter: false"),"Typed struct submission")
    tap("Reset");expect(inputs("Name")[0].text==""&&inputs("Notes").isEmpty,"Batched form reset and disposal")
    inputs("Email")[0].becomeFirstResponder()
  } else {
    let initial=inputs("Task title");expect(initial.count==3,"Initial task controls")
    for control in all(host.root).filter({$0 is UITextField || $0 is UIButton || $0 is NativeToggle}) {
      let frame=control.convert(control.bounds,to:host.root)
      expect(frame.minX>=(-0.1)&&frame.maxX<=host.root.bounds.width+0.1,"Responsive native control width \(frame) viewport \(host.root.bounds)")
    }
    tap("Reverse order");let reversed=inputs("Task title")
    expect(reversed[0]===initial[2]&&reversed[2]===initial[0],"Keyed reorder retains native controls")
    edit(inputs("New task")[0],"Ship 🦀 release");tap("Add task")
    expect(inputs("Task title").count==4&&hasText("4 remaining"),"Typed dynamic create")
    expect(inputs("New task")[0].text=="","Batched draft reset")
    edit(inputs("Filter tasks")[0],"🦀");expect(inputs("Task title").count==1,"Unicode filter removes rows")
    tap("Delete");expect(inputs("Task title").isEmpty&&hasText("No tasks match your filter."),"Conditional empty state")
    edit(inputs("Filter tasks")[0],"");expect(inputs("Task title").count==3,"Conditional remount")
    for index in 0..<18{edit(inputs("New task")[0],"Scroll task \(index)");tap("Add task")}
    host.root.layoutIfNeeded()
    let scroll=all(host.root).compactMap{$0 as? UIScrollView}.first!
    expect(scroll.contentSize.height>scroll.bounds.height,"Native scroll extent")
    scroll.setContentOffset(CGPoint(x:0,y:scroll.contentSize.height-scroll.bounds.height),animated:false)
    expect(scroll.contentOffset.y>0,"Native scroll movement")
  }
  let summary=appearance ? "appearance fonts/colors/borders/radius/opacity/enabled/reset" : profile ? "native form validation/submission/conditional disposal/keyboard viewport" : "dynamic create/delete/filter/Unicode/keyed identity/responsive geometry/scroll"
  func finish(){print("PASS: UIKit \(summary) \(UIDevice.current.userInterfaceIdiom == .pad ? "iPad" : "iPhone")");fflush(stdout);exit(0)}
  if profile {
    DispatchQueue.main.asyncAfter(deadline:.now()+1){
      controller.view.layoutIfNeeded()
      let keyboard=controller.view.keyboardLayoutGuide.layoutFrame
      print("KEYBOARD: height=\(keyboard.height) bottomSafeArea=\(controller.view.safeAreaInsets.bottom) viewport=\(host.root.bounds.height)")
      expect(host.root.frame.maxY<=keyboard.minY+0.1,"Available viewport stops above keyboard")
      let scroll=all(host.root).compactMap{$0 as? UIScrollView}.first!
      let submit=button("Submit"), rect=submit.convert(submit.bounds,to:scroll)
      scroll.scrollRectToVisible(rect,animated:false)
      expect(scroll.contentSize.height>=scroll.bounds.height || scroll.contentOffset.y==0,"Native form remains scrollable above keyboard")
      finish()
    }
  } else {finish()}
}
