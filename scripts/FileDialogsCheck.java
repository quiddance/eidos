package dev.eidos;

import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.util.Arrays;
import java.util.concurrent.atomic.AtomicBoolean;

final class FileDialogsCheck {
  static void require(boolean value) { if (!value) throw new AssertionError("File adapter contract failed"); }
  static void run() throws Exception {
    require(FileDialogs.nameValid("report.txt", true));
    require(FileDialogs.nameValid("unix:name", false));
    require(FileDialogs.nameValid("binary\nname", false));
    for (String name : new String[]{"", ".", "..", "../file", "a\\b", "CON.txt", "com¹.bin", "a:", "a.", "a ", "a\0b", "a\nb"})
      require(!FileDialogs.nameValid(name, true));
    blockingCancellation();
    byte[] bytes = {0, -1, 1, 2, 0};
    require(Arrays.equals(bytes, FileDialogs.read(new ByteArrayInputStream(bytes), bytes.length, new AtomicBoolean())));
    try {
      FileDialogs.read(new ByteArrayInputStream(bytes), bytes.length - 1, new AtomicBoolean());
      throw new AssertionError("Oversize read succeeded");
    } catch (IOException expected) { }
    try {
      FileDialogs.read(new ByteArrayInputStream(bytes), bytes.length, new AtomicBoolean(true));
      throw new AssertionError("Cancelled read succeeded");
    } catch (IOException expected) { }
  }
  private static void blockingCancellation() throws Exception {
    final class Blocked extends java.io.InputStream {
      final java.util.concurrent.CountDownLatch entered = new java.util.concurrent.CountDownLatch(1);
      final java.util.concurrent.CountDownLatch closed = new java.util.concurrent.CountDownLatch(1);
      @Override public int read() throws IOException {
        entered.countDown();
        try { closed.await(); } catch (InterruptedException error) { Thread.currentThread().interrupt(); }
        throw new IOException("Closed");
      }
      @Override public void close() { closed.countDown(); }
    }
    FileDialogs.Request first = new FileDialogs.Request(1, 7, 8, new byte[0]);
    FileDialogs.Request second = new FileDialogs.Request(2, 7, 8, new byte[0]);
    Blocked blocked = new Blocked(), unrelated = new Blocked();
    require(first.attach(blocked)); require(second.attach(unrelated));
    Thread reader = new Thread(() -> {
      try { FileDialogs.read(blocked, 8, first.cancelled); }
      catch (IOException expected) { }
      finally { first.release(blocked); }
    });
    reader.start();
    require(blocked.entered.await(1, java.util.concurrent.TimeUnit.SECONDS));
    first.cancel(); reader.join(1000);
    require(!reader.isAlive());
    require(unrelated.closed.getCount() == 1);
    second.cancel();
  }
  static void assetSection(android.content.Context context) throws Exception {
    java.io.File file = java.io.File.createTempFile("eidos-owned-section-", ".bin", context.getCacheDir());
    try {
      try (java.io.FileOutputStream output = new java.io.FileOutputStream(file)) {
        output.write(new byte[]{10, 11, 0, -1, 42, 12, 13});
      }
      try (android.content.res.AssetFileDescriptor descriptor = new android.content.res.AssetFileDescriptor(
          android.os.ParcelFileDescriptor.open(file, android.os.ParcelFileDescriptor.MODE_READ_ONLY), 2, 3);
          java.io.InputStream input = descriptor.createInputStream()) {
        require(Arrays.equals(new byte[]{0, -1, 42}, FileDialogs.read(input, 3, new AtomicBoolean())));
      }
      try (android.content.res.AssetFileDescriptor descriptor = new android.content.res.AssetFileDescriptor(
          android.os.ParcelFileDescriptor.open(file, android.os.ParcelFileDescriptor.MODE_READ_ONLY), 2, 3);
          java.io.InputStream input = descriptor.createInputStream()) {
        try { FileDialogs.read(input, 2, new AtomicBoolean()); throw new AssertionError("Oversize asset subsection succeeded"); }
        catch (IOException expected) { }
      }
    } finally { if (!file.delete()) throw new IOException("Could not remove owned subsection fixture"); }
  }
  static void lifecycle(android.app.Activity activity) throws Exception {
    assetSection(activity);
    java.util.concurrent.atomic.AtomicInteger callbacks = new java.util.concurrent.atomic.AtomicInteger();
    FileDialogs dialogs = new FileDialogs(activity, (id, status, payload) -> callbacks.incrementAndGet());
    FileDialogs.Bridge bridge = new FileDialogs.Bridge(); bridge.owner = dialogs;
    java.lang.reflect.Field field = FileDialogs.class.getDeclaredField("bridge"); field.setAccessible(true); field.set(dialogs, bridge);
    activity.getFragmentManager().beginTransaction().add(bridge, "eidos-owned-lifecycle-check").commitNow();
    // onDestroy is delivered while FragmentManager executes a lifecycle transaction.
    activity.getFragmentManager().beginTransaction().remove(bridge).commitNow();
    dialogs.close();
    bridge.onActivityResult(1, android.app.Activity.RESULT_OK, new android.content.Intent());
    require(callbacks.get() == 0);
    require(!dialogs.available());
  }

}
