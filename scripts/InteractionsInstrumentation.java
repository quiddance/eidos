package dev.eidos;
import android.app.*;
import android.content.Intent;
import android.os.*;
import android.view.*;
import android.widget.TextView;
import java.nio.*;
import java.util.*;
import java.util.concurrent.atomic.AtomicReference;

/**
 * Owned MotionEvent dispatch through the production canvas, forwarding every event to real Rust.
 */
public final class InteractionsInstrumentation extends Instrumentation {
  Activity activity;
  EidosViewHost host;
  NativeCanvas canvas;
  int stage;
  long down;
  final ArrayList<byte[]> pointers = new ArrayList<>(), gestures = new ArrayList<>();
  void require(boolean value, String message) {
    if (!value)
      throw new AssertionError(message);
  }
  void step(Runnable body) {
    stage++;
    AtomicReference<Throwable> error = new AtomicReference<>();
    runOnMainSync(() -> {
      try {
        body.run();
      } catch (Throwable t) {
        error.set(t);
      }
    });
    waitForIdleSync();
    if (error.get() != null)
      throw new AssertionError("stage " + stage, error.get());
  }
  NativeCanvas canvas(View view) {
    if (view instanceof NativeCanvas)
      return (NativeCanvas) view;
    if (view instanceof ViewGroup)
      for (int i = 0; i < ((ViewGroup) view).getChildCount(); i++) {
        NativeCanvas result = canvas(((ViewGroup) view).getChildAt(i));
        if (result != null)
          return result;
      }
    return null;
  }
  boolean text(View view, String expected) {
    if (view instanceof TextView && expected.contentEquals(((TextView) view).getText()))
      return true;
    if (view instanceof ViewGroup)
      for (int i = 0; i < ((ViewGroup) view).getChildCount(); i++)
        if (text(((ViewGroup) view).getChildAt(i), expected))
          return true;
    return false;
  }
  void motion(int action, int[] ids, float[] xs, float[] ys) {
    MotionEvent.PointerProperties[] properties = new MotionEvent.PointerProperties[ids.length];
    MotionEvent.PointerCoords[] points = new MotionEvent.PointerCoords[ids.length];
    for (int i = 0; i < ids.length; i++) {
      properties[i] = new MotionEvent.PointerProperties();
      properties[i].id = ids[i];
      properties[i].toolType = MotionEvent.TOOL_TYPE_FINGER;
      points[i] = new MotionEvent.PointerCoords();
      points[i].x = xs[i];
      points[i].y = ys[i];
      points[i].pressure = 1;
      points[i].size = 1;
    }
    MotionEvent event = MotionEvent.obtain(down, SystemClock.uptimeMillis(), action, ids.length,
        properties, points, 0, 0, 1, 1, 0, 0, InputDevice.SOURCE_TOUCHSCREEN, 0);
    try {
      require(canvas.dispatchTouchEvent(event), "native canvas accepts owned touch");
    } finally {
      event.recycle();
    }
  }
  int phase(byte[] bytes) {
    return ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN).getInt(8);
  }
  long contact(byte[] bytes) {
    return ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN).getLong(16);
  }
  @Override
  public void onCreate(Bundle arguments) {
    super.onCreate(arguments);
    start();
  }
  @Override
  public void onStart() {
    Bundle result = new Bundle();
    try {
      activity = startActivitySync(
          new Intent(getTargetContext(), EidosHost.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
      step(() -> {
        host = ((EidosHost) activity).getViewHost();
        canvas = canvas(host.root());
        require(canvas != null && canvas.getWidth() > 0 && canvas.getHeight() > 0,
            "laid-out real Interaction Lab canvas");
        NativeCanvasInput.Sink original = canvas.input.sink;
        canvas.input.sink = (channel, bytes) -> {
          (channel == 0 ? pointers : gestures).add(bytes.clone());
          original.send(channel, bytes);
        };
        down = SystemClock.uptimeMillis();
      });
      step(()
               -> motion(MotionEvent.ACTION_DOWN, new int[] {7},
                   new float[] {canvas.getWidth() / 2f}, new float[] {canvas.getHeight() / 2f}));
      step(() -> require(text(host.root(), "Active contacts: 1"), "real Rust first contact"));
      step(()
               -> motion(
                   MotionEvent.ACTION_POINTER_DOWN | (1 << MotionEvent.ACTION_POINTER_INDEX_SHIFT),
                   new int[] {7, 19},
                   new float[] {canvas.getWidth() / 2f, canvas.getWidth() / 2f + 20},
                   new float[] {canvas.getHeight() / 2f, canvas.getHeight() / 2f}));
      step(() -> require(text(host.root(), "Active contacts: 2"), "real Rust second contact"));
      step(()
               -> motion(
                   MotionEvent.ACTION_POINTER_DOWN | (2 << MotionEvent.ACTION_POINTER_INDEX_SHIFT),
                   new int[] {7, 19, 23},
                   new float[] {canvas.getWidth() / 2f, canvas.getWidth() / 2f + 20,
                       canvas.getWidth() / 2f + 40},
                   new float[] {
                       canvas.getHeight() / 2f, canvas.getHeight() / 2f, canvas.getHeight() / 2f}));
      step(()
               -> motion(
                   MotionEvent.ACTION_POINTER_UP | (2 << MotionEvent.ACTION_POINTER_INDEX_SHIFT),
                   new int[] {7, 19, 23},
                   new float[] {canvas.getWidth() / 2f, canvas.getWidth() / 2f + 20,
                       canvas.getWidth() / 2f + 40},
                   new float[] {
                       canvas.getHeight() / 2f, canvas.getHeight() / 2f, canvas.getHeight() / 2f}));
      step(()
               -> require(gestures.stream().noneMatch(b -> {
        ByteBuffer d = ByteBuffer.wrap(b).order(ByteOrder.LITTLE_ENDIAN);
        return d.getInt(16) == 3 && d.getInt(20) >= 2;
      }),
                   "third finger does not end stable rotation pair"));
      step(()
               -> motion(
                   MotionEvent.ACTION_POINTER_UP | (1 << MotionEvent.ACTION_POINTER_INDEX_SHIFT),
                   new int[] {7, 19},
                   new float[] {canvas.getWidth() / 2f, canvas.getWidth() / 2f + 20},
                   new float[] {canvas.getHeight() / 2f, canvas.getHeight() / 2f}));
      step(() -> {
        require(text(host.root(), "Active contacts: 1"), "one contact survives other lift");
        canvas.setEnabled(false);
      });
      step(() -> {
        require(text(host.root(), "Active contacts: 0"), "disable cancels real Rust stream");
        require(pointers.stream().anyMatch(b -> phase(b) == 3 && contact(b) == 7),
            "stable pointer ID receives cancellation");
      });
      int before = gestures.size();
      SystemClock.sleep(ViewConfiguration.getLongPressTimeout() + 100);
      step(() -> {
        require(
            gestures.size() == before, "disabled cancellation retires pending long-press timer");
        canvas.setEnabled(true);
        down = SystemClock.uptimeMillis();
        gestures.clear();
        motion(MotionEvent.ACTION_DOWN, new int[] {31}, new float[] {canvas.getWidth() / 2f},
            new float[] {canvas.getHeight() / 2f});
      });
      step(()
               -> motion(MotionEvent.ACTION_MOVE, new int[] {31},
                   new float[] {canvas.getWidth() / 2f + 100},
                   new float[] {canvas.getHeight() / 2f}));
      step(()
               -> motion(MotionEvent.ACTION_UP, new int[] {31},
                   new float[] {canvas.getWidth() / 2f + 100},
                   new float[] {canvas.getHeight() / 2f}));
      step(() -> {
        byte[] last = null;
        for (byte[] b : gestures) {
          ByteBuffer d = ByteBuffer.wrap(b).order(ByteOrder.LITTLE_ENDIAN);
          if (d.getInt(16) == 1 && d.getInt(20) == 2)
            last = b;
        }
        require(
            last != null && ByteBuffer.wrap(last).order(ByteOrder.LITTLE_ENDIAN).getFloat(32) > 0,
            "native pan end preserves cumulative translation");
        require(host.close() == null, "owned host teardown");
        activity.finish();
      });
      result.putString("stream",
          "Eidos interactions PASS: native multi-pointer dispatch, real Rust state, stable IDs and "
          + "disabled cancellation; physical touch not claimed\n");
      finish(-1, result);
    } catch (Throwable error) {
      result.putString("stream",
          "Eidos interactions FAIL stage " + stage + "\n"
              + android.util.Log.getStackTraceString(error));
      runOnMainSync(() -> {
        if (host != null)
          host.close();
        if (activity != null)
          activity.finish();
      });
      finish(0, result);
    }
  }
}
