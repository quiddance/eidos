package dev.eidos.test;

import android.app.Activity;
import android.app.Instrumentation;
import android.content.Intent;
import android.graphics.Insets;
import android.os.Bundle;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.widget.TextView;

public final class LayoutInstrumentation extends Instrumentation {
  @Override public void onCreate(Bundle args) { super.onCreate(args); start(); }
  private static View find(View view, String text) {
    if (view instanceof TextView && text.contentEquals(((TextView)view).getText())) return view;
    if (view instanceof ViewGroup) {
      ViewGroup group = (ViewGroup)view;
      for (int i = 0; i < group.getChildCount(); i++) {
        View found = find(group.getChildAt(i), text);
        if (found != null) return found;
      }
    }
    return null;
  }
  private static View required(View root, String text) {
    View result = find(root, text);
    require(result != null, "Missing " + text);
    return result;
  }
  private static void require(boolean value, String message) {
    if (!value) throw new AssertionError(message);
  }
  private static View last(ViewGroup group) { return group.getChildAt(group.getChildCount() - 1); }
  private static void checkSafeArea(View window, View root) {
    WindowInsets current = window.getRootWindowInsets();
    Insets safe = current.getInsets(WindowInsets.Type.systemBars()
        | WindowInsets.Type.displayCutout() | WindowInsets.Type.ime());
    int[] origin = new int[2];
    root.getLocationInWindow(origin);
    require(origin[0] == safe.left && origin[1] == safe.top
        && origin[0] + root.getWidth() == window.getWidth() - safe.right
        && origin[1] + root.getHeight() == window.getHeight() - safe.bottom,
        "The Eidos viewport must exclude window insets exactly once");

    // Exercise a side cutout and an IME covering the navigation bar without
    // changing the device's orientation or keyboard settings.
    View frame = (View)root.getParent();
    WindowInsets landscape = new WindowInsets.Builder()
        .setInsets(WindowInsets.Type.systemBars(), Insets.of(0, 24, 12, 32))
        .setInsets(WindowInsets.Type.displayCutout(), Insets.of(48, 0, 0, 0))
        .setInsets(WindowInsets.Type.ime(), Insets.of(0, 0, 0, 280))
        .build();
    frame.dispatchApplyWindowInsets(landscape);
    require(frame.getPaddingLeft() == 48 && frame.getPaddingTop() == 24
        && frame.getPaddingRight() == 12 && frame.getPaddingBottom() == 280,
        "Overlapping keyboard and navigation insets must not add up");
    frame.dispatchApplyWindowInsets(current);
    require(frame.getPaddingBottom() == safe.bottom && frame.getPaddingLeft() == safe.left,
        "Insets restore after the keyboard closes and the window rotates");
  }
  private static void resize(Object host, View root, int logicalWidth) {
    try {
      float density = root.getResources().getDisplayMetrics().density;
      int width = (int)(logicalWidth * density), height = (int)(700 * density);
      root.layout(0, 0, width, height);
      host.getClass().getMethod("resize").invoke(host);
      host.getClass().getMethod("drain").invoke(host);
      root.forceLayout();
      root.measure(View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
                   View.MeasureSpec.makeMeasureSpec(height, View.MeasureSpec.EXACTLY));
      root.layout(0, 0, width, height);
    } catch (ReflectiveOperationException e) { throw new RuntimeException(e); }
  }
  @Override public void onStart() {
    Bundle result = new Bundle();
    try {
      Intent intent = new Intent().setClassName(getTargetContext().getPackageName(), "dev.eidos.EidosHost").addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
      Activity activity = startActivitySync(intent);
      waitForIdleSync();
      Throwable[] failure = {null};
      runOnMainSync(() -> {
        try {
          Object host = activity.getClass().getMethod("getViewHost").invoke(activity);
          View root = (View)host.getClass().getMethod("root").invoke(host);
          if (android.os.Build.VERSION.SDK_INT >= 30)
            checkSafeArea(activity.getWindow().getDecorView(), root);
          resize(host, root, 760);
          if (find(root, "Reverse layers") != null) {
            View top = required(root, "Top layer");
            require(last((ViewGroup)top.getParent()) == top, "Static stack order");
            View first = required(root, "Keyed layer 1"), end = required(root, "Keyed layer 3");
            ViewGroup stack = (ViewGroup)end.getParent().getParent();
            require(last(stack) == end.getParent(), "Initial keyed stack order");
            required(root, "Reverse layers").performClick();
            require(required(root, "Keyed layer 1") == first, "Keyed native identity");
            require(last(stack) == first.getParent(), "Reversed stack order");
            resize(host, root, 300);
            require(find(root, "Narrow viewport control") != null, "Responsive creation");
            resize(host, root, 760);
            require(find(root, "Narrow viewport control") == null, "Responsive removal");
          } else {
            View first = required(root, "Choose card 1");
            View a = (View)first.getParent(), b = (View)required(root, "Choose card 2").getParent();
            require(b.getLeft() > a.getLeft(), "Wide grid columns");
            first.performClick();
            required(root, "Reverse cards").performClick();
            required(root, "Add card").performClick();
            require(find(root, "Choose card 7") != null && find(root, "Card 1 taps: 1") != null, "Keyed insertion and state");
            required(root, "Remove last card").performClick();
            require(find(root, "Choose card 7") == null, "Keyed removal");
            require(required(root, "Choose card 1") == first, "Native button identity");
            resize(host, root, 360);
            require(a.getLeft() == b.getLeft() && a.getTop() != b.getTop(), "Narrow grid rows: root=" + root.getWidth() + " a=" + a.getLeft() + "," + a.getTop() + " b=" + b.getLeft() + "," + b.getTop());
            required(root, "Wrapping row").performClick();
            required(root, "Item 1").performClick();
            require(find(root, "Item 1 selected.") != null, "Wrapped native button");
            required(root, "Stack").performClick();
            required(root, "Use base button").performClick();
            require(find(root, "Base button selected.") != null, "Stack native button");
            View badge = required(root, "Overlay badge");
            require(last((ViewGroup)badge.getParent()) == badge, "Badge stack order");
          }
          activity.finish();
        } catch (Throwable error) { failure[0] = error; activity.finish(); }
      });
      if (failure[0] != null) throw failure[0];
      result.putString("stream", "Eidos layout PASS\n");
      finish(Activity.RESULT_OK, result);
    } catch (Throwable error) {
      result.putString("stream", "Eidos layout FAIL: " + error + "\n");
      finish(Activity.RESULT_CANCELED, result);
    }
  }
}
