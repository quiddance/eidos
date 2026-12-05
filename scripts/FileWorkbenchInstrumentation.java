package dev.eidos;

import android.app.Activity;
import android.app.Instrumentation;
import android.content.Intent;
import android.os.Bundle;
import android.view.View;
import android.view.ViewGroup;
import android.widget.EditText;
import android.widget.TextView;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;

public final class FileWorkbenchInstrumentation extends Instrumentation {
  private Activity activity;
  private EidosViewHost host;
  private long app;
  private static native byte[] capture(long app, int kind);
  private static void require(boolean value) { if (!value) throw new AssertionError("File Workbench contract failed"); }
  private View find(View view, String text, boolean input) {
    if (input && view instanceof EditText && text.contentEquals(((EditText)view).getHint())) return view;
    if (!input && view instanceof TextView && text.contentEquals(((TextView)view).getText())) return view;
    if (view instanceof ViewGroup)
      for (int i = 0; i < ((ViewGroup)view).getChildCount(); i++) {
        View found = find(((ViewGroup)view).getChildAt(i), text, input);
        if (found != null) return found;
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
  private void click(String title) { require(find(host.root(), title, false).performClick()); }
  private void edit(String value) { ((EditText)find(host.root(), "Export filename", true)).setText(value); }
  private byte[] request(String title, int kind) throws Exception {
    Field pumping = EidosViewHost.class.getDeclaredField("pumping"); pumping.setAccessible(true);
    pumping.setBoolean(host, true);
    try { click(title); return capture(app, kind); }
    finally { pumping.setBoolean(host, false); }
  }
  private void inject(int id, int status, byte[] payload) throws Exception {
    Method result = EidosViewHost.class.getDeclaredMethod("serviceResult", long.class, int.class, int.class, byte[].class);
    result.setAccessible(true); result.invoke(host, app, id, status, payload); host.drain();
  }
  @Override public void onCreate(Bundle args) { super.onCreate(args); start(); }
  @Override public void onStart() {
    Bundle output = new Bundle();
    java.util.concurrent.atomic.AtomicReference<Throwable> failure = new java.util.concurrent.atomic.AtomicReference<>();
    try {
      Intent intent = new Intent().setClassName(getTargetContext().getPackageName(), "dev.eidos.EidosHost").addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
      activity = startActivitySync(intent); waitForIdleSync();
      FileDialogsCheck.run();
      runOnMainSync(() -> {
        try {
          host = ((EidosHost)activity).getViewHost();
          Field pointer = EidosViewHost.class.getDeclaredField("app"); pointer.setAccessible(true); app = pointer.getLong(host);
          FileDialogsCheck.lifecycle(activity);
          edit("invalid/name"); click("Export file"); require(contains(host.root(), "export requires a portable file basename"));
          edit("owned.bin");
          byte[] captured = request("Open file", 7);
          ByteBuffer open = ByteBuffer.wrap(captured).order(ByteOrder.LITTLE_ENDIAN);
          int id = open.getInt(); require(open.getInt() == 1024 * 1024 && !open.hasRemaining());
          byte[] name = "owned.bin".getBytes(StandardCharsets.UTF_8), content = {0, -1, 42};
          byte[] payload = ByteBuffer.allocate(4 + name.length + content.length).order(ByteOrder.LITTLE_ENDIAN)
              .putInt(name.length).put(name).put(content).array();
          inject(id, 0, payload);
          require(contains(host.root(), "Opened 3 bytes.") && contains(host.root(), "owned.bin: 3 bytes") && contains(host.root(), "00 ff 2a"));
          ByteBuffer export = ByteBuffer.wrap(request("Export file", 8)).order(ByteOrder.LITTLE_ENDIAN);
          id = export.getInt(); int size = export.getInt(); byte[] actualName = new byte[size]; export.get(actualName);
          byte[] actualContent = new byte[export.remaining()]; export.get(actualContent);
          require(Arrays.equals(name, actualName) && Arrays.equals(content, actualContent));
          inject(id, 2, new byte[0]); require(contains(host.root(), "Cancelled"));
          request("Open file", 7);
          require(host.close() == null);
        } catch (Throwable error) { failure.set(error); }
      });
      if (failure.get() != null) throw new AssertionError(failure.get());
      output.putString("result", "Eidos files PASS: real Rust UI callbacks; injected native results; owned I/O, cancellation, lifecycle; picker selection unverified");
      finish(-1, output);
    } catch (Throwable error) {
      output.putString("error", error.toString()); finish(0, output);
    } finally {
      if (activity != null) runOnMainSync(() -> activity.finish());
    }
  }
}
