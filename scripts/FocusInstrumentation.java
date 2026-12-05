package dev.eidos;
import android.app.Activity;
import android.app.Instrumentation;
import android.content.Intent;
import android.os.Bundle;
import android.view.View;
import android.view.ViewGroup;
import android.widget.CompoundButton;
import android.widget.TextView;
import android.widget.EditText;
import android.widget.FrameLayout;
import java.util.concurrent.atomic.AtomicReference;

public final class FocusInstrumentation extends Instrumentation {
  Activity activity; EidosViewHost host; int stage;
  void require(boolean value, String name) { if (!value) throw new AssertionError(name); }
  void step(Runnable work) {
    stage++; AtomicReference<Throwable> failure = new AtomicReference<>();
    runOnMainSync(() -> { try { work.run(); } catch (Throwable error) { failure.set(error); } });
    waitForIdleSync();
    if (failure.get() != null) throw new AssertionError("Stage " + stage, failure.get());
  }
  View find(View view, String text) {
    if (view instanceof TextView && ((TextView)view).getText().toString().equals(text)) return view;
    if (view instanceof ViewGroup) for (int i=0; i<((ViewGroup)view).getChildCount(); i++) {
      View result = find(((ViewGroup)view).getChildAt(i), text); if (result != null) return result;
    }
    return null;
  }
  View control(View view, Class<?> type) {
    if (type.isInstance(view)) return view;
    if (view instanceof ViewGroup) for (int i=0;i<((ViewGroup)view).getChildCount();i++) {
      View result=control(((ViewGroup)view).getChildAt(i),type); if(result!=null)return result;
    }
    return null;
  }
  boolean has(String text) { return find(host.root(), text) != null; }
  void click(String text) {
    View view = find(host.root(), text); require(view != null, "Missing " + text);
    if (view instanceof CompoundButton) { CompoundButton button=(CompoundButton)view; boolean before=button.isChecked(); button.performClick(); require(before!=button.isChecked(), "toggle " + text); }
    else require(view.performClick(), "click " + text);
  }
  @Override public void onCreate(Bundle arguments) { super.onCreate(arguments); start(); }
  @Override public void onStart() {
    Bundle result = new Bundle();
    try {
      Intent intent = new Intent(getTargetContext(), EidosHost.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
      activity = startActivitySync(intent);
      step(() -> host = ((EidosHost)activity).getViewHost());
      step(() -> click("Focus name"));
      step(() -> require(has("Name focused: true"), "real Rust name request"));
      step(() -> click("Focus notes"));
      step(() -> require(has("Notes focused: true") && has("Name focused: false"), "native transition"));
      step(() -> { host.root().setEnabled(false); click("Focus name"); });
      step(() -> require(has("Name focused: false") && has("Notes focused: true"), "native disabled ancestor refused"));
      step(() -> { host.root().setEnabled(true); click("Enable name field"); click("Focus name"); });
      step(() -> require(has("Name focused: false") && has("Notes focused: true"), "disabled refusal"));
      step(() -> { click("Enable name field"); click("Focus name"); click("Focus notes"); });
      step(() -> require(has("Notes focused: true") && has("Name focused: false"), "last request wins"));
      step(() -> { click("Focus conditional"); click("Remove conditional target"); });
      step(() -> require(!has("Conditional focused: true") && !has("Conditional focused: false"), "pending removal"));
      step(() -> click("Focus level"));
      step(() -> require(has("Level focused: " + control(host.root(), NativeControls.Slider.class).isFocused()), "slider native ownership matches Rust"));
      step(() -> click("Focus mode"));
      step(() -> require(has("Mode focused: " + control(host.root(), NativeControls.Choice.class).isFocused()), "choice native ownership matches Rust"));
      step(() -> require(has("Action clicks: 0"), "no action invoked"));
      boolean[] closeOnRequest = {false}; int[] closeCallbacks = {0};
      step(() -> {
        click("Focus name"); require(host.close()==null, "queued close");
        EidosNativeRegistry registry = new EidosNativeRegistry();
        registry.register("dev.eidos.choice",1,(context,label,properties,emit,invalidate) -> new EidosNativeRegistry.Component() {
          final FrameLayout wrapper = new FrameLayout(context);
          final EditText editor = new EditText(context);
          { editor.setSingleLine(true); editor.setText("Owned compound editor"); wrapper.addView(editor,new FrameLayout.LayoutParams(200,60)); }
          public View view() { return wrapper; }
          public void update(byte[] bytes) {}
          public float[] measure(float width,float height) { return new float[]{200,60}; }
          public boolean requestFocus() {
            if(closeOnRequest[0]) { closeCallbacks[0]++; host.close(); return false; }
            return editor.requestFocus();
          }
          public void dispose() {}
        });
        host = new EidosViewHost(activity,registry); activity.setContentView(host.root());
      });
      step(() -> click("Focus mode"));
      step(() -> require(has("Mode focused: true"), "compound native editor owner"));
      step(() -> click("Focus notes"));
      step(() -> require(has("Mode focused: false") && has("Notes focused: true"), "compound loss"));
      step(() -> { closeOnRequest[0]=true; click("Focus mode"); });
      step(() -> { require(closeCallbacks[0]==1 && host.close()==null,"custom hook closes host without post-close bridge use"); activity.finish(); });
      result.putString("stream","Eidos focus PASS: real Rust requests and observation, disabled/removal, compound extensions and close\n"); finish(-1,result);
    } catch (Throwable error) {
      result.putString("stream","Eidos focus FAIL stage " + stage + "\n" + android.util.Log.getStackTraceString(error));
      runOnMainSync(() -> { if(host!=null)host.close(); if(activity!=null)activity.finish(); }); finish(0,result);
    }
  }
}
