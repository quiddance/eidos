package dev.eidos.test;
import android.app.Activity;
import android.app.Instrumentation;
import android.content.Intent;
import android.graphics.Outline;
import android.os.Bundle;
import android.util.TypedValue;
import android.view.View;
import android.view.ViewGroup;
import android.widget.*;
import java.util.ArrayList;
public final class AppearanceInstrumentation extends Instrumentation {
  @Override
  public void onCreate(Bundle args) {
    super.onCreate(args);
    start();
  }
  private void collect(View v, ArrayList<View> all) {
    all.add(v);
    if (v instanceof ViewGroup) {
      ViewGroup group = (ViewGroup)v;
      for (int i = 0; i < group.getChildCount(); i++)
        collect(group.getChildAt(i), all);
    }
  }
  private ArrayList<View> all(Activity a) {
    ArrayList<View> all = new ArrayList<>();
    collect(a.getWindow().getDecorView(), all);
    return all;
  }
  private TextView text(Activity a, String label) {
    for (View v : all(a))
      if (v instanceof TextView && label.contentEquals(((TextView)v).getText()))
        return (TextView)v;
    throw new AssertionError("Missing " + label);
  }
  private void require(boolean ok, String message) {
    if (!ok)
      throw new AssertionError(message);
  }
  private void near(float actual, float expected, String message) {
    require(Math.abs(actual - expected) < 0.05,
            message + ": " + actual + " != " + expected);
  }
  @Override
  public void onStart() {
    Bundle result = new Bundle();
    try {
      Activity a = startActivitySync(
          new Intent()
              .setClassName(getTargetContext().getPackageName(),
                            "dev.eidos.EidosHost")
              .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
      waitForIdleSync();
      runOnMainSync(() -> {
        float density = a.getResources().getDisplayMetrics().density;
        Button button = (Button)text(a, "Preview action");
        EditText input = (EditText)text(a, "Native controls");
        near(button.getTextSize(),
             TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, 20,
                                       a.getResources().getDisplayMetrics()),
             "Shared button font");
        near(input.getTextSize(),
             TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, 18,
                                       a.getResources().getDisplayMetrics()),
             "Shared input font");
        near(button.getAlpha(), .9f, "Shared opacity");
        near(button.getElevation() / density, 4, "Android elevation");
        require(button.getCurrentTextColor() == 0xffffffff,
                "Shared foreground");
        Outline outline = new Outline();
        button.getOutlineProvider().getOutline(button, outline);
        near(outline.getRadius() / density, 10, "Shared radius");
        require(button.getClipToOutline(), "Radius clips native content");
        button.performClick();
        text(a, "Preview clicks: 1");
        ((Switch)text(a, "Enable preview button")).setChecked(false);
        require(!button.isEnabled(), "Shared disabled");
        button.performClick();
        text(a, "Preview clicks: 1");
        input.setText("Theme 🦀 state");
        text(a, "Use native defaults").performClick();
        require(text(a, "Preview action") == button &&
                    text(a, "Theme 🦀 state") == input,
                "Appearance preserves native identity and text");
        near(button.getAlpha(), 1, "Opacity reset");
        near(button.getElevation(), 0, "Disabled native elevation restored");
        require(!button.getClipToOutline(), "Radius reset");
        near(button.getTextSize(), text(a, "Use native defaults").getTextSize(),
             "Native font reset");
        require(!button.isEnabled(), "Independent enabled state retained");
        ((Switch)text(a, "Enable preview button")).setChecked(true);
        button.performClick();
        text(a, "Preview clicks: 2");
        ((Switch)text(a, "Custom theme")).setChecked(true);
        near(button.getTextSize(),
             TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, 20,
                                       a.getResources().getDisplayMetrics()),
             "Style reapplied");
        near(button.getAlpha(), .9f, "Opacity reapplied");
      });
      result.putString(
          "stream", "Eidos appearance PASS: native "
                        +
                        "fonts/colors/radius/opacity/elevation/enabled, reset "
                        + "and reapply, identity and Unicode state retention");
      finish(Activity.RESULT_OK, result);
    } catch (Throwable e) {
      result.putString("stream", "Eidos appearance FAIL: " + e);
      finish(Activity.RESULT_CANCELED, result);
    }
  }
}
