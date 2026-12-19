package dev.eidos.test;

import android.app.Activity;
import android.app.Instrumentation;
import android.content.Intent;
import android.graphics.Rect;
import android.os.Bundle;
import android.os.SystemClock;
import android.view.MotionEvent;
import android.widget.EditText;
import android.text.Layout;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.TextView;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

public final class GalleryInstrumentation extends Instrumentation {
  private View root;
  private final StringBuilder metrics = new StringBuilder();
  private boolean clipped;

  @Override public void onCreate(Bundle args) { super.onCreate(args); start(); }

  private static TextView find(View view, String label, Class<? extends TextView> type) {
    if (!view.isShown()) return null;
    if (type.isInstance(view)
        && (label.contentEquals(((TextView)view).getText())
            || (view instanceof Button && label.equals(view.getContentDescription()))
            || (view instanceof EditText && label.equals(((EditText)view).getHint())))) return (TextView)view;
    if (view instanceof ViewGroup) {
      ViewGroup group = (ViewGroup)view;
      for (int i = 0; i < group.getChildCount(); i++) {
        TextView found = find(group.getChildAt(i), label, type);
        if (found != null) return found;
      }
    }
    return null;
  }

  private TextView required(String label, boolean button) {
    TextView view = find(root, label, button ? Button.class : TextView.class);
    if (view == null) throw new AssertionError("Missing " + label);
    return view;
  }

  private void main(Runnable action) throws Throwable {
    Throwable[] failure = {null};
    runOnMainSync(() -> {
      try { action.run(); } catch (Throwable error) { failure[0] = error; }
    });
    if (failure[0] != null) throw failure[0];
  }

  private void settle() throws InterruptedException {
    CountDownLatch frames = new CountDownLatch(1);
    root.postOnAnimation(() -> root.postOnAnimation(() -> root.postOnAnimation(frames::countDown)));
    if (!frames.await(5, TimeUnit.SECONDS)) throw new AssertionError("Gallery frame timeout");
    waitForIdleSync();
  }

  private void click(String label) throws Throwable {
    main(() -> {
      Button button = (Button)required(label, true);
      if (!button.isEnabled() || !button.performClick()) throw new AssertionError("Cannot click " + label);
    });
    settle();
  }

  private Rect bounds(View view) {
    int[] xy = new int[2];
    view.getLocationInWindow(xy);
    return new Rect(xy[0], xy[1], xy[0] + view.getWidth(), xy[1] + view.getHeight());
  }

  private void tap(int x, int y) {
    Rect area = bounds(root);
    long now = SystemClock.uptimeMillis();
    for (int action : new int[]{MotionEvent.ACTION_DOWN, MotionEvent.ACTION_UP}) {
      MotionEvent event = MotionEvent.obtain(now, now, action, x - area.left, y - area.top, 0);
      try {
        if (!root.dispatchTouchEvent(event)) throw new AssertionError("Unhandled tap at " + x + "," + y);
      } finally {
        event.recycle();
      }
    }
  }

  private Rect drawer() {
    Rect area = bounds(root);
    View panel = find(root, "Close library", Button.class);
    while (panel != null && panel != root) {
      Rect box = bounds(panel);
      if (box.left > area.left && Math.abs(box.right - area.right) <= 2
          && Math.abs(box.top - area.top) <= 2 && Math.abs(box.bottom - area.bottom) <= 2) {
        return box;
      }
      panel = (View)panel.getParent();
    }
    return null;
  }

  private void openLibrary() throws Throwable {
    main(() -> {
      TextView logo = required("Open library", true);
      if (!"Open library".equals(logo.getContentDescription()) || logo.length() != 0)
        throw new AssertionError("Expected an accessible logo button");
      Rect box = bounds(logo);
      tap(box.left + box.height() / 3, box.centerY());
    });
    long deadline = SystemClock.uptimeMillis() + 3000;
    Rect[] panel = new Rect[1];
    do {
      settle();
      main(() -> panel[0] = drawer());
    } while (panel[0] == null && SystemClock.uptimeMillis() < deadline);
    if (panel[0] == null) throw new AssertionError("No full-height right drawer after tapping the logo");
    metrics.append("Drawer ").append(panel[0]).append('\n');
  }

  private void closed() {
    if (find(root, "Close library", Button.class) != null || find(root, "Components", Button.class) != null)
      throw new AssertionError("Library still open");
    required("Open library", true);
  }

  private void search(String hint) {
    TextView field = find(root, hint, EditText.class);
    if (field == null || !field.isEnabled() || !drawer().contains(bounds(field)))
      throw new AssertionError("Missing drawer search field " + hint);
  }

  private void exerciseDrawer() throws Throwable {
    openLibrary();
    click("Design tokens");
    main(() -> search("Find a token"));
    click("Colors");
    main(() -> {
      closed();
      required("Design tokens   /   Colors", false);
    });
    openLibrary();
    click("Components");
    main(() -> search("Find a component"));
    click("Icons");
    for (boolean outside : new boolean[]{false, true}) {
      View[] preview = new View[1];
      Rect[] before = new Rect[1];
      main(() -> {
        closed();
        preview[0] = required("Remove", false);
        before[0] = bounds(preview[0]);
      });
      Runnable stable = () -> {
        if (required("Remove", false) != preview[0] || !before[0].equals(bounds(preview[0])))
          throw new AssertionError("Drawer recreated or moved the Icons preview");
      };
      openLibrary();
      main(stable);
      if (outside) {
        main(() -> tap((bounds(root).left + drawer().left) / 2, bounds(root).centerY()));
        settle();
      } else {
        click("Close library");
      }
      main(this::closed);
      main(stable);
    }
  }

  private void exerciseThemes() throws Throwable {
    click("Add");
    TextView[] original = new TextView[1];
    main(() -> original[0] = find(root, "Reserved seats", EditText.class));
    for (String name : new String[]{"Night", "Day"}) {
      click(name);
      main(() -> {
        required("Reserved seats · 3", false);
        TextView field = find(root, "Reserved seats", EditText.class);
        if (field == null || field != original[0])
          throw new AssertionError("Theme change replaced the Item field");
        boolean dark = name.equals("Night");
        int heading = required("Booking   /   Seat selector", false).getCurrentTextColor();
        if ((android.graphics.Color.luminance(heading) > 0.5) != dark ||
            (android.graphics.Color.luminance(field.getCurrentTextColor()) > 0.5) != dark)
          throw new AssertionError("Incorrect " + name + " heading or native input color");
      });
    }
  }

  private void check(String label, boolean button) {
    TextView view = required(label, button);
    Layout layout = view.getLayout();
    if (layout == null) throw new AssertionError("No text layout for " + label);
    int width = view.getWidth() - view.getCompoundPaddingLeft() - view.getCompoundPaddingRight();
    int height = view.getHeight() - view.getCompoundPaddingTop() - view.getCompoundPaddingBottom();
    int lines = layout.getLineCount();
    int omitted = 0;
    float widest = 0;
    for (int i = 0; i < lines; i++) {
      omitted += layout.getEllipsisCount(i);
      widest = Math.max(widest, layout.getLineMax(i));
    }
    int end = lines == 0 ? 0 : layout.getLineEnd(lines - 1);
    boolean fits = lines > 0 && (!button || lines == 1) && omitted == 0 && end == label.length()
        && widest <= Math.min(width, layout.getWidth()) + 1 && layout.getHeight() <= height + 1;
    clipped |= !fits;
    metrics.append(fits ? "  OK " : "  CLIPPED ").append(label)
        .append(" content=").append(width).append('x').append(height)
        .append(" layout=").append(layout.getWidth()).append('x').append(layout.getHeight())
        .append(" widest=").append(widest).append(" lines=").append(lines)
        .append(" end=").append(end).append(" omitted=").append(omitted).append('\n');
  }

  @Override public void onStart() {
    Bundle result = new Bundle();
    int status = Activity.RESULT_CANCELED;
    try {
      Intent intent = new Intent().setClassName(getTargetContext().getPackageName(), "dev.eidos.EidosHost")
          .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
      Activity activity = startActivitySync(intent);
      try {
        waitForIdleSync();
        Object host = activity.getClass().getMethod("getViewHost").invoke(activity);
        root = (View)host.getClass().getMethod("root").invoke(host);
        // Exercise the compact Gallery on foldables and tablets as well.
        main(() -> {
          int compact = Math.round(392 * root.getResources().getDisplayMetrics().density);
          if (root.getWidth() > compact) {
            ViewGroup.LayoutParams params = root.getLayoutParams();
            params.width = compact;
            root.setLayoutParams(params);
          }
        });
        settle();
        exerciseThemes();
        exerciseDrawer();
        for (String label : new String[]{"Night", "Day", "Reset",
                                         "Night", "Day", "Reset", "Night"}) {
          metrics.append("After ").append(label).append('\n');
          click(label);
          main(() -> {
            closed();
            check("System symbols", true);
            check("Reset", true);
            check("Foundations   /   Icons", false);
          });
        }
        if (clipped) throw new AssertionError("Incomplete Gallery labels");
      } finally {
        runOnMainSync(activity::finish);
      }
      metrics.append("Eidos gallery PASS\n");
      status = Activity.RESULT_OK;
    } catch (Throwable error) {
      metrics.append("Eidos gallery FAIL: ").append(error).append('\n');
    }
    result.putString("stream", metrics.toString());
    finish(status, result);
  }
}
