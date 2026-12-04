package dev.eidos.test;
import android.app.Activity;
import android.app.Instrumentation;
import android.content.Intent;
import android.os.Bundle;
import android.view.View;
import android.view.ViewGroup;
import android.widget.*;
import java.util.ArrayList;

public final class TasksInstrumentation extends Instrumentation {
  @Override
  public void onCreate(Bundle args) {
    super.onCreate(args);
    start();
  }
  private final ArrayList<View> descendants = new ArrayList<>();
  private void collect(View view) {
    descendants.add(view);
    if (view instanceof ViewGroup) {
      ViewGroup group = (ViewGroup)view;
      for (int i = 0; i < group.getChildCount(); i++)
        collect(group.getChildAt(i));
    }
  }
  private ArrayList<View> all(Activity activity) {
    descendants.clear();
    collect(activity.getWindow().getDecorView());
    return descendants;
  }
  private ArrayList<EditText> inputs(Activity activity, String label) {
    ArrayList<EditText> result = new ArrayList<>();
    for (View view : all(activity))
      if (view instanceof EditText &&
          label.contentEquals(((EditText)view).getHint()))
        result.add((EditText)view);
    return result;
  }
  private Button button(Activity activity, String text) {
    for (View view : all(activity))
      if (view instanceof Button &&
          text.contentEquals(((Button)view).getText()))
        return (Button)view;
    throw new AssertionError("Missing button " + text);
  }
  private boolean hasText(Activity activity, String text) {
    for (View view : all(activity))
      if (view instanceof TextView &&
          text.contentEquals(((TextView)view).getText()))
        return true;
    return false;
  }
  private void require(boolean ok, String message) {
    if (!ok)
      throw new AssertionError(message);
  }
  @Override
  public void onStart() {
    Bundle result = new Bundle();
    try {
      Activity activity = startActivitySync(
          new Intent()
              .setClassName(getTargetContext().getPackageName(),
                            "dev.eidos.EidosHost")
              .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
      waitForIdleSync();
      runOnMainSync(() -> {
        ArrayList<EditText> initial = inputs(activity, "Task title");
        require(initial.size() == 3, "Initial typed list");
        initial.get(1).requestFocus();
        button(activity, "Reverse order").performClick();
        ArrayList<EditText> reversed = inputs(activity, "Task title");
        require(reversed.get(0) == initial.get(2) &&
                    reversed.get(2) == initial.get(0),
                "Keyed reorder retained native views");
        require(initial.get(1).hasFocus(), "Keyed reorder retained focus");
        inputs(activity, "New task").get(0).setText("Ship 🦀 release");
        button(activity, "Add task").performClick();
        require(inputs(activity, "Task title").size() == 4 &&
                    hasText(activity, "4 remaining"),
                "Dynamic create and typed count");
        require(inputs(activity, "New task").get(0).getText().length() == 0,
                "Batched draft clear");
        inputs(activity, "Filter tasks").get(0).setText("🦀");
        require(inputs(activity, "Task title").size() == 1,
                "Unicode filter dynamic removal");
        button(activity, "Delete").performClick();
        require(inputs(activity, "Task title").isEmpty() &&
                    hasText(activity, "No tasks match your filter."),
                "Delete conditional empty state");
        inputs(activity, "Filter tasks").get(0).setText("");
        require(inputs(activity, "Task title").size() == 3,
                "Remount after conditional disposal");
        for (int i = 0; i < 18; i++) {
          inputs(activity, "New task").get(0).setText("Scroll task " + i);
          button(activity, "Add task").performClick();
        }
      });
      waitForIdleSync();
      runOnMainSync(() -> {
        ScrollView scroll = null;
        for (View view : all(activity))
          if (view instanceof ScrollView) {
            scroll = (ScrollView)view;
            break;
          }
        require(scroll != null &&
                    scroll.getChildAt(0).getHeight() > scroll.getHeight(),
                "Native scroll content extent");
        scroll.scrollTo(0, scroll.getChildAt(0).getHeight());
        require(scroll.getScrollY() > 0, "Native vertical scrolling");
      });
      result.putString(
          "stream",
          "Eidos tasks PASS: typed dynamic add/delete/filter, Unicode, keyed " +
          "view and focus retention, conditional disposal, native scrolling");
      finish(Activity.RESULT_OK, result);
    } catch (Throwable error) {
      result.putString("stream", "Eidos tasks FAIL: " + error);
      finish(Activity.RESULT_CANCELED, result);
    }
  }
}
