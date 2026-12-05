package dev.eidos;

import android.app.Activity;
import android.app.Fragment;
import android.content.Context;
import android.content.ContextWrapper;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.os.CancellationSignal;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.CodingErrorAction;
import java.nio.charset.StandardCharsets;
import java.util.Locale;
import java.util.UUID;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicBoolean;

final class FileDialogs {
  static final int LIMIT = 16 * 1024 * 1024;
  private Activity activity;
  private final Context context;
  private final SystemServices.Reply reply;
  private final Handler main = new Handler(Looper.getMainLooper());
  private final ExecutorService worker = Executors.newSingleThreadExecutor();
  private Bridge bridge;
  private Request current;
  private boolean closed;
  static final class Request {
    final int id, kind, maximum;
    final byte[] bytes;
    boolean awaiting = true;
    final AtomicBoolean cancelled = new AtomicBoolean();
    final CancellationSignal signal = new CancellationSignal();
    private java.io.Closeable stream;
    synchronized boolean attach(java.io.Closeable value) throws IOException {
      if (cancelled.get()) { value.close(); return false; }
      stream = value;
      return true;
    }
    synchronized void release(java.io.Closeable value) { if (stream == value) stream = null; }
    void cancel() {
      java.io.Closeable owned;
      synchronized (this) { cancelled.set(true); owned = stream; stream = null; }
      try { signal.cancel(); } catch (RuntimeException ignored) { }
      finally { if (owned != null) try { owned.close(); } catch (IOException | RuntimeException ignored) { } }
    }
    Request(int id, int kind, int maximum, byte[] bytes) {
      this.id = id; this.kind = kind; this.maximum = maximum; this.bytes = bytes;
    }
  }
  public static final class Bridge extends Fragment {
    FileDialogs owner;
    PresentationLease lease;
    boolean awaiting;
    void releasePresentation() { awaiting = false; if (lease != null) lease.release(); lease = null; }
    @Override public void onActivityResult(int requestCode, int resultCode, Intent data) {
      if (requestCode == 1) {
        releasePresentation();
        if (owner != null) owner.selected(resultCode, data); else retire();
      }
      else super.onActivityResult(requestCode, resultCode, data);
    }
    void retire() {
      owner = null;
      if (awaiting) return;
      new Handler(Looper.getMainLooper()).post(() -> {
        android.app.FragmentManager manager = getFragmentManager();
        if (manager == null || !isAdded() || manager.isDestroyed() || manager.isStateSaved()) return;
        try { manager.beginTransaction().remove(this).commit(); }
        catch (IllegalStateException ignored) { /* Retry from the next safe resume. */ }
      });
    }
    @Override public void onResume() {
      super.onResume();
      if (owner == null && !awaiting) retire();
    }
    @Override public void onDestroy() {
      releasePresentation();
      FileDialogs previous = owner; owner = null;
      if (previous != null) { previous.bridge = null; previous.close(); }
      super.onDestroy();
    }
  }
  FileDialogs(Context context, SystemServices.Reply reply) {
    this.context = context.getApplicationContext(); this.reply = reply;
    Context candidate = context;
    while (candidate instanceof ContextWrapper && !(candidate instanceof Activity)) {
      Context next = ((ContextWrapper)candidate).getBaseContext();
      if (next == candidate) break;
      candidate = next;
    }
    if (candidate instanceof Activity) activity = (Activity)candidate;
  }
  boolean available() {
    return !closed && activity != null && !activity.isFinishing() && !activity.isDestroyed()
        && !activity.getFragmentManager().isStateSaved();
  }
  static boolean nameValid(String name, boolean export) {
    int size = name.getBytes(StandardCharsets.UTF_8).length;
    if (size < 1 || size > 255 || name.equals(".") || name.equals("..") || name.indexOf(0) >= 0 || name.contains("/") || name.contains("\\")) return false;
    if (!export) return true;
    if (name.equals(".") || name.equals("..") || name.endsWith(".") || name.endsWith(" ")) return false;
    for (int i = 0; i < name.length(); i++)
      if (Character.isISOControl(name.charAt(i)) || ":*?\"<>|".indexOf(name.charAt(i)) >= 0) return false;
    String stem = name.split("\\.", -1)[0].toUpperCase(Locale.ROOT);
    return !stem.matches("CON|PRN|AUX|NUL|CONIN\\$|CONOUT\\$|(?:COM|LPT)[1-9¹²³]");
  }
  void start(int id, int kind, byte[] operand) {
    if (current != null) { error(id, 8, "A file picker is already active"); return; }
    if (!available()) { error(id, 5, "File picker owner unavailable"); return; }
    try {
      if (operand.length < 4) { error(id, 6, "Invalid file operand"); return; }
      ByteBuffer data = ByteBuffer.wrap(operand).order(ByteOrder.LITTLE_ENDIAN);
      int number = data.getInt();
      String name = "";
      byte[] bytes = new byte[0];
      int maximum = LIMIT;
      if (kind == 7) {
        if (operand.length != 4 || number < 1 || number > LIMIT) { error(id, 6, "Invalid file size limit"); return; }
        maximum = number;
      } else {
        if (number < 1 || number > 255 || data.remaining() < number || data.remaining() - number > LIMIT) {
          error(id, 6, "Invalid export operand"); return;
        }
        ByteBuffer encoded = data.slice(); encoded.limit(number);
        name = StandardCharsets.UTF_8.newDecoder().onMalformedInput(CodingErrorAction.REPORT).decode(encoded).toString();
        if (!nameValid(name, true)) { error(id, 6, "Invalid export name"); return; }
        data.position(data.position() + number); bytes = new byte[data.remaining()]; data.get(bytes);
      }
      if (bridge == null) {
        bridge = new Bridge(); bridge.owner = this;
        activity.getFragmentManager().beginTransaction().add(bridge, "eidos.files." + UUID.randomUUID()).commitNow();
      }
      bridge.lease = PresentationLease.acquire(activity);
      if (bridge.lease == null) { error(id, 8, "Owner presentation is busy"); return; }
      bridge.awaiting = true;
      current = new Request(id, kind, maximum, bytes);
      Intent intent = new Intent(kind == 7 ? Intent.ACTION_OPEN_DOCUMENT : Intent.ACTION_CREATE_DOCUMENT);
      intent.setType("*/*"); intent.addCategory(Intent.CATEGORY_OPENABLE);
      intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
      if (kind == 8) { intent.putExtra(Intent.EXTRA_TITLE, name); intent.addFlags(Intent.FLAG_GRANT_WRITE_URI_PERMISSION); }
      bridge.startActivityForResult(intent, 1);
    } catch (android.content.ActivityNotFoundException error) { finish(current, 5, "No document picker available".getBytes(StandardCharsets.UTF_8)); }
    catch (java.nio.charset.CharacterCodingException error) { error(id, 6, "Invalid export UTF-8"); }
    catch (SecurityException error) { if (current != null) finish(current, 4, "File picker access denied".getBytes(StandardCharsets.UTF_8)); else error(id, 4, "File picker access denied"); }
    catch (RuntimeException error) { if (current != null) finish(current, 5, "File picker unavailable".getBytes(StandardCharsets.UTF_8)); else error(id, 5, "File picker unavailable"); }
  }
  private void selected(int result, Intent data) {
    Request request = current;
    if (request == null || !request.awaiting) return;
    if (request.cancelled.get()) { current = null; return; }
    if (result != Activity.RESULT_OK) { finish(request, 2, new byte[0]); return; }
    Uri uri = data == null ? null : data.getData();
    if (uri == null) { finish(request, 7, "Picker returned no file".getBytes(StandardCharsets.UTF_8)); return; }
    request.awaiting = false;
    worker.execute(() -> {
      if (request.cancelled.get()) return;
      try {
        byte[] payload;
        if (request.kind == 7) {
          String name;
          try (Cursor cursor = context.getContentResolver().query(uri, new String[]{OpenableColumns.DISPLAY_NAME}, null, null, null, request.signal)) {
            if (cursor == null) throw new IOException("Missing file name");
            if (!request.attach(cursor)) return;
            try {
              if (!cursor.moveToFirst()) throw new IOException("Missing file name");
              name = cursor.getString(0);
            } finally { request.release(cursor); }
          }
          if (name == null || !nameValid(name, false)) throw new IOException("Invalid selected name");
          byte[] content;
          try (android.content.res.AssetFileDescriptor descriptor = context.getContentResolver().openAssetFileDescriptor(uri, "r", request.signal)) {
            if (descriptor == null) throw new IOException("File unavailable");
            if (!request.attach(descriptor)) return;
            try {
              try (java.io.InputStream input = descriptor.createInputStream()) {
                if (!request.attach(input)) return;
                try { content = read(input, request.maximum, request.cancelled); }
                finally { request.release(input); }
              }
            } finally { request.release(descriptor); }
          }
          byte[] encoded = name.getBytes(StandardCharsets.UTF_8);
          payload = ByteBuffer.allocate(4 + encoded.length + content.length).order(ByteOrder.LITTLE_ENDIAN)
              .putInt(encoded.length).put(encoded).put(content).array();
        } else {
          try (ParcelFileDescriptor descriptor = context.getContentResolver().openFileDescriptor(uri, "rwt", request.signal)) {
            if (descriptor == null) throw new IOException("File unavailable");
            try (ParcelFileDescriptor.AutoCloseOutputStream output = new ParcelFileDescriptor.AutoCloseOutputStream(descriptor)) {
              if (!request.attach(output)) return;
              try { output.write(request.bytes); output.flush(); }
              finally { request.release(output); }
            }
          }
          payload = new byte[0];
        }
        main.post(() -> finish(request, 0, payload));
      } catch (SecurityException error) { main.post(() -> finish(request, 4, "Selected file access denied".getBytes(StandardCharsets.UTF_8))); }
      catch (Exception error) { main.post(() -> finish(request, 7, "Selected file I/O failed".getBytes(StandardCharsets.UTF_8))); }
    });
  }
  static byte[] read(java.io.InputStream input, int maximum, AtomicBoolean cancelled) throws IOException {
    ByteArrayOutputStream result = new ByteArrayOutputStream();
    byte[] chunk = new byte[Math.min(65536, maximum + 1)];
    while (!cancelled.get()) {
      int count = input.read(chunk, 0, Math.min(chunk.length, maximum + 1 - result.size()));
      if (count < 0) return result.toByteArray();
      if (count == 0) continue;
      if (result.size() + count > maximum) throw new IOException("Selected file exceeds limit");
      result.write(chunk, 0, count);
    }
    throw new IOException("File request cancelled");
  }
  private void error(int id, int status, String message) { reply.send(id, status, message.getBytes(StandardCharsets.UTF_8)); }
  private void finish(Request request, int status, byte[] payload) {
    if (request == null || current != request) return;
    current = null;
    if (bridge != null) bridge.releasePresentation();
    if (!closed && !request.cancelled.get()) reply.send(request.id, status, payload);
  }
  void cancel(int id) {
    if (current == null || current.id != id) return;
    current.cancel();
    if (!current.awaiting) current = null;
    // Fragment request codes are owner-routed; do not finish an unrelated Activity.
  }
  void close() {
    if (closed) return;
    closed = true;
    Bridge owned = bridge;
    bridge = null;
    if (owned != null) owned.owner = null;
    try {
      if (current != null) current.cancel();
    } catch (RuntimeException ignored) {
      // Teardown must still release the Activity and worker after provider failure.
    } finally {
      current = null;
      if (owned != null) owned.retire();
      activity = null;
      main.removeCallbacksAndMessages(null);
      worker.shutdownNow();
    }
  }
}
