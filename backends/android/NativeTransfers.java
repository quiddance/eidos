package dev.eidos;
import android.app.Activity;
import android.content.*;
import android.content.res.AssetFileDescriptor;
import android.database.Cursor;
import android.net.Uri;
import android.os.*;
import android.provider.OpenableColumns;
import android.view.*;
import java.io.*;
import java.lang.ref.WeakReference;
import java.nio.*;
import java.nio.charset.StandardCharsets;
import java.util.*;
import java.util.concurrent.*;

final class NativeTransfers {
  static final class Source {
    final long revision;
    final NativeTransferData data;
    Source(long r, NativeTransferData d) {
      revision = r;
      data = d;
    }
  }
  static final class Target {
    final int id, kinds, count, maximum;
    final long revision;
    Load load;
    Target(int id, long r, int k, int c, int m) {
      this.id = id;
      revision = r;
      kinds = k;
      count = c;
      maximum = m;
    }
  }
  static final class Load {
    final long session;
    final Target target;
    final CancellationSignal cancellation = new CancellationSignal();
    private Closeable stream;
    private boolean cancelled;
    android.view.DragAndDropPermissions permission;
    Load(long s, Target t) {
      session = s;
      target = t;
    }
    synchronized boolean open(Closeable value) {
      if (cancelled)
        return false;
      stream = value;
      return true;
    }
    synchronized void clear() {
      stream = null;
    }
    synchronized void cancel() {
      cancelled = true;
      cancellation.cancel();
      if (stream != null)
        try {
          stream.close();
        } catch (IOException ignored) {
        }
      stream = null;
    }
    synchronized boolean active() {
      return !cancelled;
    }
  }
  private final WeakReference<EidosViewHost> host;
  private final NativeTransferData.Budget budget = new NativeTransferData.Budget();
  private final HashMap<Integer, Source> sources = new HashMap<>();
  private final HashMap<Integer, Target> targets = new HashMap<>();
  private final Handler main = new Handler(Looper.getMainLooper());
  private final ThreadPoolExecutor worker =
      new ThreadPoolExecutor(1, 1, 30, TimeUnit.SECONDS, new ArrayBlockingQueue<>(16), r -> {
        Thread t = new Thread(r, "Eidos drop reader");
        t.setDaemon(true);
        return t;
      }, new ThreadPoolExecutor.AbortPolicy());
  private final String ownerToken = UUID.randomUUID().toString();
  private GestureDetector dragDetector;
  private int dragNode;
  private long dragRevision;
  private EidosDragProvider.Lease outgoing;
  private NativeTransferData outgoingText;
  private long nextSession = 1;
  private boolean closed;
  NativeTransfers(EidosViewHost owner) {
    host = new WeakReference<>(owner);
    dragDetector = new GestureDetector(owner, new GestureDetector.SimpleOnGestureListener() {
      public boolean onDown(MotionEvent e) {
        return true;
      }
      public void onLongPress(MotionEvent e) {
        start(dragNode);
      }
    });
  }
  private void event(int id, long revision, long session, int state, int error, byte[] body) {
    event(id, revision, session, state, error, body, null);
  }
  private void event(
      int id, long revision, long session, int state, int error, byte[] body, Runnable retired) {
    EidosViewHost owner = host.get();
    if (owner == null || closed) {
      if (retired != null)
        retired.run();
      return;
    }
    ByteBuffer b = ByteBuffer.allocate(32 + (body == null ? 0 : body.length))
                       .order(ByteOrder.LITTLE_ENDIAN)
                       .putInt(1)
                       .putInt(id)
                       .putLong(revision)
                       .putLong(session)
                       .putInt(state)
                       .putInt(error);
    if (body != null)
      b.put(body);
    owner.transferEvent(id, b.array(), b.position(), retired);
  }
  void command(int op, int id, int version, byte[] bytes) {
    if (closed)
      return;
    EidosViewHost owner = host.get();
    if (owner == null)
      return;
    if (op == 28) {
      Source old = sources.remove(id);
      if (old != null)
        old.data.release();
      return;
    }
    if (op == 29) {
      Target old = targets.remove(id);
      if (old != null && old.load != null)
        old.load.cancel();
      return;
    }
    if (version != 1 || bytes.length < 8)
      throw new IllegalArgumentException("Invalid transfer command");
    ByteBuffer data = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
    long revision = data.getLong();
    if (revision == 0)
      throw new IllegalArgumentException("Invalid transfer revision");
    int state = op == 26 ? 3 : 4;
    int kind = owner.transferKind(id);
    if (kind == 4 || kind == 12 || kind == 13 || kind == 14 || kind == 17 || kind == 18) {
      event(id, revision, 0, state, 1, null);
      return;
    }
    if (op == 26) {
      Source old = sources.remove(id);
      if (old != null)
        old.data.release();
      try {
        NativeTransferData snapshot = NativeTransferData.parse(bytes, 8, budget);
        sources.put(id, new Source(revision, snapshot));
        int error = snapshot.kind == 2 && !providerAvailable() ? 1 : 0;
        event(id, revision, 0, state, error, null);
      } catch (IllegalStateException error) {
        event(id, revision, 0, state, 7, null);
      } catch (Exception error) {
        event(id, revision, 0, state, 3, null);
      }
    } else if (op == 27) {
      if (bytes.length != 24)
        throw new IllegalArgumentException("Invalid drop registration");
      int kinds = data.getInt(), count = data.getInt();
      long maximum = data.getLong();
      if ((kinds & ~3) != 0 || kinds == 0 || count < 1 || count > 16 || maximum < 1
          || maximum > NativeTransferData.LIMIT)
        throw new IllegalArgumentException("Invalid drop bounds");
      Target old = targets.put(id, new Target(id, revision, kinds, count, (int) maximum));
      if (old != null && old.load != null)
        old.load.cancel();
      event(id, revision, 0, state, 0, null);
    }
  }
  private Activity activity() {
    Context value = host.get();
    while (value instanceof ContextWrapper && !(value instanceof Activity)) {
      Context next = ((ContextWrapper) value).getBaseContext();
      if (next == value)
        break;
      value = next;
    }
    return value instanceof Activity ? (Activity) value : null;
  }
  private boolean providerAvailable() {
    EidosViewHost owner = host.get();
    if (owner == null)
      return false;
    android.content.pm.ProviderInfo p =
        owner.getPackageManager().resolveContentProvider(owner.getPackageName() + ".eidos.drag", 0);
    return p != null && !p.exported && p.grantUriPermissions
        && EidosDragProvider.class.getName().equals(p.name);
  }
  void touch(MotionEvent event) {
    EidosViewHost owner = host.get();
    if (owner == null || closed)
      return;
    if (event.getActionMasked() == MotionEvent.ACTION_DOWN) {
      dragNode = owner.transferHit(event.getX(), event.getY(), sources.keySet());
      Source source = sources.get(dragNode);
      dragRevision = source == null ? 0 : source.revision;
    }
    dragDetector.onTouchEvent(event);
  }
  private void start(int id) {
    EidosViewHost owner = host.get();
    Source source = sources.get(id);
    View view = owner == null ? null : owner.presentationView(id);
    if (source == null || source.revision != dragRevision || view == null || !view.isShown()
        || !view.isEnabled() || !view.hasWindowFocus() || outgoing != null || outgoingText != null)
      return;
    ClipData clip;
    EidosDragProvider.Lease lease = null;
    NativeTransferData snapshot = source.data;
    if (snapshot.kind == 1) {
      outgoingText = snapshot.retain();
      clip = ClipData.newPlainText("Text", snapshot.text);
    } else {
      if (!providerAvailable())
        return;
      lease =
          EidosDragProvider.acquire(ownerToken, owner.getPackageName() + ".eidos.drag", snapshot);
      if (lease == null)
        return;
      clip = new ClipData(
          "Files", new String[] {"application/octet-stream"}, new ClipData.Item(lease.uris.get(0)));
      for (int i = 1; i < lease.uris.size(); i++)
        clip.addItem(new ClipData.Item(lease.uris.get(i)));
      outgoing = lease;
    }
    boolean started = view.startDragAndDrop(clip, new View.DragShadowBuilder(view), null,
        View.DRAG_FLAG_GLOBAL | (snapshot.kind == 2 ? View.DRAG_FLAG_GLOBAL_URI_READ : 0));
    if (!started)
      ended(false);
  }
  private void ended(boolean copied) {
    if (outgoing != null) {
      EidosDragProvider.ended(outgoing, copied);
      outgoing = null;
    }
    if (outgoingText != null) {
      outgoingText.release();
      outgoingText = null;
    }
  }
  boolean drag(DragEvent event) {
    EidosViewHost owner = host.get();
    if (owner == null || closed)
      return false;
    int action = event.getAction();
    if (action == DragEvent.ACTION_DRAG_ENDED) {
      ended(event.getResult());
      return !targets.isEmpty();
    }
    if (action == DragEvent.ACTION_DRAG_STARTED) {
      ClipDescription offered = event.getClipDescription();
      return outgoing != null || outgoingText != null || offered != null && !targets.isEmpty();
    }
    int id = owner.transferHit(event.getX(), event.getY(), targets.keySet());
    Target target = targets.get(id);
    if (target == null)
      return false;
    if (action != DragEvent.ACTION_DROP)
      return true;
    ClipData clip = event.getClipData();
    if (clip == null || clip.getItemCount() < 1)
      return false;
    boolean files = clip.getItemAt(0).getUri() != null;
    if ((target.kinds & (files ? 2 : 1)) == 0)
      return false;
    if (target.load != null) {
      target.load.cancel();
      target.load = null;
    }
    long session = nextSession++;
    if (session == 0)
      return false;
    // Reserve the bounded wire buffer before provider access.
    int reservation = target.maximum + 32 + 8 + 16 * (12 + 255);
    synchronized (budget) {
      if (budget.loads >= 16 || !budget.reserve(reservation)) {
        event(id, target.revision, session, 2, 7, null);
        return false;
      }
      budget.loads++;
    }
    Load load = new Load(session, target);
    target.load = load;
    Activity activity = activity();
    if (files) {
      try {
        if (activity == null)
          throw new SecurityException();
        load.permission = activity.requestDragAndDropPermissions(event);
      } catch (SecurityException unavailable) {
        target.load = null;
        retired(load, reservation);
        event(id, target.revision, session, 2, 2, null);
        return false;
      }
    }
    event(id, target.revision, session, 0, 0, null);
    Context context = owner.getApplicationContext();
    try {
      worker.execute(() -> {
        Payload body = null;
        int error = 0;
        try {
          body = read(context, clip, files, load);
        } catch (SecurityException denied) {
          error = 2;
        } catch (TooLarge tooLarge) {
          error = 4;
        } catch (Exception failed) {
          error = 6;
        }
        final Payload result = body;
        final int failure = error;
        main.post(() -> {
          if (!closed && load.active() && targets.get(id) == target && target.load == load) {
            target.load = null;
            if (failure == 0) {
              ByteBuffer.wrap(result.bytes)
                  .order(ByteOrder.LITTLE_ENDIAN)
                  .putInt(1)
                  .putInt(id)
                  .putLong(target.revision)
                  .putLong(session)
                  .putInt(1)
                  .putInt(0);
              EidosViewHost current = host.get();
              if (current != null)
                current.transferEvent(
                    id, result.bytes, result.length, () -> retired(load, reservation));
              else
                retired(load, reservation);
            } else
              event(
                  id, target.revision, session, 2, failure, null, () -> retired(load, reservation));
          } else
            retired(load, reservation);
        });
      });
    } catch (RejectedExecutionException busy) {
      retired(load, reservation);
      target.load = null;
      event(id, target.revision, session, 2, 7, null);
      return false;
    }
    return true;
  }
  private static final class TooLarge extends IOException {}
  private static final class Payload {
    final byte[] bytes;
    final int length;
    Payload(ByteBuffer buffer) {
      bytes = buffer.array();
      length = buffer.position();
    }
  }
  private Payload read(Context context, ClipData clip, boolean files, Load load) throws Exception {
    Target target = load.target;
    // One bounded wire buffer is retained unchanged through JNI delivery.
    ByteBuffer output = ByteBuffer.allocate(target.maximum + 32 + 8 + 16 * (12 + 255))
                            .order(ByteOrder.LITTLE_ENDIAN);
    output.position(32);
    output.putInt(files ? 2 : 1).putInt(files ? clip.getItemCount() : 1);
    if (!files) {
      CharSequence value = clip.getItemAt(0).getText();
      if (value == null)
        throw new IOException();
      int maximum = Math.min(target.maximum, NativeTransferData.TEXT_LIMIT);
      if (value.length() > maximum)
        throw new TooLarge();
      for (int i = 0; i < value.length(); i++)
        if (value.charAt(i) == 0)
          throw new IOException();
      int lengthAt = output.position();
      output.putInt(0);
      int start = output.position();
      output.limit(start + maximum);
      java.nio.charset.CharsetEncoder encoder = StandardCharsets.UTF_8.newEncoder();
      java.nio.charset.CoderResult result = encoder.encode(CharBuffer.wrap(value), output, true);
      if (result.isOverflow())
        throw new TooLarge();
      if (result.isError())
        result.throwException();
      result = encoder.flush(output);
      if (result.isOverflow())
        throw new TooLarge();
      if (result.isError())
        result.throwException();
      output.putInt(lengthAt, output.position() - start);
      return new Payload(output);
    }
    if (clip.getItemCount() > target.count)
      throw new TooLarge();
    int total = 0;
    for (int i = 0; i < clip.getItemCount(); i++) {
      if (!load.active())
        throw new IOException();
      Uri uri = clip.getItemAt(i).getUri();
      if (uri == null || !"content".equals(uri.getScheme()))
        throw new IOException();
      String name = null;
      try (Cursor cursor = context.getContentResolver().query(uri,
               new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null, load.cancellation)) {
        if (cursor != null && cursor.moveToFirst())
          name = cursor.getString(0);
      }
      if (name == null || !NativeTransferData.name(name, false))
        throw new IOException();
      byte[] title = name.getBytes(StandardCharsets.UTF_8);
      output.putInt(title.length);
      int sizeAt = output.position();
      output.putLong(0).put(title);
      int start = output.position();
      try (AssetFileDescriptor descriptor =
               context.getContentResolver().openAssetFileDescriptor(uri, "r", load.cancellation)) {
        if (descriptor == null)
          throw new IOException();
        try (InputStream stream = descriptor.createInputStream()) {
          if (!load.open(stream))
            throw new IOException();
          try {
            byte[] chunk = new byte[16384];
            for (;;) {
              int size = output.position() - start;
              int count =
                  stream.read(chunk, 0, Math.min(chunk.length, target.maximum - total - size + 1));
              if (count < 0)
                break;
              if (count == 0)
                continue;
              if (count > target.maximum - total - size)
                throw new TooLarge();
              output.put(chunk, 0, count);
            }
          } finally {
            load.clear();
          }
        }
      }
      int size = output.position() - start;
      output.putLong(sizeAt, size);
      total += size;
    }
    return new Payload(output);
  }
  private void retired(Load load, int reservation) {
    if (load.permission != null) {
      load.permission.release();
      load.permission = null;
    }
    synchronized (budget) {
      budget.loads--;
      budget.release(reservation);
    }
  }
  void removed(int id) {
    Source source = sources.remove(id);
    if (source != null)
      source.data.release();
    Target target = targets.remove(id);
    if (target != null && target.load != null)
      target.load.cancel();
  }
  void detach() {
    MotionEvent event = MotionEvent.obtain(
        SystemClock.uptimeMillis(), SystemClock.uptimeMillis(), MotionEvent.ACTION_CANCEL, 0, 0, 0);
    try {
      dragDetector.onTouchEvent(event);
    } finally {
      event.recycle();
    }
    dragNode = -1;
    dragRevision = 0;
    for (Target target : targets.values())
      if (target.load != null)
        target.load.cancel();
    ended(false);
  }
  void close() {
    closed = true;
    detach();
    for (Source source : sources.values()) source.data.release();
    sources.clear();
    targets.clear();
    EidosDragProvider.closeOwner(ownerToken);
    worker.shutdown();
    host.clear();
  }
}
