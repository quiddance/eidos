package dev.eidos.test;
import android.app.Activity;
import android.app.Instrumentation;
import android.content.Intent;
import android.os.Bundle;
import android.view.View;
import android.view.ViewGroup;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.*;

public final class NativeIntegrationInstrumentation extends Instrumentation {
  @Override
  public void onCreate(Bundle args) {
    super.onCreate(args);
    start();
  }
  private View find(View view, String text) {
    if (view instanceof TextView &&
        text.contentEquals(((TextView)view).getText()))
      return view;
    if (view instanceof ViewGroup)
      for (int i = 0; i < ((ViewGroup)view).getChildCount(); i++) {
        View found = find(((ViewGroup)view).getChildAt(i), text);
        if (found != null)
          return found;
      }
    return null;
  }
  private boolean hasProgress(View view) {
    if (view instanceof TextView &&
        ((TextView)view).getText().toString().contains("/1000 records"))
      return true;
    if (view instanceof ViewGroup)
      for (int i = 0; i < ((ViewGroup)view).getChildCount(); i++)
        if (hasProgress(((ViewGroup)view).getChildAt(i)))
          return true;
    return false;
  }
  private SeekBar slider(View view) {
    if (view instanceof SeekBar)
      return (SeekBar)view;
    if (view instanceof ViewGroup)
      for (int i = 0; i < ((ViewGroup)view).getChildCount(); i++) {
        SeekBar found = slider(((ViewGroup)view).getChildAt(i));
        if (found != null)
          return found;
      }
    return null;
  }
  private static void require(boolean value, String message) {
    if (!value)
      throw new AssertionError(message);
  }
  @Override
  public void onStart() {
    Bundle result = new Bundle();
    try {
      Intent intent = new Intent()
                          .setClassName(getTargetContext().getPackageName(),
                                        "dev.eidos.EidosHost")
                          .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
      Activity activity = startActivitySync(intent);
      waitForIdleSync();
      View root = activity.getWindow().getDecorView();
      if (getTargetContext().getPackageName().equals(
              "dev.eidos.nativestudio")) {
        runOnMainSync(() -> {
          require(slider(root) != null, "Missing registered native slider");
          find(root, "Set value to 75").performClick();
          SeekBar range = slider(root);
          require(range.getProgress() == 75, "Property update failed");
          AccessibilityNodeInfo info = range.createAccessibilityNodeInfo();
          require(info.getRangeInfo().getCurrent() == 75,
                  "Accessible value differs from logical value");
          Bundle args = new Bundle();
          args.putFloat(AccessibilityNodeInfo.ACTION_ARGUMENT_PROGRESS_VALUE,
                        42);
          require(range.performAccessibilityAction(
                      AccessibilityNodeInfo.AccessibilityAction
                          .ACTION_SET_PROGRESS.getId(),
                      args),
                  "Native accessible slider action failed");
        });
        waitForIdleSync();
        runOnMainSync(() -> {
          require(find(root, "Value: 42.0") != null &&
                      find(root, "Native events: 1") != null,
                  "Typed native event failed");
          ((Switch)find(root, "Enable native range")).setChecked(false);
          require(!slider(root).isEnabled(),
                  "Disabled extension remains enabled");
          SeekBar old = slider(root);
          ((Switch)find(root, "Mount native range")).setChecked(false);
          require(slider(root) == null, "Extension not removed");
          ((Switch)find(root, "Mount native range")).setChecked(true);
          require(slider(root) != old, "Extension not recreated");
          ((Switch)find(root, "Enable native range")).setChecked(true);
          Bundle args = new Bundle();
          args.putFloat(AccessibilityNodeInfo.ACTION_ARGUMENT_PROGRESS_VALUE,
                        51);
          slider(root).performAccessibilityAction(
              AccessibilityNodeInfo.AccessibilityAction.ACTION_SET_PROGRESS
                  .getId(),
              args);
          activity.finish();
        });
      } else {
        runOnMainSync(() -> find(root, "Load catalog").performClick());
        boolean[] progress = {false};
        for (int i = 0; i < 20 && !progress[0]; i++) {
          Thread.sleep(50);
          runOnMainSync(() -> progress[0] = hasProgress(root));
        }
        require(progress[0], "Worker progress missing");
        runOnMainSync(() -> find(root, "Cancel request").performClick());
        waitForIdleSync();
        runOnMainSync(() -> {
          require(find(root, "Request cancelled. Existing records retained.") !=
                      null,
                  "Cancel missing");
          find(root, "Load catalog").performClick();
          ((Switch)find(root, "Mount catalog")).setChecked(false);
          require(find(root, "Load catalog") == null,
                  "Catalog did not unmount");
          ((Switch)find(root, "Mount catalog")).setChecked(true);
          find(root, "Load catalog").performClick();
        });
        boolean[] loaded = {false};
        for (int i = 0; i < 40 && !loaded[0]; i++) {
          Thread.sleep(50);
          runOnMainSync(
              () -> loaded[0] = find(root, "Loaded 1000 records.") != null);
        }
        require(loaded[0], "Worker wake did not update native controls");
        runOnMainSync(() -> {
          find(root, "Load catalog").performClick();
          activity.finish();
        });
      }
      waitForIdleSync();
      Thread.sleep(300);
      waitForIdleSync();
      result.putString("stream", "Eidos integration PASS");
      finish(Activity.RESULT_OK, result);
    } catch (Throwable error) {
      result.putString("stream", "FAIL " + error);
      finish(Activity.RESULT_CANCELED, result);
    }
  }
}
