package dev.eidos.test;

import android.app.Activity;
import android.app.Instrumentation;
import android.content.Intent;
import android.os.Bundle;
import android.view.View;
import android.view.ViewGroup;
import android.widget.EditText;
import android.widget.TextView;
import java.util.UUID;
import java.util.concurrent.atomic.AtomicBoolean;

public final class SystemServicesInstrumentation extends Instrumentation {
  private Activity activity;
  private View find(View view, String text, boolean input) {
    if (input && view instanceof EditText && text.contentEquals(((EditText)view).getHint())) return view;
    if (!input && view instanceof TextView && text.contentEquals(((TextView)view).getText())) return view;
    if (view instanceof ViewGroup)
      for (int i = 0; i < ((ViewGroup)view).getChildCount(); i++) {
        View result = find(((ViewGroup)view).getChildAt(i), text, input);
        if (result != null) return result;
      }
    return null;
  }
  private boolean contains(View view, String text) {
    if (view instanceof TextView && ((TextView)view).getText().toString().contains(text)) return true;
    if (view instanceof ViewGroup)
      for (int i = 0; i < ((ViewGroup)view).getChildCount(); i++)
        if (contains(((ViewGroup)view).getChildAt(i), text)) return true;
    return false;
  }
  private void click(String title) {
    runOnMainSync(() -> {
      View button = find(activity.getWindow().getDecorView(), title, false);
      if (button == null) throw new AssertionError("Missing button: " + title);
      button.performClick();
    });
  }
  private void edit(String title, String value) {
    runOnMainSync(() -> {
      EditText input = (EditText)find(activity.getWindow().getDecorView(), title, true);
      if (input == null) throw new AssertionError("Missing input: " + title);
      input.setText(value);
    });
  }
  private void await(String expected) throws InterruptedException {
    for (int i = 0; i < 100; i++) {
      AtomicBoolean found = new AtomicBoolean();
      runOnMainSync(() -> found.set(contains(activity.getWindow().getDecorView(), expected)));
      if (found.get()) return;
      Thread.sleep(20);
    }
    throw new AssertionError("Missing outcome: " + expected);
  }
  private Activity launch() {
    Intent intent = new Intent().setClassName(getTargetContext().getPackageName(), "dev.eidos.EidosHost")
        .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
    return startActivitySync(intent);
  }
  @Override public void onCreate(Bundle args) { super.onCreate(args); start(); }
  @Override public void onStart() {
    Bundle output = new Bundle();
    String key = "eidos.integration." + UUID.randomUUID();
    try {
      activity = launch();
      waitForIdleSync();
      click("Check capabilities");
      await("WritePreference: true");
      edit("Preference key", key);
      edit("Preference value", "owned-π-value");
      click("Save preference");
      await("Preference saved.");
      runOnMainSync(() -> activity.finish());
      waitForIdleSync();
      activity = launch();
      waitForIdleSync();
      edit("Preference key", key);
      click("Load preference");
      await("Preference loaded.");
      await("owned-π-value");
      getTargetContext().getSharedPreferences("dev.eidos.systemservices", 0).edit()
          .putString(key, "invalid\0value").commit();
      click("Load preference");
      await("Failed:");
      click("Remove preference");
      await("Preference removed.");
      click("Load preference");
      await("Preference is absent.");
      edit("Preference key", "invalid/key");
      click("Save preference");
      await("InvalidInput:");
      click("Read then unmount demo");
      await("Demo unmounted; its queued read and callback were cancelled.");
      Thread.sleep(100);
      runOnMainSync(() -> {
        if (contains(activity.getWindow().getDecorView(), "Read completed."))
          throw new AssertionError("Unmounted callback was delivered");
      });
      output.putString("result", "Eidos services PASS");
      finish(-1, output);
    } catch (Throwable error) {
      output.putString("error", error.toString());
      finish(0, output);
    } finally {
      getTargetContext().getSharedPreferences("dev.eidos.systemservices", 0).edit().remove(key).commit();
      if (activity != null) runOnMainSync(() -> activity.finish());
    }
  }
}
