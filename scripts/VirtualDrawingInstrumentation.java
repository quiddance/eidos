package dev.eidos.test;
import android.app.*;
import android.content.Intent;
import android.os.*;
import android.view.*;
import android.widget.*;
import java.util.ArrayList;

public final class VirtualDrawingInstrumentation extends Instrumentation {
  @Override
  public void onCreate(Bundle args) {
    super.onCreate(args);
    start();
  }
  ArrayList<View> all(Activity app) {
    ArrayList<View> out = new ArrayList<>();
    collect(app.getWindow().getDecorView(), out);
    return out;
  }
  void collect(View v, ArrayList<View> out) {
    out.add(v);
    if (v instanceof ViewGroup)
      for (int i = 0; i < ((ViewGroup)v).getChildCount(); i++)
        collect(((ViewGroup)v).getChildAt(i), out);
  }
  void require(boolean value, String message) {
    if (!value)
      throw new AssertionError(message);
  }
  Button button(Activity app, String title) {
    for (View v : all(app))
      if (v instanceof Button && title.contentEquals(((Button)v).getText()))
        return (Button)v;
    throw new AssertionError(title);
  }
  void input(Activity app, String label, String text) {
    for (View v : all(app))
      if (v instanceof EditText &&
          label.contentEquals(((EditText)v).getHint())) {
        ((EditText)v).setText(text);
        return;
      }
    throw new AssertionError(label);
  }
  Switch toggle(Activity app, String title) {
    for (View v : all(app))
      if (v instanceof Switch && title.contentEquals(((Switch)v).getText()))
        return (Switch)v;
    throw new AssertionError(title);
  }
  boolean prefix(Activity app, String text) {
    for (View v : all(app))
      if (v instanceof TextView &&
          ((TextView)v).getText().toString().startsWith(text))
        return true;
    return false;
  }
  ScrollView list(Activity app) {
    for (View v : all(app))
      if (v instanceof ScrollView)
        return (ScrollView)v;
    throw new AssertionError("Missing list");
  }
  float[] logicalFrame(Activity app, View view) {
    try {
      java.lang.reflect.Field nodesField =
          app.getClass().getDeclaredField("nodes");
      nodesField.setAccessible(true);
      java.util.Map<?,?> nodes=(java.util.Map<?,?>)nodesField.get(app);
      for (Object node : nodes.values()) {
        java.lang.reflect.Field nativeView =
            node.getClass().getDeclaredField("view");
        nativeView.setAccessible(true);
        if (nativeView.get(node) == view) {
          java.lang.reflect.Field y = node.getClass().getDeclaredField("y"),
                                  height = node.getClass().getDeclaredField(
                                      "height");
          y.setAccessible(true);
          height.setAccessible(true);
          return new float[] {y.getFloat(node), height.getFloat(node)};
        }
      }
      throw new AssertionError("Missing native node geometry");
    } catch (ReflectiveOperationException error) {
      throw new AssertionError(error);
    }
  }
  void validateRows(Activity app) {
    ViewGroup rows = (ViewGroup)list(app).getChildAt(0);
    int tolerance =
        (int)Math.ceil(app.getResources().getDisplayMetrics().density) + 1;
    ArrayList<View> ordered = new ArrayList<>();
    for (int i = 0; i < rows.getChildCount(); i++)
      ordered.add(rows.getChildAt(i));
    java.util.Collections.sort(
        ordered, (a, b) -> Integer.compare(a.getTop(), b.getTop()));
    long bottom = Long.MIN_VALUE / 2;
    long previousInkBottom = Long.MIN_VALUE / 2;
    for (View row : ordered) {
      require(row.getTop() >= bottom - tolerance,
              "Adjacent native virtual rows overlap top=" + row.getTop() +
                  " previousBottom=" + bottom + " layoutTop=" +
                  ((FrameLayout.LayoutParams)row.getLayoutParams()).topMargin +
                  " layoutHeight=" + row.getLayoutParams().height);
      bottom = row.getBottom();
      float[] logicalRow = logicalFrame(app, row);
      ViewGroup group = (ViewGroup)row;
      int firstInk = Integer.MAX_VALUE, lastInk = Integer.MIN_VALUE;
      for (int i = 0; i < group.getChildCount(); i++) {
        View child = group.getChildAt(i);
        float[] logicalChild = logicalFrame(app, child);
        require(logicalChild[0] + logicalChild[1] <=
                    logicalRow[0] + logicalRow[1] + 1.01f,
                "Logical child exceeds row beyond rounding bound");
        if (row == ordered.get(0))
          android.util.Log.i("EidosGeometry",
                             "row=" + logicalRow[0] + "," + logicalRow[1] +
                                 " child=" + logicalChild[0] + "," +
                                 logicalChild[1] +
                                 " nativeTop=" + child.getTop() +
                                 " nativeHeight=" + child.getHeight() +
                                 " parentHeight=" + row.getHeight());
        require(
            child.getTop() >= -1 &&
                child.getBottom() <= row.getHeight() + tolerance,
            "Native child exceeds measured row child=" + child.getTag() +
                " top=" + child.getTop() + " bottom=" + child.getBottom() +
                " rowHeight=" + row.getHeight() + " requestedRow=" +
                row.getLayoutParams().height + " requestedChildTop=" +
                ((FrameLayout.LayoutParams)child.getLayoutParams()).topMargin +
                " requestedChildHeight=" + child.getLayoutParams().height);
        if (child instanceof TextView &&
            ((TextView)child).getLayout() != null) {
          TextView text = (TextView)child;
          int inkTop =
              row.getTop() + child.getTop() + text.getCompoundPaddingTop();
          int inkBottom = inkTop + text.getLayout().getHeight();
          firstInk = Math.min(firstInk, inkTop);
          lastInk = Math.max(lastInk, inkBottom);
          require(child.getTop() + text.getCompoundPaddingTop() +
                          text.getLayout().getHeight() <=
                      row.getHeight() + 1,
                  "Native visible text exceeds its row");
          require(text.getLayout().getHeight() + text.getCompoundPaddingTop() +
                          text.getCompoundPaddingBottom() <=
                      text.getHeight() + 1,
                  "Native wrapped text exceeds allocated height");
        }
      }
      require(firstInk >= previousInkBottom - 1,
              "Visible text from adjacent rows overlaps");
      previousInkBottom = lastInk;
    }
  }
  double offset(ScrollView view) {
    try {
      java.lang.reflect.Field field =
          view.getClass().getDeclaredField("offset");
      field.setAccessible(true);
      return field.getDouble(view);
    } catch (Exception error) {
      throw new AssertionError(error);
    }
  }
  void pan(Activity app) {
    final ScrollView[] target = new ScrollView[1];
    final double[] before = new double[1];
    runOnMainSync(() -> {
      input(app, "Jump to visible index", "200000");
      button(app, "Jump").performClick();
    });
    waitForIdleSync();
    runOnMainSync(() -> {
      target[0] = list(app);
      before[0] = offset(target[0]);
    });
    long down = SystemClock.uptimeMillis();
    for (int step = 0; step <= 9; step++) {
      final int point = step;
      runOnMainSync(() -> {
        ScrollView view = target[0];
        float x = view.getWidth() * .5f,
              y = view.getHeight() * (.75f - .5f * Math.min(point, 8) / 8);
        MotionEvent event =
            MotionEvent.obtain(down, SystemClock.uptimeMillis(),
                               point == 0   ? MotionEvent.ACTION_DOWN
                               : point == 9 ? MotionEvent.ACTION_UP
                                            : MotionEvent.ACTION_MOVE,
                               x, y, 0);
        view.dispatchTouchEvent(event);
        event.recycle();
      });
      SystemClock.sleep(40);
    }
    SystemClock.sleep(1000);
    waitForIdleSync();
    runOnMainSync(() -> {
      double delta = offset(target[0]) - before[0];
      require(delta > 20 && delta < 5000,
              "Native touch logical delta " + delta);
    });
  }
  @Override
  public void onStart() {
    Bundle result = new Bundle();
    try {
      Activity app = startActivitySync(
          new Intent()
              .setClassName(getTargetContext().getPackageName(),
                            "dev.eidos.EidosHost")
              .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
      waitForIdleSync();
      if (getTargetContext().getPackageName().contains("virtualrecords")) {
        runOnMainSync(() -> validateRows(app));
        runOnMainSync(() -> {
          input(app, "Record count: 1000, 100000 or 1000000", "1000000");
          button(app, "Apply count").performClick();
          input(app, "Jump to visible index", "999999");
          button(app, "Jump").performClick();
        });
        waitForIdleSync();
        runOnMainSync(() -> {
          require(prefix(app, "Row 999999:"), "Million-record jump");
          require(all(app).size() < 250, "Bounded native controls");
          input(app, "Jump to visible index", "100");
          button(app, "Jump").performClick();
          toggle(app, "Narrow viewport (240 points)").performClick();
        });
        waitForIdleSync();
        runOnMainSync(() -> {
          require(Math.abs(list(app).getWidth() /
                               app.getResources().getDisplayMetrics().density -
                           240) < 1,
                  "Width-only native reflow");
          ViewGroup content = app.findViewById(android.R.id.content);
          View root = content.getChildAt(0);
          int original = root.getHeight(), width = root.getWidth();
          int listHeight = list(app).getHeight();
          int shorter =
              original -
              Math.round(100 * app.getResources().getDisplayMetrics().density);
          root.measure(
              View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
              View.MeasureSpec.makeMeasureSpec(shorter,
                                               View.MeasureSpec.EXACTLY));
          root.layout(0, 0, width, shorter);
          require(list(app).getHeight() < listHeight,
                  "Height change after prior scroll");
          root.measure(
              View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
              View.MeasureSpec.makeMeasureSpec(original,
                                               View.MeasureSpec.EXACTLY));
          root.layout(0, 0, width, original);
          button(app, "Expand / collapse record").performClick();
          toggle(app, "Reverse records").performClick();
          input(app, "Jump to visible index", "0");
          button(app, "Jump").performClick();
        });
        waitForIdleSync();
        runOnMainSync(() -> {
          require(prefix(app, "Row 999999:"), "Reversed keyed source");
          toggle(app, "Even records only").performClick();
          input(app, "Jump to visible index", "0");
          button(app, "Jump").performClick();
        });
        waitForIdleSync();
        runOnMainSync(() -> {
          require(prefix(app, "Row 999998:"), "Filtered keyed source");
          list(app).scrollBy(0, 160);
        });
        waitForIdleSync();
        runOnMainSync(()
                          -> require(all(app).size() < 250,
                                     "Bounded controls after native scroll"));
        pan(app);
        runOnMainSync(() -> validateRows(app));
      } else {
        runOnMainSync(() -> {
          button(app, "Next data point").performClick();
          require(prefix(app, "Month 5: revenue"), "Native accessible action");
          View canvas = null;
          for (View v : all(app))
            if (v.getClass().getName().equals("dev.eidos.NativeCanvas"))
              canvas = v;
          require(canvas != null && canvas.getHeight() > 50, "Canvas geometry");
          float scale =
              Math.min(canvas.getWidth() / 800f, canvas.getHeight() / 600f);
          float x = (canvas.getWidth() - 800 * scale) / 2 + 110 * scale,
                y = (canvas.getHeight() - 600 * scale) / 2 + 200 * scale;
          long now = SystemClock.uptimeMillis();
          MotionEvent down =
              MotionEvent.obtain(now, now, MotionEvent.ACTION_DOWN, x, y, 0);
          canvas.dispatchTouchEvent(down);
          down.recycle();
          MotionEvent up =
              MotionEvent.obtain(now, now + 1, MotionEvent.ACTION_UP, x, y, 0);
          canvas.dispatchTouchEvent(up);
          up.recycle();
          require(prefix(app, "Month 2: revenue"), "Pointer fit mapping");
          toggle(app, "Interactive chart").performClick();
          input(app, "Drawing groups: 100, 1000 or 10000", "10000");
          button(app, "Apply drawing load").performClick();
          button(app, "Shift retained scene").performClick();
          require(prefix(app, "10000 retained drawing groups"),
                  "Retained large drawing");
        });
        waitForIdleSync();
      }
      runOnMainSync(() -> app.finish());
      result.putString("stream", "Eidos features PASS");
      finish(Activity.RESULT_OK, result);
    } catch (Throwable error) {
      result.putString("stream",
                       "FAIL " + android.util.Log.getStackTraceString(error));
      finish(Activity.RESULT_CANCELED, result);
    }
  }
}
