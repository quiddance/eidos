package dev.eidos;
import android.app.Activity;
import android.app.Instrumentation;
import android.content.Intent;
import android.os.Bundle;
import android.os.SystemClock;
import android.view.View;
import android.view.ViewGroup;
import android.view.KeyEvent;
import android.view.KeyCharacterMap;
import android.view.InputDevice;
import android.view.inputmethod.BaseInputConnection;
import android.widget.CompoundButton;
import android.widget.TextView;
import android.widget.EditText;
import java.util.concurrent.atomic.AtomicReference;

public final class ShortcutsInstrumentation extends Instrumentation {
  Activity activity; EidosViewHost host; int stage;
  final StringBuilder diagnostics = new StringBuilder();
  void customState(String label, View target, int queries, EidosNativeRegistry.KeyboardState state) {
    View focused=host.root().findFocus(); ViewGroup.LayoutParams params=target.getLayoutParams();
    String detail="custom "+label+" target="+target+" focused="+focused
        +" exactFocus="+(focused==target)+" attached="+target.isAttachedToWindow()
        +" shown="+target.isShown()+" enabled="+target.isEnabled()+" windowFocus="+target.hasWindowFocus()
        +" size="+target.getWidth()+"x"+target.getHeight()+" measured="+target.getMeasuredWidth()+"x"+target.getMeasuredHeight()
        +" layoutParams="+(params==null?"null":params.width+"x"+params.height)
        +" path="+java.util.Arrays.toString(host.shortcutPath(target))+" queries="+queries+" state="+state;
    diagnostics.append(detail).append('\n');
    require(focused==target,"custom target retains exact native focus: "+detail);
    require(target.isAttachedToWindow()&&target.isShown()&&target.isEnabled()&&target.hasWindowFocus(),"custom native eligibility: "+detail);
  }
  void require(boolean condition,String name) {if(!condition)throw new AssertionError(name);}
  void step(Runnable work) {
    stage++;AtomicReference<Throwable> failure=new AtomicReference<>();
    runOnMainSync(()->{try{work.run();}catch(Throwable error){failure.set(error);}});waitForIdleSync();
    if(failure.get()!=null)throw new AssertionError("Stage "+stage,failure.get());
  }
  View find(View view,String label) {
    if(view instanceof TextView && label.contentEquals(((TextView)view).getText()))return view;
    if(view instanceof ViewGroup)for(int i=0;i<((ViewGroup)view).getChildCount();i++){View result=find(((ViewGroup)view).getChildAt(i),label);if(result!=null)return result;}
    return null;
  }
  boolean has(String label){return find(host.root(),label)!=null;}
  void click(String label){View view=find(host.root(),label);require(view!=null,"Missing "+label);view.performClick();}
  boolean send(int key,int extra,int repeat) {
    boolean escape=key==KeyEvent.KEYCODE_ESCAPE;
    KeyEvent event=new KeyEvent(SystemClock.uptimeMillis(),SystemClock.uptimeMillis(),KeyEvent.ACTION_DOWN,key,repeat,
        (escape?0:KeyEvent.META_CTRL_ON)|extra,KeyCharacterMap.VIRTUAL_KEYBOARD,0,0,InputDevice.SOURCE_KEYBOARD);
    return escape?host.root().dispatchKeyEvent(event):host.root().dispatchKeyShortcutEvent(event);
  }
  @Override public void onCreate(Bundle arguments){super.onCreate(arguments);start();}
  @Override public void onStart(){
    Bundle result=new Bundle();
    try {
      activity=startActivitySync(new Intent(getTargetContext(),EidosHost.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
      step(()->host=((EidosHost)activity).getViewHost());
      step(()->click("Focus root editor"));
      step(()->send(KeyEvent.KEYCODE_K,0,0));
      step(()->require(has("Root actions: 0"),"editing preserved by default"));
      step(()->{click("Allow shortcut in text input");require(send(KeyEvent.KEYCODE_K,0,0),"opt-in native route");});
      step(()->require(has("Root actions: 1"),"real Rust action"));
      step(()->require(send(KeyEvent.KEYCODE_COMMA,0,0),"punctuation route"));
      step(()->require(has("Comma actions: 1"),"punctuation action"));
      step(()->send(KeyEvent.KEYCODE_K,KeyEvent.META_ALT_ON,0));
      step(()->require(has("Root actions: 1"),"extra modifier rejected"));
      step(()->{
        EditText editor=(EditText)host.root().findFocus();editor.setText("owned");BaseInputConnection.setComposingSpans(editor.getText());
        send(KeyEvent.KEYCODE_K,0,0);
      });
      step(()->require(has("Root actions: 1"),"public composing spans block action"));
      step(()->{
        BaseInputConnection.removeComposingSpans(((EditText)host.root().findFocus()).getText());
        require(send(KeyEvent.KEYCODE_K,0,0),"queued old revision");click("Use L instead of K");
      });
      step(()->require(has("Root actions: 1"),"reactive rebind cancels old invocation"));
      step(()->send(KeyEvent.KEYCODE_K,0,0));
      step(()->require(has("Root actions: 1"),"old chord removed"));
      step(()->require(send(KeyEvent.KEYCODE_L,0,1),"native repeat accepted"));
      step(()->require(has("Root actions: 2"),"new chord"));
      step(()->{click("Enable root shortcut");send(KeyEvent.KEYCODE_L,0,0);});
      step(()->require(has("Root actions: 2"),"disabled registration"));
      step(()->{click("Enable root shortcut");click("Focus nested editor");});
      step(()->require(send(KeyEvent.KEYCODE_K,0,0),"nested route"));
      step(()->require(has("Nested actions: 1")&&has("Root actions: 2"),"nearest scope wins"));
      step(()->require(send(KeyEvent.KEYCODE_ESCAPE,0,0),"Escape route"));
      step(()->require(!has("Nested actions: 1"),"Escape removes nested scope"));
      step(()->click("Focus root editor"));
      step(()->{int accepted=0;for(int i=0;i<65;i++)if(send(KeyEvent.KEYCODE_L,KeyEvent.META_CAPS_LOCK_ON,0))accepted++;require(accepted==64,"bounded queue ignores lock modifiers");});
      step(()->require(has("Root actions: 66"),"bounded callbacks delivered"));
      EidosNativeRegistry.KeyboardState[] state={EidosNativeRegistry.KeyboardState.UNKNOWN};boolean[] close={false};
      View[] custom={null};int[] queries={0};
      step(()->{
        EidosNativeRegistry registry=new EidosNativeRegistry();
        // Register on the actual host's registry without replacing application listeners.
        try {java.lang.reflect.Field field=EidosViewHost.class.getDeclaredField("registry");field.setAccessible(true);registry=(EidosNativeRegistry)field.get(host);}catch(Exception error){throw new AssertionError(error);}
        registry.register("fixture.shortcuts",1,(context,label,properties,emit,invalidate)->new EidosNativeRegistry.Component(){
          final View view=new View(context);{view.setFocusable(true);view.setFocusableInTouchMode(true);}
          public View view(){return view;}
          public void update(byte[] properties){}
          public float[] measure(float width,float height){return new float[]{120,30};}
          public void dispose(){}
          public EidosNativeRegistry.KeyboardState keyboardState(){queries[0]++;if(close[0])host.close();return state[0];}
        });
        host.extension(0,900001,0,new byte[0],"fixture.shortcuts".getBytes(java.nio.charset.StandardCharsets.UTF_8),1,new byte[0]);
        View target=host.root().findViewById(900002);custom[0]=target;target.setLayoutParams(new android.widget.FrameLayout.LayoutParams(120,30));target.layout(0,0,120,30);require(target.requestFocus(),"owned custom focus");
        customState("initial",target,queries[0],state[0]);
      });
      step(()->{customState("unknown before",custom[0],queries[0],state[0]);require(!send(KeyEvent.KEYCODE_L,0,0),"unknown custom responder blocked");customState("unknown after",custom[0],queries[0],state[0]);});
      step(()->{state[0]=EidosNativeRegistry.KeyboardState.COMPOSING;customState("composing",custom[0],queries[0],state[0]);require(!send(KeyEvent.KEYCODE_L,0,0),"custom composition blocked");});
      step(()->{
        state[0]=EidosNativeRegistry.KeyboardState.NAVIGATION;customState("navigation",custom[0],queries[0],state[0]);require(send(KeyEvent.KEYCODE_L,0,0),"custom navigation accepted");
        close[0]=true;require(!send(KeyEvent.KEYCODE_L,0,0),"query hook closes host safely");
      });
      step(()->{require(host.close()==null,"closed host remains safe");activity.finish();});
      result.putString("stream",diagnostics+"Eidos shortcuts PASS: native routes, reactive scope, composition, punctuation, queue and teardown\n");finish(-1,result);
    } catch(Throwable error){
      result.putString("stream","Eidos shortcuts FAIL stage "+stage+"\n"+diagnostics+android.util.Log.getStackTraceString(error));
      runOnMainSync(()->{if(host!=null)host.close();if(activity!=null)activity.finish();});finish(0,result);
    }
  }
}
