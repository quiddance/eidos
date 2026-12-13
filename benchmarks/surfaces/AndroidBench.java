package dev.eidos;

import android.app.Activity;
import android.os.Bundle;
import android.os.Handler;
import android.view.Choreographer;
import android.view.FrameMetrics;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.Locale;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

public final class AndroidBench extends Activity implements Choreographer.FrameCallback {
  static { System.loadLibrary("eidos_app"); }
  private static native long create(int kind);
  private static native long tick(int frame);
  private static native int drag(long app, int phase, int frame);

  private static final int WARMUP = 20, SAMPLES = 120;
  private static final int[] NODES = {1002, 502, 63, 204, 61, 2, 2, 103};
  private final long[] ns = new long[SAMPLES], gap = new long[SAMPLES];
  private final long[] vsync = new long[SAMPLES], durations = new long[SAMPLES];
  private int run, frame, kind, measured;
  private boolean embedded, baseline, running;
  private long previous;
  private float density;
  private FileOutputStream output;
  private Viewport viewport;
  private FrameLayout stage;
  private EditText query;
  private Button button;
  private View surface;
  private EidosViewHost host;
  private LinearLayout document;
  private final View[] keyed = new View[204];
  private View firstRow;
  private final Choreographer clock = Choreographer.getInstance();

  private int px(int dp) { return Math.round(dp * density); }
  private static int exact(int px) {
    return View.MeasureSpec.makeMeasureSpec(px, View.MeasureSpec.EXACTLY);
  }
  private void require(boolean condition, String detail) {
    if (!condition) throw new AssertionError("run " + run + " frame " + frame + ": " + detail);
  }

  // Measure at the logical density of the device. Only the outer stage is scaled.
  private final class Viewport extends ViewGroup {
    Viewport() { super(AndroidBench.this); }
    void arrange() {
      int w = px(embedded ? 1080 : 800), h = px(embedded ? 720 : 600);
      stage.measure(exact(w), exact(h));
      stage.layout(0, 0, w, h);
    }
    @Override protected void onMeasure(int w, int h) {
      setMeasuredDimension(MeasureSpec.getSize(w), MeasureSpec.getSize(h));
      stage.measure(exact(px(embedded ? 1080 : 800)), exact(px(embedded ? 720 : 600)));
    }
    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {
      arrange();
      float scale = Math.min(getWidth() / (float)stage.getWidth(), getHeight() / (float)stage.getHeight());
      stage.setPivotX(0);
      stage.setPivotY(0);
      stage.setScaleX(scale);
      stage.setScaleY(scale);
      stage.setTranslationX((getWidth() - scale * stage.getWidth()) / 2);
      stage.setTranslationY((getHeight() - scale * stage.getHeight()) / 2);
    }
  }

  private FrameLayout.LayoutParams bounds(int x, int y, int w, int h) {
    FrameLayout.LayoutParams p = new FrameLayout.LayoutParams(px(w), px(h));
    p.leftMargin = px(x);
    p.topMargin = px(y);
    return p;
  }

  private final Window.OnFrameMetricsAvailableListener metrics = (window, report, dropped) -> {
    // Exclude warmup / transition frames, and never impute missing reports.
    if (!running) return;
    int i = Arrays.binarySearch(vsync, 0, measured, report.getMetric(FrameMetrics.VSYNC_TIMESTAMP));
    if (i >= 0) durations[i] = report.getMetric(FrameMetrics.TOTAL_DURATION);
  };

  @Override protected void onCreate(Bundle saved) {
    super.onCreate(saved);
    density = getResources().getDisplayMetrics().density;
    WindowManager.LayoutParams params = getWindow().getAttributes();
    params.preferredRefreshRate = 120;
    getWindow().setAttributes(params);
    getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    viewport = new Viewport();
    stage = new FrameLayout(this);
    viewport.addView(stage);
    query = new EditText(this);
    query.setSingleLine(true);
    query.setText("Shared project");
    button = new Button(this);
    button.setText("Show all");
    setContentView(viewport);
    try {
      output = openFileOutput("results.jsonl", MODE_PRIVATE);
    } catch (IOException e) { throw new IllegalStateException(e); }
    getWindow().addOnFrameMetricsAvailableListener(metrics, new Handler(getMainLooper()));
    viewport.post(() -> { if (!isDestroyed()) prepare(); });
  }

  private ScrollView nativeList() {
    ScrollView list = new ScrollView(this);
    document = new LinearLayout(this);
    document.setOrientation(LinearLayout.VERTICAL);
    list.addView(document, ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
    for (int i = 0; i < 60; i++) {
      TextView label = new TextView(this);
      label.setText(String.format(Locale.ROOT, "Report %03d / revision 000000. The latest measurements cover layout, input handling and changes to visible rows. Each label wraps across multiple lines as the window narrows. The next sample tracks changes across all visible items.\nDetails for this entry include the sample period, the current value and the previous reading.", i));
      document.addView(label, ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
    }
    return list;
  }

  private void prepare() {
    frame = measured = 0;
    Arrays.fill(durations, 0);
    baseline = run == 16;
    embedded = run >= 8 && !baseline;
    kind = baseline ? 2 : run % 8;
    if (run == 8) {
      stage.addView(query, bounds(20, 60, 200, 44));
      stage.addView(button, bounds(20, 120, 140, 44));
    } else if (baseline) {
      stage.removeView(query);
      stage.removeView(button);
    }
    if (baseline) surface = nativeList();
    else {
      long app = create(kind);
      require(app != 0, "fixture creation failed");
      host = new EidosViewHost(this, new EidosNativeRegistry(), app);
      surface = host.root();
    }
    stage.addView(surface, bounds(embedded ? 250 : 0, embedded ? 60 : 0, 800, 600));
    if (host != null) host.lifecycle(0);
    viewport.requestLayout();
    viewport.arrange();
    // The root's first size change sends Eidos layout parameters to its children.
    surface.requestLayout();
    viewport.arrange();
    if (!baseline) {
      require(count(surface) == NODES[kind], "initial node count");
      if (kind == 3) {
        for (int i = 0; i < keyed.length; ++i) {
          keyed[i] = host.presentationView(i);
          require(keyed[i] != null, "missing keyed node");
          if (keyed[i] instanceof TextView && "Row 000".contentEquals(((TextView)keyed[i]).getText()))
            firstRow = keyed[i];
        }
        require(firstRow != null, "missing keyed witness");
      }
    }
    running = true;
    clock.postFrameCallback(this);
  }

  private int count(View view) {
    if (!(view instanceof ViewGroup)) return 0;
    ViewGroup parent = (ViewGroup)view;
    int total = parent.getChildCount();
    for (int i = 0; i < parent.getChildCount(); ++i) total += count(parent.getChildAt(i));
    return total;
  }

  @Override public void doFrame(long frameTimeNanos) {
    if (!running) return;
    long arrival = System.nanoTime(), spacing = arrival - previous;
    previous = arrival;
    int width = px(kind == 2 ? 640 + Math.abs(frame % 80 - 40) * 4 : 800);
    long start = System.nanoTime();
    if (kind == 2) {
      ViewGroup.LayoutParams params = surface.getLayoutParams();
      params.width = width;
      if (!baseline) {
        // Resizing the real host invokes its OnLayoutChangeListener and flushes
        // at the new viewport width before the parent measures the descendants.
        if (surface.getWidth() == width) host.flush();
        else surface.layout(surface.getLeft(), surface.getTop(), surface.getLeft() + width, surface.getBottom());
      }
      surface.setLayoutParams(params);
    } else {
      if (kind == 6) require(drag(host.application(), frame == 0 ? 0 : 1, frame) == 1, "pointer event");
      else tick(frame);
      host.flush();
    }
    viewport.arrange();
    long end = System.nanoTime();
    if (frame >= WARMUP) {
      ns[measured] = end - start;
      gap[measured] = spacing;
      vsync[measured++] = frameTimeNanos;
    }
    verify(width);
    if (++frame == WARMUP + SAMPLES) {
      // Keep the last mutation mounted while the renderer reports its duration.
      viewport.postDelayed(this::complete, 100);
    } else clock.postFrameCallback(this);
  }

  private void verify(int width) {
    require(surface.isAttachedToWindow() && surface.getParent() == stage &&
            surface.getWidth() == width && surface.getHeight() == px(600) &&
            surface.getLeft() == px(embedded ? 250 : 0) && surface.getTop() == px(embedded ? 60 : 0), "viewport");
    if (embedded) {
      require(stage.getChildCount() == 3 && stage.getChildAt(0) == query && stage.getChildAt(1) == button &&
              "Shared project".contentEquals(query.getText()) && "Show all".contentEquals(button.getText()) &&
              query.getRight() < surface.getLeft() && button.getRight() < surface.getLeft() &&
              query.getWidth() == px(200) && button.getHeight() == px(44), "native siblings");
    }
    if (baseline) {
      require(document.getChildCount() == 60 && document.getHeight() > px(600) &&
              document.getChildAt(59).getWidth() == width, "native document");
      return;
    }
    switch (kind) {
    case 0:
      if (frame == 0) require("001".contentEquals(((TextView)host.presentationView(2)).getText()), "sparse labels");
      break;
    case 1:
      require(Math.abs(host.presentationView(2).getAlpha() - (0.2 + 0.75 * (1 - Math.abs(frame / 120.0 - 1)))) < 0.001, "opacity");
      break;
    case 2:
      require(Math.abs(host.presentationView(3).getWidth() - width) <= 1, "paragraph width");
      break;
    case 3:
      for (int i = 0; i < keyed.length; i++) require(keyed[i] == host.presentationView(i), "keyed identity");
      if (frame == 0) require(firstRow.getTop() + ((View)firstRow.getParent()).getTop() > 0, "keyed row movement");
      break;
    case 4:
      if (frame == WARMUP) require(host.presentationView(2).getLeft() > 0, "spring movement");
      break;
    case 5:
      require(count(surface) == (frame % 2 == 0 ? 104 : 2), "mount count");
      break;
    case 6:
      NativeCanvas canvas = (NativeCanvas)host.presentationView(1);
      require(canvas.operations.length == 2 && Math.abs(canvas.arguments[8] - (148 + 135 * Math.sin(frame * 0.055f))) < 0.01, "canvas movement");
      break;
    case 7:
      if (frame == 0) require(((TextView)host.presentationView(3)).getText().toString().contains("revision 000001"), "paragraph revision");
      break;
    }
  }

  private void complete() {
    if (!running) return;
    running = false;
    require(measured == SAMPLES, "incomplete sample");
    try {
      JSONObject result = new JSONObject();
      result.put("kind", kind).put("embedded", embedded).put("native", baseline);
      result.put("ns", new JSONArray(ns)).put("gap", new JSONArray(gap));
      JSONArray frames = new JSONArray();
      for (long value : durations) if (value > 0) frames.put(value);
      result.put("frame_ns", frames).put("warmup", WARMUP).put("scale", stage.getScaleX())
          .put("density", density).put("requestedHz", 120)
          .put("displayHz", getWindowManager().getDefaultDisplay().getRefreshRate());
      output.write((result.toString() + "\n").getBytes(StandardCharsets.UTF_8));
      if (kind == 6) require(drag(host.application(), 2, frame) == 1, "pointer release");
      unmount();
      if (++run < 17) prepare();
      else {
        output.close();
        output = null;
        android.util.Log.i("EidosBench", "Complete: files/results.jsonl");
      }
    } catch (IOException | JSONException e) { throw new IllegalStateException(e); }
  }

  private void unmount() {
    if (host != null) {
      require(host.close() == null, "host close");
      host = null;
    } else if (surface != null) stage.removeView(surface);
    firstRow = null;
    Arrays.fill(keyed, null);
    surface = document = null;
  }

  @Override protected void onDestroy() {
    running = false;
    clock.removeFrameCallback(this);
    getWindow().removeOnFrameMetricsAvailableListener(metrics);
    unmount();
    if (output != null) try { output.close(); } catch (IOException e) { throw new IllegalStateException(e); }
    super.onDestroy();
  }
}
