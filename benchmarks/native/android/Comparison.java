package dev.eidos;
import android.graphics.*;
import android.view.*;
import android.widget.*;
import dev.eidos.bench.NativeBaseline;
import java.util.*;
import org.json.*;

final class Comparison {
  static native int config(int kind, long count);
  static native int action(int operation, double value);
  static void require(boolean value, String message) {
    if (!value)
      throw new IllegalStateException(message);
  }
  static TextView label(View view) {
    if (view instanceof TextView)
      return (TextView)view;
    if (view instanceof ViewGroup)
      for (int i = 0; i < ((ViewGroup)view).getChildCount(); i++) {
        TextView text = label(((ViewGroup)view).getChildAt(i));
        if (text != null)
          return text;
      }
    return null;
  }
  static int firstVisible(NativeVirtualList list) {
    View first = null;
    for (int i = 0; i < list.rows.getChildCount(); i++) {
      View row = list.rows.getChildAt(i);
      FrameLayout.LayoutParams p =
          (FrameLayout.LayoutParams)row.getLayoutParams();
      if (p.topMargin + p.height > list.getScrollY() &&
          (first == null ||
           p.topMargin <
               ((FrameLayout.LayoutParams)first.getLayoutParams()).topMargin))
        first = row;
    }
    String text = label(first).getText().toString();
    return Integer.parseInt(text.substring(4, text.indexOf(':')));
  }
  static void settle(EidosViewHost host, int width, int height) {
    float density = host.getResources().getDisplayMetrics().density;
    View root = host.benchRoot();
    root.measure(View.MeasureSpec.makeMeasureSpec(Math.round(width * density),
                                                  View.MeasureSpec.EXACTLY),
                 View.MeasureSpec.makeMeasureSpec(Math.round(height * density),
                                                  View.MeasureSpec.EXACTLY));
    root.layout(0, 0, Math.round(width * density),
                Math.round(height * density));
    host.benchFlush();
    root.measure(View.MeasureSpec.makeMeasureSpec(Math.round(width * density),
                                                  View.MeasureSpec.EXACTLY),
                 View.MeasureSpec.makeMeasureSpec(Math.round(height * density),
                                                  View.MeasureSpec.EXACTLY));
    root.layout(0, 0, Math.round(width * density),
                Math.round(height * density));
  }
  static JSONObject runEidos(EidosViewHost host) throws Exception {
    JSONArray lists = new JSONArray(), drawings = new JSONArray();
    for (int count : new int[] {1000, 100000, 1000000})
      for (int operation = 0; operation < 4; operation++) {
        require(config(0, count) == 1, "Config failed");
        host.benchReset();
        settle(host, 360, 480);
        NativeVirtualList list = (NativeVirtualList)host.benchKind(7);
        JSONArray samples = new JSONArray();
        int maxRows = 0, width = 360;
        for (int i = 0; i < 220; i++) {
          int expanded = operation == 2 ? firstVisible(list) : 0;
          long start = System.nanoTime();
          if (operation == 0)
            host.benchScroll(list, list.offset + 80);
          if (operation == 1)
            require(action(1, count * (i % 2 == 1 ? .25 : .75)) == 1,
                    "Jump failed");
          if (operation == 2)
            require(action(2, expanded) == 1, "Expand failed");
          if (operation == 3) {
            width = i % 2 == 1 ? 360 : 240;
            require(action(3, width) == 1, "Resize failed");
          }
          host.benchFlush();
          settle(host, 360, 480);
          long elapsed = System.nanoTime() - start;
          maxRows = Math.max(maxRows, list.rows.getChildCount());
          require(maxRows < 100, "Unbounded rows");
          if (i >= 20)
            samples.put(elapsed);
        }
        lists.put(
            new JSONObject()
                .put("records", count)
                .put("operation", new String[] {"forward", "jump", "expand",
                                                "resize"}[operation])
                .put("viewport", new JSONArray(new int[] {width, 480}))
                .put("max_mounted_rows", maxRows)
                .put("max_mounted_controls", maxRows)
                .put("max_native_views", maxRows * 3 + 1)
                .put("raw", samples));
      }
    Bitmap bitmap = Bitmap.createBitmap(800, 600, Bitmap.Config.ARGB_8888);
    Canvas context = new Canvas(bitmap);
    for (int count : new int[] {100, 1000, 10000}) {
      require(config(1, count) == 1, "Config failed");
      host.benchReset();
      settle(host, 800, 600);
      NativeCanvas canvas = (NativeCanvas)host.benchKind(8);
      // The renderer fits a logical viewBox; use an exact 800x600 native bitmap
      // viewport.
      canvas.layout(0, 0, 800, 600);
      JSONArray updates = new JSONArray(), raster = new JSONArray();
      for (int i = 0; i < 220; i++) {
        long start = System.nanoTime();
        require(action(4, i % 2) == 1, "Phase failed");
        host.benchFlush();
        long elapsed = System.nanoTime() - start;
        if (i >= 20)
          updates.put(elapsed);
      }
      for (int i = 0; i < 220; i++) {
        long start = System.nanoTime();
        canvas.draw(context);
        long elapsed = System.nanoTime() - start;
        if (i >= 20)
          raster.put(elapsed);
      }
      int[] actual = new int[800 * 600];
      bitmap.getPixels(actual, 0, 800, 0, 0, 800, 600);
      NativeBaseline.paintForComparison(context, count, 1);
      int[] expected = new int[800 * 600];
      bitmap.getPixels(expected, 0, 800, 0, 0, 800, 600);
      double difference = 0;
      for (int i = 0; i < actual.length; i++)
        for (int shift = 0; shift < 32; shift += 8)
          difference += Math.abs(((actual[i] >>> shift) & 255) -
                                 ((expected[i] >>> shift) & 255));
      difference /= actual.length * 4.;
      require(difference < .5, "Bitmap parity failed " + difference);
      require(action(5, 1) == 1, "Clear drawing action failed");
      host.benchFlush();
      require(canvas.operations.length == 0,
              "Empty drawing bridge did not clear commands");
      require(action(5, 0) == 1, "Restore drawing action failed");
      host.benchFlush();
      require(canvas.operations.length > 0, "Drawing restore failed");
      drawings.put(new JSONObject()
                       .put("groups", count)
                       .put("draw_ops", count * 4)
                       .put("display_list_ops", canvas.operations.length)
                       .put("bitmap", new JSONArray(new int[] {800, 600}))
                       .put("bitmap_mean_channel_error", difference)
                       .put("update_raw", updates)
                       .put("raw", raster));
    }
    bitmap.recycle();
    return new JSONObject()
        .put("implementation", "eidos-android-native")
        .put("unit", "ns")
        .put("warmup", 20)
        .put("samples", 200)
        .put("presentation_measured", false)
        .put("list", lists)
        .put("drawing", drawings);
  }
  static void run(EidosViewHost host) {
    try {
      View root = host.benchRoot();
      if (root.getParent() instanceof ViewGroup)
        ((ViewGroup)root.getParent()).removeView(root);
      JSONObject result = new JSONObject()
                              .put("baseline", NativeBaseline.run(host))
                              .put("eidos", runEidos(host));
      java.io.File file = new java.io.File(host.getExternalFilesDir(null),
                                           "native-comparison.json");
      try (java.io.FileOutputStream out = new java.io.FileOutputStream(file)) {
        out.write(result.toString().getBytes(
            java.nio.charset.StandardCharsets.UTF_8));
      }
      android.util.Log.i("EidosBench", "PASS native comparison");
    } catch (Throwable error) {
      android.util.Log.e("EidosBench", "FAIL native comparison", error);
    }
    ((android.app.Activity)host.getBaseContext()).finish();
  }
}
