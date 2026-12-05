package dev.eidos;
import android.app.*;
import android.content.*;
import android.database.Cursor;
import android.graphics.Rect;
import android.os.*;
import android.provider.OpenableColumns;
import android.view.*;
import android.widget.TextView;
import java.io.*;
import java.nio.*;
import java.util.*;
import java.util.concurrent.atomic.AtomicReference;

/** Actual owned ContentProvider grants/readers; this does not claim an external user drag. */
public final class TransfersInstrumentation extends Instrumentation {
  Activity activity;
  EidosViewHost host;
  int stage;
  void require(boolean condition, String message) {
    if (!condition)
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
  View find(View view, String label, boolean prefix) {
    if (view instanceof TextView) {
      String text = ((TextView) view).getText().toString();
      if (prefix ? text.startsWith(label) : text.equals(label))
        return view;
    }
    if (view instanceof ViewGroup)
      for (int i = 0; i < ((ViewGroup) view).getChildCount(); i++) {
        View result = find(((ViewGroup) view).getChildAt(i), label, prefix);
        if (result != null)
          return result;
      }
    return null;
  }
  void click(String label) {
    View view = find(host.root(), label, false);
    require(view != null, "owned control " + label);
    view.performClick();
  }
  void awaitText(String prefix) {
    long deadline = SystemClock.uptimeMillis() + 5000;
    AtomicReference<Boolean> found = new AtomicReference<>(false);
    while (SystemClock.uptimeMillis() < deadline) {
      step(() -> found.set(find(host.root(), prefix, true) != null));
      if (found.get())
        return;
      SystemClock.sleep(20);
    }
    throw new AssertionError("Missing real Rust result: " + prefix);
  }
  void inject(long down, int action, float x, float y) {
    MotionEvent event = MotionEvent.obtain(down, SystemClock.uptimeMillis(), action, x, y, 0);
    event.setSource(InputDevice.SOURCE_TOUCHSCREEN);
    try {
      require(getUiAutomation().injectInputEvent(event, true), "owned app touch injection");
    } finally {
      event.recycle();
    }
  }
  void drag(boolean cancel, boolean sourceOnly) {
    Rect source = new Rect(), target = new Rect();
    step(() -> {
      require(activity.hasWindowFocus() && host.root().isAttachedToWindow(),
          "exact owned app is active before scoped input");
      View from = find(host.root(), "Drag this labeled surface", false),
           to = sourceOnly ? from : find(host.root(), "Drop text or files here", false);
      require(from != null && to != null, "owned drag surfaces");
      to.requestRectangleOnScreen(new Rect(0, 0, to.getWidth(), to.getHeight()), true);
    });
    waitForIdleSync();
    step(() -> {
      View from = find(host.root(), "Drag this labeled surface", false),
           to = sourceOnly ? from : find(host.root(), "Drop text or files here", false);
      require(from.getGlobalVisibleRect(source) && to.getGlobalVisibleRect(target),
          "both owned surfaces visible");
      require(activity.hasWindowFocus(), "focus preserved before gesture");
    });
    long down = SystemClock.uptimeMillis();
    float sx = source.exactCenterX(), sy = source.exactCenterY(), tx = target.exactCenterX(),
          ty = target.exactCenterY();
    inject(down, MotionEvent.ACTION_DOWN, sx, sy);
    SystemClock.sleep(ViewConfiguration.getLongPressTimeout() + 150);
    for (int i = 1; i <= 20; i++) {
      inject(down, MotionEvent.ACTION_MOVE, sx + (tx - sx) * i / 20, sy + (ty - sy) * i / 20);
      SystemClock.sleep(16);
    }
    inject(down, cancel ? MotionEvent.ACTION_CANCEL : MotionEvent.ACTION_UP, tx, ty);
    waitForIdleSync();
  }
  // Supplemental retained-load injection; the replacement uses the actual native drag route.
  void failedReplacementRegression() throws Exception {
    AtomicReference<NativeTransfers.Target> target = new AtomicReference<>();
    AtomicReference<NativeTransfers.Load> oldLoad = new AtomicReference<>();
    AtomicReference<NativeTransferData.Budget> budget = new AtomicReference<>();
    int[] baseline = new int[2], reserved = new int[1];
    java.util.concurrent.CountDownLatch retire = new java.util.concurrent.CountDownLatch(1);
    java.util.concurrent.CountDownLatch finished = new java.util.concurrent.CountDownLatch(1);
    AtomicReference<Throwable> workerFailure = new AtomicReference<>();
    step(() -> {
      try {
        java.lang.reflect.Field ownerField = EidosViewHost.class.getDeclaredField("transfers");
        ownerField.setAccessible(true);
        NativeTransfers transfers = (NativeTransfers) ownerField.get(host);
        java.lang.reflect.Field targetsField = NativeTransfers.class.getDeclaredField("targets");
        targetsField.setAccessible(true);
        @SuppressWarnings("unchecked")
        Map<Integer, NativeTransfers.Target> targets =
            (Map<Integer, NativeTransfers.Target>) targetsField.get(transfers);
        require(targets.size() == 1, "one real mounted drop target");
        NativeTransfers.Target current = targets.values().iterator().next();
        require(current.load == null, "previous real drop retired before budget regression");
        target.set(current);
        java.lang.reflect.Field budgetField = NativeTransfers.class.getDeclaredField("budget");
        budgetField.setAccessible(true);
        NativeTransferData.Budget accounting = (NativeTransferData.Budget) budgetField.get(transfers);
        budget.set(accounting);
        synchronized (accounting) {
          baseline[0] = accounting.retained;
          baseline[1] = accounting.loads;
          reserved[0] = 2 * NativeTransferData.LIMIT - accounting.retained;
          require(accounting.reserve(reserved[0]), "reserve remaining budget for retained old load");
          accounting.loads++;
        }
        NativeTransfers.Load previous = new NativeTransfers.Load(Long.MAX_VALUE, current);
        current.load = previous;
        oldLoad.set(previous);
        java.lang.reflect.Field workerField = NativeTransfers.class.getDeclaredField("worker");
        workerField.setAccessible(true);
        java.util.concurrent.ThreadPoolExecutor worker =
            (java.util.concurrent.ThreadPoolExecutor) workerField.get(transfers);
        java.lang.reflect.Method retired = NativeTransfers.class.getDeclaredMethod(
            "retired", NativeTransfers.Load.class, int.class);
        retired.setAccessible(true);
        worker.execute(() -> {
          try {
            retire.await();
            retired.invoke(transfers, previous, reserved[0]);
          } catch (Throwable error) {
            workerFailure.set(error);
          } finally {
            finished.countDown();
          }
        });
      } catch (ReflectiveOperationException error) {
        throw new AssertionError(error);
      }
    });
    try {
      drag(false, false);
      awaitText("Drop failed:");
      step(() -> {
        require(!oldLoad.get().active(), "replacement cancels the old load");
        require(target.get().load == null, "failed replacement clears cancelled target reference");
        synchronized (budget.get()) {
          require(budget.get().retained == 2 * NativeTransferData.LIMIT,
              "old worker keeps its reservation until actual retirement");
        }
      });
    } finally {
      retire.countDown();
      require(finished.await(3, java.util.concurrent.TimeUnit.SECONDS), "owned worker retires");
    }
    require(workerFailure.get() == null, "worker retirement succeeds: " + workerFailure.get());
    synchronized (budget.get()) {
      require(budget.get().retained == baseline[0] && budget.get().loads == baseline[1],
          "retained byte budget and load count recover after worker retirement");
    }
  }
  @Override
  public void onCreate(Bundle arguments) {
    super.onCreate(arguments);
    start();
  }
  @Override
  public void onStart() {
    Bundle result = new Bundle();
    String owner = "fixture-" + UUID.randomUUID();
    try {
      activity = startActivitySync(
          new Intent(getTargetContext(), EidosHost.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
      step(() -> host = ((EidosHost) activity).getViewHost());
      awaitText("Source availability: Some(Ok");
      awaitText("Target availability: Some(Ok");
      drag(false, false);
      awaitText("Received ");
      step(() -> click("Use generated file"));
      drag(false, false);
      awaitText("Received files: eidos-note.txt");
      failedReplacementRegression();
      step(() -> click("Drop target mounted"));
      drag(true, true);
      AtomicReference<Boolean> sourceRetired = new AtomicReference<>(false);
      long sourceDeadline = SystemClock.uptimeMillis() + 5000;
      while (SystemClock.uptimeMillis() < sourceDeadline && !sourceRetired.get()) {
        step(() -> {
          try {
            java.lang.reflect.Field field = EidosViewHost.class.getDeclaredField("transfers");
            field.setAccessible(true);
            Object transfers = field.get(host);
            java.lang.reflect.Field outgoing = NativeTransfers.class.getDeclaredField("outgoing");
            outgoing.setAccessible(true);
            sourceRetired.set(outgoing.get(transfers) == null);
          } catch (ReflectiveOperationException error) {
            throw new AssertionError(error);
          }
        });
        SystemClock.sleep(20);
      }
      require(sourceRetired.get(), "source-only cancelled native drag retires URI lease");
      byte[] name = "owned-transfer.bin".getBytes(java.nio.charset.StandardCharsets.UTF_8),
             payload = new byte[1024 * 1024];
      for (int i = 0; i < payload.length; i++) payload[i] = (byte) (i % 251);
      ByteBuffer body = ByteBuffer.allocate(8 + 8 + 12 + name.length + payload.length)
                            .order(ByteOrder.LITTLE_ENDIAN)
                            .putLong(1)
                            .putInt(2)
                            .putInt(1)
                            .putInt(name.length)
                            .putLong(payload.length)
                            .put(name)
                            .put(payload);
      NativeTransferData.Budget budget = new NativeTransferData.Budget();
      NativeTransferData source = NativeTransferData.parse(body.array(), 8, budget);
      EidosDragProvider.Lease lease = EidosDragProvider.acquire(
          owner, getTargetContext().getPackageName() + ".eidos.drag", source);
      require(lease != null, "actual generated provider lease");
      source.release();
      try (Cursor cursor = getTargetContext().getContentResolver().query(lease.uris.get(0),
               new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE}, null, null,
               null)) {
        require(cursor != null && cursor.moveToFirst(), "native metadata cursor");
        require(
            cursor.getString(0).equals("owned-transfer.bin") && cursor.getLong(1) == payload.length,
            "exact owned filename and size");
      }
      InputStream stream =
          getTargetContext().getContentResolver().openInputStream(lease.uris.get(0));
      require(stream != null, "native resolver opens read-only provider");
      CancellationSignal cancellation = new CancellationSignal();
      ParcelFileDescriptor cancelledReader =
          getTargetContext().getContentResolver().openFileDescriptor(
              lease.uris.get(0), "r", cancellation);
      require(cancelledReader != null, "second actual provider reader");
      cancellation.cancel();
      cancelledReader.close();
      EidosDragProvider.ended(lease, true);
      require(EidosDragProvider.resolve(lease.uris.get(0)) != null,
          "successful native-end retains receiver lease");
      EidosDragProvider.closeOwner(owner);
      boolean revoked = false;
      try {
        EidosDragProvider.resolve(lease.uris.get(0));
      } catch (FileNotFoundException expected) {
        revoked = true;
      }
      require(revoked, "host close retires new opens");
      try (InputStream input = stream) {
        byte[] chunk = new byte[16384];
        int total = 0;
        for (;;) {
          int count = input.read(chunk);
          if (count < 0)
            break;
          for (int i = 0; i < count; i++)
            require(
                chunk[i] == payload[total + i], "opened reader retains exact immutable payload");
          total += count;
        }
        require(
            total == payload.length, "opened reader survives owner retirement without truncation");
      }
      long deadline = SystemClock.uptimeMillis() + 3000;
      while (SystemClock.uptimeMillis() < deadline) {
        synchronized (budget) {
          if (budget.retained == 0)
            break;
        }
        SystemClock.sleep(10);
      }
      synchronized (budget) {
        require(budget.retained == 0, "reservation released only after actual writer retirement");
      }
      require(!NativeTransferData.name("../escape", true)
              && !NativeTransferData.name("NUL.txt", true)
              && NativeTransferData.name("linux:name", false),
          "outgoing portable versus incoming pathless filename rules");
      step(() -> {
        require(host.close() == null, "real Rust Transfer Lab host closes");
        activity.finish();
      });
      result.putString("stream",
          "Eidos transfers PASS: actual app-scoped text/file drag to real Rust default-limit "
          + "target, source-only cancellation, owned ContentProvider metadata, immutable reader "
          + "lifetime and lease retirement\n");
      finish(-1, result);
    } catch (Throwable error) {
      result.putString("stream",
          "Eidos transfers FAIL stage " + stage + "\n"
              + android.util.Log.getStackTraceString(error));
      EidosDragProvider.closeOwner(owner);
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
