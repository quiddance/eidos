package dev.eidos;
import android.app.Activity;
import android.app.Instrumentation;
import android.content.Intent;
import android.os.Bundle;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.TextView;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayList;
import java.util.concurrent.atomic.AtomicReference;

public final class ControlsInstrumentation extends Instrumentation {
  Activity activity;
  EidosViewHost host;
  String stage = "startup";
  int stepNumber;
  static void require(boolean value) { if (!value) throw new AssertionError("Native controls contract failed"); }
  static void require(boolean value, String details) { if (!value) throw new AssertionError(details); }
  View find(View view, String text) {
    if (view instanceof TextView && text.contentEquals(((TextView) view).getText())) return view;
    if (view instanceof ViewGroup) for (int i = 0; i < ((ViewGroup)view).getChildCount(); i++) {
      View found = find(((ViewGroup)view).getChildAt(i), text); if (found != null) return found;
    }
    return null;
  }
  <T> T control(View view, Class<T> type) {
    if (type.isInstance(view)) return type.cast(view);
    if (view instanceof ViewGroup) for (int i = 0; i < ((ViewGroup)view).getChildCount(); i++) {
      T found = control(((ViewGroup)view).getChildAt(i), type); if (found != null) return found;
    }
    return null;
  }
  void click(String label) {
    View view = find(host.root(), label);
    require(view != null, "Missing control " + label);
    if (view instanceof android.widget.CompoundButton) {
      android.widget.CompoundButton toggle = (android.widget.CompoundButton)view;
      boolean before = toggle.isChecked(); toggle.performClick();
      require(toggle.isChecked() != before, "Toggle did not change checked state: " + label);
    } else require(view.performClick(), "Button did not dispatch click: " + label);
  }
  void step(Runnable action) {
    stage = "native step " + (++stepNumber);
    AtomicReference<Throwable> error = new AtomicReference<>();
    runOnMainSync(() -> { try { action.run(); } catch (Throwable failure) { error.set(failure); } });
    waitForIdleSync(); if (error.get() != null) throw new AssertionError(error.get());
  }
  void checkButtonRoles() {
    int plainWidth = 0;
    for (int role = 0; role <= 7; role++) {
      NativeButton button = new NativeButton(activity, role);
      button.setText("Long caption for role");
      button.measure(0, 0);
      if (role == 0) plainWidth = button.getMeasuredWidth();
      if (role == 1) button.actionState(0, true);
      if (role == 2) button.actionState(1, true);
      if (role == 6) button.actionState(2, false);
      boolean[] clicked = {false};
      button.setOnClickListener(v -> clicked[0] = true);
      AccessibilityNodeInfo info = button.createAccessibilityNodeInfo();
      require(info.canOpenPopup() == (role == 3 || role == 4 || role == 7), "Popup role " + role);
      if (role == 1) require(info.isCheckable() && info.isChecked(), "Toggle state");
      if (role == 4 || role == 5)
        require(info.getCollectionItemInfo().getColumnIndex() == (role == 4 ? 1 : 0), "Split position");
      if (role == 6)
        require(button.performAccessibilityAction(AccessibilityNodeInfo.ACTION_EXPAND, null)
            && clicked[0], "Disclosure expansion");
      if (info.canOpenPopup() || role == 6)
        require(button.getMeasuredWidth() > plainWidth, "Missing indicator width for role " + role);
    }
  }

  void settleFrame() throws InterruptedException {
    java.util.concurrent.CountDownLatch frames = new java.util.concurrent.CountDownLatch(1);
    runOnMainSync(() -> activity.getWindow().getDecorView().postOnAnimation(() -> activity.getWindow().getDecorView().postOnAnimation(frames::countDown)));
    require(frames.await(2, java.util.concurrent.TimeUnit.SECONDS), "Owned host did not deliver animation frames");
  }
  static byte[] slider(double min, double max, double value, double step) {
    return ByteBuffer.allocate(40).order(ByteOrder.LITTLE_ENDIAN).putLong(1).putDouble(min).putDouble(max).putDouble(value).putDouble(step).array();
  }
  @Override public void onCreate(Bundle args) { super.onCreate(args); start(); }
  private void checkSelectableText() {
    int id = 1000000;
    byte[] text = "one\ntwo".getBytes(java.nio.charset.StandardCharsets.UTF_8);
    for (boolean selectable : new boolean[]{false, true}) {
      host.apply(0, id, -1, 2, text, null, selectable, 0);
      try {
        TextView label = (TextView)host.presentationView(id);
        require(label.isTextSelectable() == selectable && label.getEditableText() == null);
        if (!selectable) continue;
        require(host.shortcutKeyboardState(label, id) == EidosNativeRegistry.KeyboardState.TEXT_INPUT.ordinal());
        android.text.Selection.setSelection((android.text.Spannable)label.getText(), 1, 6);
        host.apply(47, id, -1, 2, "Description".getBytes(java.nio.charset.StandardCharsets.UTF_8), null, false, 0);
        host.apply(2, id, -1, 2, text, null, false, 0);
        require("Description".contentEquals(label.getContentDescription()));
        require(label.getSelectionStart() == 1 && label.getSelectionEnd() == 6);
      } finally {
        host.apply(1, id, -1, 2, null, null, false, 0);
      }
    }
  }
  @Override public void onStart() {
    Bundle output = new Bundle();
    try {
      activity = startActivitySync(new Intent().setClassName(getTargetContext().getPackageName(), "dev.eidos.EidosHost").addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
      waitForIdleSync(); host = ((EidosHost)activity).getViewHost();
      step(this::checkButtonRoles);
      step(this::checkSelectableText);
      final NativeControls.Slider[] slider = new NativeControls.Slider[1];
      final NativeControls.Choice[] choice = new NativeControls.Choice[1];
      final NativeControls.Progress[] progress = new NativeControls.Progress[1];
      step(() -> {
        slider[0] = control(host.root(), NativeControls.Slider.class);
        choice[0] = control(host.root(), NativeControls.Choice.class);
        progress[0] = control(host.root(), NativeControls.Progress.class);
        require(slider[0] != null && choice[0] != null && progress[0] != null);
        slider[0].onKeyDown(KeyEvent.KEYCODE_DPAD_RIGHT, new KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_DPAD_RIGHT));
      });
      step(() -> {
        require(find(host.root(), "Adjustment: 0.250 (-1.0 to 1.0)") != null, "Rust adjustment text missing after key; native value=" + slider[0].model.value);
        AccessibilityNodeInfo info = slider[0].createAccessibilityNodeInfo();
        require(info.getRangeInfo() != null && info.getRangeInfo().getMin() == -1 && info.getRangeInfo().getMax() == 1 && info.getRangeInfo().getCurrent() == .25f, "slider AX expected [-1,1,.25], actual=" + (info.getRangeInfo() == null ? "null" : info.getRangeInfo().getMin() + "," + info.getRangeInfo().getMax() + "," + info.getRangeInfo().getCurrent()));
        info.recycle();
        info = choice[0].createAccessibilityNodeInfo(); require("Balanced".contentEquals(info.getText()), "choice AX expected Balanced, actual=" + info.getText()); info.recycle();
        info = progress[0].createAccessibilityNodeInfo(); require(info.getRangeInfo() != null && info.getRangeInfo().getMax() == 1 && info.getRangeInfo().getCurrent() == .25f, "progress AX expected max1 value.25, actual=" + (info.getRangeInfo() == null ? "null" : info.getRangeInfo().getMax() + "," + info.getRangeInfo().getCurrent())); info.recycle();
        click("Set adjustment to maximum");
      });
      step(() -> { require(slider[0].model.value == 1); click("Change range and step"); });
      step(() -> {
        require(slider[0].model.min == -2.5 && slider[0].model.step == .5);
        click("Reverse choices"); click("Remove selected choice");
      });
      step(() -> { require(choice[0].model.selected == -1); click("Enable controls"); });
      step(() -> {
        require(!slider[0].isEnabled() && !choice[0].isEnabled()); slider[0].edit(2); require(slider[0].model.value == 0);
        click("Indeterminate progress");
      });
      step(() -> {
        require(progress[0].spinning);
        AccessibilityNodeInfo info = progress[0].createAccessibilityNodeInfo(); require(info.getRangeInfo() == null); info.recycle();
        android.graphics.drawable.Drawable drawable = progress[0].getIndeterminateDrawable();
        if (drawable instanceof android.graphics.drawable.Animatable) require(((android.graphics.drawable.Animatable)drawable).isRunning());
        host.lifecycle(2); require(progress[0].suspended);
      });
      settleFrame();
      step(() -> {
        android.graphics.drawable.Drawable drawable = progress[0].getIndeterminateDrawable();
        if (drawable instanceof android.graphics.drawable.Animatable) require(!((android.graphics.drawable.Animatable)drawable).isRunning(), "Progress restarted after background frame");
        host.lifecycle(1); require(!progress[0].suspended);
      });
      settleFrame();
      step(() -> {
        android.graphics.drawable.Drawable drawable = progress[0].getIndeterminateDrawable();
        if (drawable instanceof android.graphics.drawable.Animatable) require(((android.graphics.drawable.Animatable)drawable).isRunning(), "Progress did not resume after foreground frame");
        click("Mount controls");
      });
      step(() -> {
        require(control(host.root(), NativeControls.Slider.class) == null);
        EidosNativeRegistry registry = new EidosNativeRegistry();
        byte[][] props = {slider(-1, 1, 0, .25),
          ByteBuffer.allocate(16).order(ByteOrder.LITTLE_ENDIAN).putLong(1).putInt(0).putInt(-1).array(),
          ByteBuffer.allocate(12).order(ByteOrder.LITTLE_ENDIAN).putInt(0).putDouble(.25).array()};
        String[] names = {"slider", "choice", "progress"};
        for (int i = 0; i < names.length; i++) {
          EidosNativeRegistry.Component component = registry.create("dev.eidos." + names[i], 1, activity, "Owned measure", props[i], ignored -> {}, () -> {});
          float[] intrinsic = component.measure(-1, -1), constrained = component.measure(24, -1);
          if (!(Float.isFinite(intrinsic[0]) && Float.isFinite(intrinsic[1]) && intrinsic[0] > 0 && intrinsic[1] > 0))
            throw new AssertionError(names[i] + " intrinsic expected positive finite, actual " + java.util.Arrays.toString(intrinsic));
          if (!(constrained[0] <= 24 && constrained[0] >= 0 && constrained[1] > 0))
            throw new AssertionError(names[i] + " constrained expected width 0..24 positive height, actual " + java.util.Arrays.toString(constrained));
          component.dispose();
        }
        byte[] mode = new byte[12];
        mode[0] = 3;
        EidosNativeRegistry.Component indicator = registry.create("dev.eidos.progress-options", 1,
            activity, "Status", mode, ignored -> {}, () -> {});
        NativeControls.Progress bar = (NativeControls.Progress)indicator.view();
        require(bar.isIndeterminate() && bar.getImportantForAccessibility() == View.IMPORTANT_FOR_ACCESSIBILITY_NO);
        mode[0] = 4; indicator.update(mode);
        bar.suspended = true; bar.refresh(); bar.suspended = false; bar.refresh();
        require(!bar.isIndeterminate() && !bar.spinning && bar.getProgress() == 0);
        AccessibilityNodeInfo inactive = bar.createAccessibilityNodeInfo();
        require(inactive.getRangeInfo() == null && "In progress".contentEquals(inactive.getText()));
        inactive.recycle();
        mode[0] = 2; ByteBuffer.wrap(mode).order(ByteOrder.LITTLE_ENDIAN).putDouble(4, .5);
        indicator.update(mode);
        require(bar.getProgress() == bar.getMax() / 2);
        mode[0] = 0; indicator.update(mode);
        require(bar.getImportantForAccessibility() == View.IMPORTANT_FOR_ACCESSIBILITY_AUTO);
        for (byte axis = 0; axis <= 1; axis++) {
          EidosNativeRegistry.Component separator = registry.create("dev.eidos.separator", 1,
              activity, "", new byte[]{axis, 0, 0, 0}, ignored -> {}, () -> {});
          require(!separator.view().isFocusable() && !separator.view().isClickable());
          require(!separator.view().isImportantForAccessibility());
          float[] size = separator.measure(100, 100);
          require(size[0] == axis && size[1] == 1 - axis);
          separator.dispose();
        }
        EidosNativeRegistry.Component ring = registry.create("dev.eidos.progress-ring", 1,
            activity, "Loading", mode, ignored -> {}, () -> {});
        require(!ring.view().isFocusable() && !ring.view().isClickable());
        AccessibilityNodeInfo measured = ring.view().createAccessibilityNodeInfo();
        require(measured.getRangeInfo().getCurrent() == .5f);
        measured.recycle();
        mode[0] = 4; ByteBuffer.wrap(mode).order(ByteOrder.LITTLE_ENDIAN).putDouble(4, 0);
        ring.update(mode);
        AccessibilityNodeInfo unknown = ring.view().createAccessibilityNodeInfo();
        require(unknown.getRangeInfo() == null && ring.view().isImportantForAccessibility());
        unknown.recycle();
        mode[0] = 5; ring.update(mode);
        require(!ring.view().isImportantForAccessibility());
        ring.dispose();
        indicator.dispose();
        ArrayList<byte[]> events = new ArrayList<>();
        android.content.Context rtlContext = new android.content.ContextWrapper(activity) {
          @Override public android.content.pm.ApplicationInfo getApplicationInfo() {
            android.content.pm.ApplicationInfo info = new android.content.pm.ApplicationInfo(super.getApplicationInfo());
            info.flags |= android.content.pm.ApplicationInfo.FLAG_SUPPORTS_RTL;
            return info;
          }
        };
        NativeControls.Slider owned = new NativeControls.Slider(rtlContext, events::add);
        owned.update(slider(-1, 1, .35, .1)); require(events.isEmpty() && owned.model.value == .35);
        owned.edit(Double.NaN); owned.edit(Double.POSITIVE_INFINITY); require(events.isEmpty());
        owned.update(slider(-1, 1, 0, .25)); owned.setLayoutDirection(View.LAYOUT_DIRECTION_RTL);
        require(owned.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL, "Owned RTL-enabled context did not resolve native RTL");
        owned.onKeyDown(KeyEvent.KEYCODE_DPAD_LEFT, new KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_DPAD_LEFT));
        require(owned.model.value == .25 && events.size() == 1, "RTL left expected .25 and one event, actual=" + owned.model.value + "," + events.size());
        owned.update(slider(1e300, Math.nextUp(1e300), 1e300, 0));
        AccessibilityNodeInfo info = owned.createAccessibilityNodeInfo(); require(info.getRangeInfo() == null && !info.getActionList().contains(AccessibilityNodeInfo.AccessibilityAction.ACTION_SET_PROGRESS)); info.recycle();
        require(owned.performAccessibilityAction(AccessibilityNodeInfo.ACTION_SCROLL_FORWARD, null));
        require(owned.model.value == Math.nextUp(1e300) && events.size() == 2);
        require(host.close() == null && progress[0].disposed);
        if (progress[0].getIndeterminateDrawable() instanceof android.graphics.drawable.Animatable)
          System.out.println("Disposed drawable=" + progress[0].getIndeterminateDrawable().getClass().getName()
              + " immediateRunning=" + ((android.graphics.drawable.Animatable)progress[0].getIndeterminateDrawable()).isRunning());
      });
      settleFrame();
      step(() -> {
        if (progress[0].getIndeterminateDrawable() instanceof android.graphics.drawable.Animatable)
          require(!((android.graphics.drawable.Animatable)progress[0].getIndeterminateDrawable()).isRunning(), "Disposed progress restarted after frame");
      });
      output.putString("result", "Eidos controls PASS: actual native key/accessibility nodes, real Rust callbacks, semantic ranges, revisions, unmount and progress lifecycle"); finish(-1, output);
    } catch (Throwable error) { output.putString("error", stage + "\n" + android.util.Log.getStackTraceString(error)); finish(0, output); }
    finally { if (activity != null) runOnMainSync(() -> activity.finish()); }
  }
}
