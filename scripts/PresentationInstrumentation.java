package dev.eidos;
import android.app.Activity;
import android.app.AlertDialog;
import android.app.Instrumentation;
import android.content.Intent;
import android.os.Bundle;
import android.view.View;
import android.view.ViewGroup;
import android.widget.TextView;
import android.widget.PopupMenu;
import java.util.concurrent.atomic.AtomicReference;

public final class PresentationInstrumentation extends Instrumentation {
  EidosHost activity;EidosViewHost host;int stage;
  void require(boolean value,String label){if(!value)throw new AssertionError(label);}
  void step(Runnable work){stage++;AtomicReference<Throwable> failure=new AtomicReference<>();runOnMainSync(()->{try{work.run();}catch(Throwable error){failure.set(error);}});waitForIdleSync();if(failure.get()!=null)throw new AssertionError("Stage "+stage,failure.get());}
  String diagnostic(){
    StringBuilder value=new StringBuilder("focus="+activity.hasWindowFocus()+" finishing="+activity.isFinishing()+" destroyed="+activity.isDestroyed()+" attached="+host.root().isAttachedToWindow());
    Object services=field(host,"services");if(services!=null){Object dialogs=field(services,"dialogs");if(dialogs!=null)value.append(" dialog=").append(field(dialogs,"dialog"));}
    collectText(host.root(),value);return value.toString();
  }
  void collectText(View view,StringBuilder value){if(view instanceof TextView){CharSequence text=((TextView)view).getText();if(text!=null&&(text.toString().startsWith("Status:")||text.toString().startsWith("Shared count:")))value.append(" | ").append(text);}if(view instanceof ViewGroup)for(int i=0;i<((ViewGroup)view).getChildCount();i++)collectText(((ViewGroup)view).getChildAt(i),value);}
  void awaitCondition(String label,java.util.function.BooleanSupplier condition){
    long deadline=android.os.SystemClock.uptimeMillis()+3000;AtomicReference<Boolean> ready=new AtomicReference<>(false);AtomicReference<String> state=new AtomicReference<>();
    do{runOnMainSync(()->{ready.set(condition.getAsBoolean());state.set(diagnostic());});if(ready.get())return;android.os.SystemClock.sleep(20);}while(android.os.SystemClock.uptimeMillis()<deadline);
    throw new AssertionError(label+" timed out: "+state.get());
  }
  void awaitOwner(){awaitCondition("owned Activity readiness",()->!activity.isFinishing()&&!activity.isDestroyed()&&!activity.getFragmentManager().isStateSaved()&&host.root().isAttachedToWindow()&&activity.hasWindowFocus());}
  void userAction(String label){awaitOwner();step(()->click(host,label));}
  void awaitDialog(){awaitCondition("actual native dialog",()->dialog()!=null&&dialog().isShowing());}
  Object field(Object owner,String name){try{java.lang.reflect.Field field=owner.getClass().getDeclaredField(name);field.setAccessible(true);return field.get(owner);}catch(Exception error){throw new AssertionError(error);}}
  View find(View root,String text){if(root instanceof TextView&&text.contentEquals(((TextView)root).getText()))return root;if(root instanceof ViewGroup)for(int i=0;i<((ViewGroup)root).getChildCount();i++){View value=find(((ViewGroup)root).getChildAt(i),text);if(value!=null)return value;}return null;}
  void click(EidosViewHost owner,String label){View value=find(owner.root(),label);require(value!=null,"Missing "+label);value.performClick();}
  boolean has(EidosViewHost owner,String label){return find(owner.root(),label)!=null;}
  AlertDialog dialog(){return (AlertDialog)field(field(field(host,"services"),"dialogs"),"dialog");}
  void injectNativeDismiss(NativeDialogs owner,int id){
    try{java.lang.reflect.Method method=NativeDialogs.class.getDeclaredMethod("finish",int.class,int.class,boolean.class);method.setAccessible(true);method.invoke(owner,id,10,false);}catch(Exception error){throw new AssertionError("fixture native-dismiss injection",error);}
  }
  void pendingCompletionChecks(){
    // Supplemental injected native callback ordering; real Rust chaining is tested separately above.
    for(boolean pause:new boolean[]{false,true}){
      awaitOwner();int[] replies={0},busy={0};NativeDialogs[] adapter={null};AlertDialog[] nativeDialog={null};
      step(()->{adapter[0]=new NativeDialogs(host,(id,status,bytes)->{if(id==900101)replies[0]++;if(id==900102&&status==8)busy[0]++;});adapter[0].start(900101,10,dialogBytes("Owned completion fixture","","Continue","Cancel"));nativeDialog[0]=(AlertDialog)field(adapter[0],"dialog");require(nativeDialog[0]!=null,"supplemental native dialog exists");});
      awaitCondition("supplemental dialog owns focus",()->nativeDialog[0].isShowing()&&!activity.hasWindowFocus());
      step(()->{
        android.view.ViewTreeObserver.OnWindowFocusChangeListener late=(android.view.ViewTreeObserver.OnWindowFocusChangeListener)field(adapter[0],"focusListener");
        android.app.Application.ActivityLifecycleCallbacks lifecycle=(android.app.Application.ActivityLifecycleCallbacks)field(adapter[0],"lifecycle");
        try {
        injectNativeDismiss(adapter[0],900101);
        require(field(adapter[0],"completion")!=null&&replies[0]==0,"injected dismissal retains pending completion while focus is absent");
        adapter[0].start(900102,10,dialogBytes("Owned competing fixture","","Continue","Cancel"));require(busy[0]==1,"pending completion keeps request Busy");
        if(pause){lifecycle.onActivityPaused(activity);require(replies[0]==1,"injected owner pause delivers pending result once");}
        else{adapter[0].cancel(900101);require(replies[0]==0,"pending completion cancellation suppresses result");}
        require(field(adapter[0],"completion")==null&&field(adapter[0],"focusListener")==null&&field(adapter[0],"lifecycle")==null,"pending completion retires observers");
        late.onWindowFocusChanged(true);lifecycle.onActivityPaused(activity);require(replies[0]==(pause?1:0),"late observer callbacks cannot redeliver");
        } finally { nativeDialog[0].dismiss();adapter[0].close(); }
      });
    }
    awaitOwner();
  }
  byte[] dialogBytes(String... fields){java.io.ByteArrayOutputStream bytes=new java.io.ByteArrayOutputStream();try{bytes.write(new byte[]{1,0,0,0});for(String field:fields){byte[] text=field.getBytes(java.nio.charset.StandardCharsets.UTF_8);bytes.write(java.nio.ByteBuffer.allocate(4).order(java.nio.ByteOrder.LITTLE_ENDIAN).putInt(text.length).array());bytes.write(text);}}catch(java.io.IOException impossible){throw new AssertionError(impossible);}return bytes.toByteArray();}
  @Override public void onCreate(Bundle args){super.onCreate(args);start();}
  @Override public void onStart(){Bundle result=new Bundle();EidosHost child=null;
    try{
      activity=(EidosHost)startActivitySync(new Intent(getTargetContext(),EidosHost.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));host=activity.getViewHost();waitForIdleSync();
      require(NativeDialogs.decode(dialogBytes("Title","Line\n\t\u2028separator","OK",""),false)!=null,"dialog message separators allowed");
      require(NativeDialogs.decode(dialogBytes("Bad\nTitle","message","OK",""),false)==null,"single-line title rejected");
      String identifier=getTargetContext().getPackageName();
      if(identifier.endsWith("dialoglab")){
        step(()->click(host,"Cancel queued dialog"));step(()->require(has(host,"Status: Queued dialog cancelled without callback"),"same-batch cancellation"));
        userAction("Show confirmation");awaitDialog();
        step(()->{int[] status={-1};FileDialogs competing=new FileDialogs(host,(id,code,payload)->status[0]=code);
          competing.start(999991,7,new byte[]{0,4,0,0});require(status[0]==8,"file picker shares actual Activity presentation lease");competing.close();});
        step(()->{require(dialog().isShowing(),"actual native confirmation");dialog().getButton(AlertDialog.BUTTON_NEGATIVE).performClick();});
        awaitCondition("native negative result",()->has(host,"Status: Cancelled"));
        userAction("Show confirmation");awaitDialog();step(()->dialog().getButton(AlertDialog.BUTTON_POSITIVE).performClick());
        awaitCondition("positive callback after native dismissal",()->has(host,"Status: Confirmed"));
        userAction("Chain dialogs");awaitDialog();step(()->dialog().getButton(AlertDialog.BUTTON_POSITIVE).performClick());
        awaitDialog();step(()->{require(dialog().isShowing(),"successor dialog after previous native dismissal");dialog().getButton(AlertDialog.BUTTON_POSITIVE).performClick();});
        awaitCondition("chained callback acquires released lease",()->has(host,"Status: Chain confirmed"));
        userAction("Show alert");awaitDialog();step(()->dialog().cancel());
        awaitCondition("native alert cancellation succeeds",()->has(host,"Status: Alert dismissed"));
        pendingCompletionChecks();
        userAction("Show confirmation");awaitDialog();
        EidosViewHost retained=host;Instrumentation.ActivityMonitor monitor=addMonitor(EidosHost.class.getName(),null,false);
        step(()->activity.recreate());EidosHost replacement=(EidosHost)waitForMonitorWithTimeout(monitor,5000);removeMonitor(monitor);require(replacement!=null,"recreated Activity delivered");activity=replacement;host=activity.getViewHost();waitForIdleSync();
        step(()->{require(host==retained,"retained Ui and native tree");require(host.getBaseContext()==activity,"mutable context owns replacement Activity");require(!has(host,"Status: Confirmation requested"),"pending request resolves on owner retirement");});
        userAction("Show alert");awaitDialog();step(()->{require(dialog().isShowing(),"new owner can present after recreation");click(host,"Cancel pending request");});
        step(()->require(has(host,"Status: Request cancelled without callback"),"scope cancellation suppresses completion"));
        userAction("Show confirmation");awaitDialog();step(()->host.close());
      }else if(identifier.endsWith("menulab")){
        awaitOwner();
        step(()->{
          click(host,"Show anchored menu");click(host,"Show anchored menu");
          NativeMenus menus=(NativeMenus)field(host,"menus");
          java.util.Map<Integer,Long> tickets=(java.util.Map<Integer,Long>)field(menus,"presentationSerials");
          java.util.Map.Entry<Integer,Long> ticket=tickets.entrySet().stream().max((a,b)->Long.compareUnsigned(a.getValue(),b.getValue())).get();
          require(ticket.getValue()>1,"newer native show is held");
          menus.command(19,ticket.getKey(),0,0,0,java.nio.ByteBuffer.allocate(8).order(java.nio.ByteOrder.LITTLE_ENDIAN).putLong(ticket.getValue()-1).array());
        });
        step(()->{PopupMenu popup=(PopupMenu)field(field(host,"menus"),"popup");require(popup!=null,"held newer native show survives stale dismissal");require(popup.getMenu().performIdentifierAction(1,0),"native menu selection");popup.dismiss();});
        step(()->require(has(host,"Action count: 1"),"native action reaches real Rust"));
        userAction("Show anchored menu");step(()->{click(host,"Show anchored menu");click(host,"Dismiss menu");});
        step(()->require(field(field(host,"menus"),"popup")==null,"replacement followed by dismissal retires earlier native menu"));
      }else if(identifier.endsWith("windowlab")){
        step(()->click(host,"Increment shared count"));
        AtomicReference<EidosHost> staleOwner=new AtomicReference<>();boolean[] staleDestroyed={false};
        android.app.Application.ActivityLifecycleCallbacks staleLifecycle=new android.app.Application.ActivityLifecycleCallbacks(){
          boolean matches(Activity value){return value instanceof EidosHost&&"18446744073709551615".equals(value.getIntent().getStringExtra(NativeWindows.EXTRA_TOKEN))&&NativeWindows.PROCESS.equals(value.getIntent().getStringExtra(NativeWindows.EXTRA_PROCESS));}
          public void onActivityCreated(Activity value,Bundle state){if(matches(value)){staleOwner.set((EidosHost)value);android.util.Log.i("EidosPresentation","owned stale Activity created");}}
          public void onActivityDestroyed(Activity value){if(matches(value)){staleOwner.set((EidosHost)value);staleDestroyed[0]=true;android.util.Log.i("EidosPresentation","owned stale Activity destroyed finishing="+value.isFinishing()+" host="+((EidosHost)value).getViewHost());}}
          public void onActivityStarted(Activity value){} public void onActivityResumed(Activity value){} public void onActivityPaused(Activity value){} public void onActivityStopped(Activity value){} public void onActivitySaveInstanceState(Activity value,Bundle state){}
        };
        step(()->activity.getApplication().registerActivityLifecycleCallbacks(staleLifecycle));
        try {
          step(()->activity.startActivity(new Intent(activity,EidosHost.class).putExtra(NativeWindows.EXTRA_TOKEN,"18446744073709551615").putExtra(NativeWindows.EXTRA_PROCESS,NativeWindows.PROCESS).addFlags(Intent.FLAG_ACTIVITY_NEW_DOCUMENT|Intent.FLAG_ACTIVITY_MULTIPLE_TASK)));
          awaitCondition("exact stale-token Activity destroyed without resume requirement",()->staleDestroyed[0]);
          step(()->{EidosHost stale=staleOwner.get();require(stale!=null&&stale.getViewHost()==null&&stale.isFinishing()&&stale.isDestroyed(),"same-process stale token creates no phantom Rust root; owner="+stale+" destroyed="+staleDestroyed[0]);});
        } finally {runOnMainSync(()->activity.getApplication().unregisterActivityLifecycleCallbacks(staleLifecycle));}
        Instrumentation.ActivityMonitor monitor=addMonitor(EidosHost.class.getName(),null,false);
        userAction("Open window");child=(EidosHost)waitForMonitorWithTimeout(monitor,5000);removeMonitor(monitor);require(child!=null&&child!=activity,"independent document Activity");
        EidosHost opened=child;EidosViewHost childHost=child.getViewHost();waitForIdleSync();
        awaitCondition("retained child state observes native attachment",()->has(host,"Children: [Open]"));
        step(()->{require(childHost.application()!=host.application(),"distinct Ui roots");require(has(childHost,"Shared count: 1"),"shared signal visible in child");click(childHost,"Increment shared count");});
        step(()->require(has(host,"Shared count: 2")&&has(childHost,"Shared count: 2"),"reactive fanout across roots"));
        step(()->click(host,"Close this window"));
        step(()->{require(activity.isFinishing(),"initial owner closes normally");require(!opened.isFinishing(),"child survives opener");click(childHost,"Close this window");});
      }
      result.putString("stream","Eidos presentation PASS: owned native routes, callbacks and lifetime\n");finish(-1,result);
    }catch(Throwable error){result.putString("stream","Eidos presentation FAIL stage "+stage+"\n"+android.util.Log.getStackTraceString(error));finish(0,result);}
    finally{EidosHost ownedChild=child;runOnMainSync(()->{if(ownedChild!=null)ownedChild.finish();if(activity!=null)activity.finish();});}
  }
}
