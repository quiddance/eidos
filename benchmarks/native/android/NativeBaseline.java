package dev.eidos.bench;
import android.content.Context;
import android.graphics.*;
import android.view.View;
import android.widget.*;
import java.util.*;
import org.json.*;

/** Independent native controls and direct Android Canvas; no Eidos calls. */
public final class NativeBaseline {
  static String caption(int i, boolean expanded) {
    StringBuilder text = new StringBuilder("Row " + i + ": ");
    for (int n = 0; n < i % 4 + 1 + (expanded ? 8 : 0); n++)
      text.append("Variable height native row. ");
    return text.toString();
  }
  static final class Heights {
    final int count;
    final HashMap<Integer, Double> tree = new HashMap<>(), measured =
                                                               new HashMap<>();
    Heights(int count) { this.count = count; }
    double prefix(int n) {
      double v = n * 48.;
      while (n > 0) {
        v += tree.getOrDefault(n, 0.);
        n -= n & -n;
      }
      return v;
    }
    int index(double offset) {
      int index = 0;
      double sum = 0;
      for (int bit = Integer.highestOneBit(count); bit > 0; bit >>= 1) {
        int next = index + bit;
        if (next <= count) {
          double value = bit * 48. + tree.getOrDefault(next, 0.);
          if (sum + value <= offset) {
            index = next;
            sum += value;
          }
        }
      }
      return Math.min(index, count - 1);
    }
    boolean set(int i, double value) {
      double delta = value - measured.getOrDefault(i, 48.);
      measured.put(i, value);
      if (Math.abs(delta) < .01)
        return false;
      for (int j = i + 1; j <= count; j += j & -j)
        tree.put(j, tree.getOrDefault(j, 0.) + delta);
      return true;
    }
    void reset() {
      tree.clear();
      measured.clear();
    }
  }
  static final class Row {
    final FrameLayout box, padded;
    final TextView label;
    Row(Context context, String text) {
      box = new FrameLayout(context);
      padded = new FrameLayout(context);
      box.addView(padded);
      label = new TextView(context);
      label.setText(text);
      label.setTextSize(14);
      padded.addView(label);
    }
  }
  static final class ListCase {
    final Context context;
    final FrameLayout root;
    final Heights heights;
    final HashMap<Integer, Row> rows = new HashMap<>();
    final HashSet<Integer> dirty = new HashSet<>();
    final float density;
    double offset;
    int width = 360, expanded = -1, maxMounted;
    boolean expandedValue;
    ListCase(Context context, int count) {
      this.context = context;
      root = new FrameLayout(context);
      heights = new Heights(count);
      density = context.getResources().getDisplayMetrics().density;
    }
    double measure(Row row) {
      row.label.measure(
          View.MeasureSpec.makeMeasureSpec(Math.round((width - 8) * density),
                                           View.MeasureSpec.AT_MOST),
          View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED));
      return row.label.getMeasuredHeight() / density + 8;
    }
    void layout() {
      offset = Math.min(Math.max(0, offset),
                        Math.max(0, heights.prefix(heights.count) - 480));
      int anchor = heights.index(offset);
      double inside = offset - heights.prefix(anchor);
      for (int pass = 0; pass < 16; pass++) {
        int first = Math.max(0, heights.index(offset) - 2),
            last = Math.min(heights.count, heights.index(offset + 480) + 3);
        Iterator<Map.Entry<Integer, Row>> it = rows.entrySet().iterator();
        while (it.hasNext()) {
          Map.Entry<Integer, Row> e = it.next();
          if (e.getKey() < first || e.getKey() >= last) {
            root.removeView(e.getValue().box);
            it.remove();
          }
        }
        boolean changed = false;
        for (int i = first; i < last; i++) {
          Row row = rows.get(i);
          if (row == null) {
            row = new Row(context, caption(i, i == expanded && expandedValue));
            rows.put(i, row);
            root.addView(row.box);
          }
          if (!heights.measured.containsKey(i) || dirty.remove(i))
            changed = heights.set(i, measure(row)) || changed;
        }
        maxMounted = Math.max(maxMounted, rows.size());
        offset = heights.prefix(anchor) + inside;
        if (!changed)
          break;
      }
      for (Map.Entry<Integer, Row> e : rows.entrySet()) {
        int i = e.getKey();
        Row row = e.getValue();
        int y = Math.round((float)(heights.prefix(i) - offset) * density),
            h = Math.round(heights.measured.getOrDefault(i, 48.).floatValue() *
                           density),
            w = Math.round(width * density), pad = Math.round(4 * density);
        FrameLayout.LayoutParams bp = new FrameLayout.LayoutParams(w, h);
        bp.topMargin = y;
        row.box.setLayoutParams(bp);
        row.padded.setLayoutParams(new FrameLayout.LayoutParams(w, h));
        FrameLayout.LayoutParams lp =
            new FrameLayout.LayoutParams(w - pad * 2, h - pad * 2);
        lp.leftMargin = pad;
        lp.topMargin = pad;
        row.label.setLayoutParams(lp);
      }
      root.measure(View.MeasureSpec.makeMeasureSpec(Math.round(width * density),
                                                    View.MeasureSpec.EXACTLY),
                   View.MeasureSpec.makeMeasureSpec(Math.round(480 * density),
                                                    View.MeasureSpec.EXACTLY));
      root.layout(0, 0, Math.round(width * density), Math.round(480 * density));
    }
    void step(int op, int sample) {
      if (op == 0)
        offset += 80;
      if (op == 1)
        offset = heights.prefix(
            (int)(heights.count * (sample % 2 == 1 ? .25 : .75)));
      if (op == 2) {
        int i = heights.index(offset);
        if (expanded != i) {
          expanded = i;
          expandedValue = false;
        }
        expandedValue = !expandedValue;
        Row row = rows.get(i);
        if (row != null)
          row.label.setText(caption(i, expandedValue));
        dirty.add(i);
      }
      if (op == 3) {
        int anchor = heights.index(offset);
        double inside = offset - heights.prefix(anchor);
        width = sample % 2 == 1 ? 360 : 240;
        heights.reset();
        offset = heights.prefix(anchor) + inside;
      }
      layout();
    }
  }
  static void paint(Canvas canvas, Paint paint, Path path, int groups,
                    int phase) {
    int save = canvas.save();
    canvas.drawColor(Color.WHITE);
    canvas.clipRect(0, 0, 800, 600);
    canvas.translate(phase % 2, 0);
    for (int i = 0; i < groups; i++) {
      float x = i % 20 * 40, y = i / 20 % 15 * 40;
      paint.setStyle(Paint.Style.FILL);
      paint.setColor(0xa62659b3);
      canvas.drawRect(x, y, x + 30, y + 20, paint);
      paint.setColor(0xb3cc331a);
      canvas.drawOval(x + 10, y + 9, x + 30, y + 21, paint);
      path.reset();
      path.moveTo(x, y + 30);
      path.cubicTo(x + 10, y, x + 20, y + 40, x + 30, y + 10);
      paint.setStyle(Paint.Style.STROKE);
      paint.setStrokeWidth(2);
      paint.setColor(0xff1a9933);
      canvas.drawPath(path, paint);
      paint.setStyle(Paint.Style.FILL);
      paint.setColor(Color.BLACK);
      paint.setTextSize(14);
      canvas.drawText("Row", x, y + 22 - paint.ascent(), paint);
    }
    canvas.restoreToCount(save);
  }
  public static void paintForComparison(Canvas canvas, int count, int phase) {
    paint(canvas, new Paint(Paint.ANTI_ALIAS_FLAG), new Path(), count, phase);
  }
  interface Step {
    void run(int sample);
  }
  static JSONArray samples(Step step) {
    JSONArray values = new JSONArray();
    for (int i = 0; i < 220; i++) {
      long start = System.nanoTime();
      step.run(i);
      long time = System.nanoTime() - start;
      if (i >= 20)
        values.put(time);
    }
    return values;
  }
  public static JSONObject run(Context context) throws JSONException {
    JSONArray lists = new JSONArray(), drawing = new JSONArray();
    for (int count : new int[] {1000, 100000, 1000000})
      for (int op = 0; op < 4; op++) {
        ListCase list = new ListCase(context, count);
        list.layout();
        final int operation = op;
        JSONArray raw = samples(i -> list.step(operation, i));
        lists.put(
            new JSONObject()
                .put("records", count)
                .put("operation",
                     new String[] {"forward", "jump", "expand", "resize"}[op])
                .put("viewport", new JSONArray(new int[] {list.width, 480}))
                .put("max_mounted_rows", list.maxMounted)
                .put("max_mounted_controls", list.maxMounted)
                .put("max_native_views", list.maxMounted * 3 + 1)
                .put("raw", raw));
      }
    Bitmap bitmap = Bitmap.createBitmap(800, 600, Bitmap.Config.ARGB_8888);
    Canvas canvas = new Canvas(bitmap);
    Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    Path path = new Path();
    for (int count : new int[] {100, 1000, 10000})
      drawing.put(
          new JSONObject()
              .put("groups", count)
              .put("draw_ops", count * 4)
              .put("bitmap", new JSONArray(new int[] {800, 600}))
              .put("raw", samples(i -> paint(canvas, paint, path, count, i))));
    bitmap.recycle();
    return new JSONObject()
        .put("implementation", "handwritten-android-native")
        .put("unit", "ns")
        .put("warmup", 20)
        .put("samples", 200)
        .put("presentation_measured", false)
        .put("density", context.getResources().getDisplayMetrics().density)
        .put("scaled_density",
             context.getResources().getDisplayMetrics().scaledDensity)
        .put("list", lists)
        .put("drawing", drawing);
  }
}
