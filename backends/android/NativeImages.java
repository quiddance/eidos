package dev.eidos;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.ColorSpace;
import android.graphics.Matrix;
import android.media.ExifInterface;
import android.os.Handler;
import android.os.Looper;
import android.view.View;
import android.widget.ImageView;
import java.io.ByteArrayInputStream;
import java.lang.ref.WeakReference;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicBoolean;

/** Host-owned image storage. Codec scratch and GPU copies are outside these pixel reservations. */
final class NativeImages {
  static final long ENCODED_LIMIT = 64L << 20, DECODED_LIMIT = 128L << 20;
  static final int SOURCE_LIMIT = 16 << 20, QUEUED_LIMIT = 64, RESOURCE_LIMIT = 256;
  static final class Resource {
    final int id, format;
    final AtomicBoolean cancelled = new AtomicBoolean();
    final ArrayList<Binding> bindings = new ArrayList<>();
    byte[] encoded;
    Bitmap bitmap;
    int state, error, width, height;
    long encodedSize, reserved;
    boolean accepted;
    Work work;
    Resource(int id, int format) { this.id = id; this.format = format; }
  }
  static final class Work {
    final int format;
    final byte[] encoded;
    final AtomicBoolean cancelled;
    Work(Resource resource) { format = resource.format; encoded = resource.encoded; cancelled = resource.cancelled; }
  }
  static final class Plan {
    final int width, height, orientation;
    final long rawBytes, reservation;
    Plan(int width, int height, int orientation) {
      this.width = width; this.height = height; this.orientation = orientation;
      rawBytes = stride(width) * height;
      int outputWidth = orientation >= 5 ? height : width;
      int outputHeight = orientation >= 5 ? width : height;
      reservation = rawBytes + (orientation == 1 ? 0 : stride(outputWidth) * outputHeight);
    }
  }
  static final class Failure extends Exception {
    final int code;
    Failure(int code) { this.code = code; }
  }
  private final WeakReference<EidosViewHost> host;
  private final Handler main = new Handler(Looper.getMainLooper());
  private final ExecutorService worker = Executors.newSingleThreadExecutor();
  final HashMap<Integer, Resource> resources = new HashMap<>();
  private final ArrayDeque<Resource> queued = new ArrayDeque<>();
  private final ArrayList<Runnable> held = new ArrayList<>();
  private Resource active;
  long encodedBytes, decodedBytes;
  int accepted;
  boolean closed;
  NativeImages(EidosViewHost host) { this.host = new WeakReference<>(host); }
  static long stride(int width) { return ((long) width * 4 + 63) & ~63L; }
  void onReady(Runnable work) {
    main.post(() -> {
      EidosViewHost owner = host.get();
      if (closed || owner == null) return;
      if (owner.servicesReady()) work.run(); else held.add(work);
    });
  }
  void resume() {
    if (held.isEmpty() || closed) return;
    EidosViewHost owner = host.get();
    if (owner == null || !owner.servicesReady()) return;
    ArrayList<Runnable> ready = new ArrayList<>(held); held.clear();
    for (Runnable item : ready) onReady(item);
  }
  // Called before JNI allocates/copies the borrowed source bytes.
  boolean prepare(int id, int version, int format, long length) {
    if (closed) return false;
    if (id == 0 || resources.containsKey(id)) throw new IllegalArgumentException("Invalid image resource identity");
    Resource resource = new Resource(id, format); resources.put(id, resource);
    int error = version != 1 || (format != 1 && format != 2) ? 2 : length < 1 ? 1 : length > SOURCE_LIMIT ? 3 : 0;
    if (error == 0 && (accepted >= RESOURCE_LIMIT || queued.size() >= QUEUED_LIMIT || length > ENCODED_LIMIT - encodedBytes)) error = 4;
    if (error != 0) { resource.state = 2; resource.error = error; return false; }
    resource.accepted = true; accepted++; resource.encodedSize = length; encodedBytes += length;
    queued.add(resource); return true;
  }
  void register(int id, byte[] bytes) {
    Resource resource = resources.get(id);
    if (resource == null || !resource.accepted) return;
    if (bytes == null || bytes.length != resource.encodedSize || !signature(bytes, resource.format)) {
      queued.remove(resource); fail(resource, 1); return;
    }
    resource.encoded = bytes; onReady(this::startNext);
  }
  static boolean signature(byte[] bytes, int format) {
    if (format == 2) return bytes.length >= 3 && bytes[0] == (byte)0xff && bytes[1] == (byte)0xd8 && bytes[2] == (byte)0xff;
    byte[] png = {(byte)137,80,78,71,13,10,26,10};
    if (bytes.length < png.length) return false;
    for (int i = 0; i < png.length; i++) if (bytes[i] != png[i]) return false;
    return true;
  }
  void release(int id) {
    Resource resource = resources.remove(id);
    if (resource == null) return;
    resource.cancelled.set(true); queued.remove(resource);
    for (Binding binding : new ArrayList<>(resource.bindings)) binding.detachImage();
    resource.bindings.clear(); resource.bitmap = null;
    if (resource != active) retire(resource);
  }
  private void retire(Resource resource) {
    encodedBytes -= resource.encodedSize; resource.encodedSize = 0; resource.encoded = null;
    decodedBytes -= resource.reserved; resource.reserved = 0;
    if (resource.accepted) { accepted--; resource.accepted = false; }
  }
  private void fail(Resource resource, int error) {
    retire(resource); resource.state = 2; resource.error = error; resource.bitmap = null;
    notifyBindings(resource);
  }
  private void startNext() {
    if (closed || active != null) return;
    Resource resource = queued.poll();
    if (resource == null) return;
    if (resource.cancelled.get()) { retire(resource); onReady(this::startNext); return; }
    active = resource;
    final Work work = new Work(resource); resource.work = work;
    WeakReference<NativeImages> owner = new WeakReference<>(this);
    worker.execute(() -> {
      Plan plan = null; int error = 0;
      try { if (!work.cancelled.get()) plan = probe(work); }
      catch (Failure failure) { error = failure.code; }
      catch (OutOfMemoryError failure) { error = 4; }
      catch (Exception failure) { error = 6; }
      NativeImages pool = owner.get();
      if (pool != null) { final Plan result = plan; final int code = error; pool.main.post(() -> pool.probed(work, result, code)); }
    });
  }
  static Plan probe(Work resource) throws Exception {
    BitmapFactory.Options options = new BitmapFactory.Options(); options.inJustDecodeBounds = true;
    BitmapFactory.decodeByteArray(resource.encoded, 0, resource.encoded.length, options);
    if (options.outWidth <= 0 || options.outHeight <= 0) throw new Failure(1);
    if (options.outWidth > 8192 || options.outHeight > 8192 || (long)options.outWidth * options.outHeight > 16_777_216) throw new Failure(3);
    String mime = resource.format == 1 ? "image/png" : "image/jpeg";
    if (!mime.equals(options.outMimeType)) throw new Failure(2);
    int orientation = 1;
    if (resource.format == 2) {
      try (ByteArrayInputStream input = new ByteArrayInputStream(resource.encoded)) {
        orientation = new ExifInterface(input).getAttributeInt(ExifInterface.TAG_ORIENTATION, 1);
      }
    }
    if (orientation < 1 || orientation > 8) orientation = 1;
    return new Plan(options.outWidth, options.outHeight, orientation);
  }
  private void probed(Work work, Plan plan, int error) {
    Resource resource = active;
    if (resource == null || resource.work != work) return;
    if (closed || resource.cancelled.get()) { finish(resource, null, 0); return; }
    if (error != 0 || plan == null) { finish(resource, null, error == 0 ? 6 : error); return; }
    if (plan.reservation > DECODED_LIMIT - decodedBytes) { finish(resource, null, 4); return; }
    resource.reserved = plan.reservation; decodedBytes += plan.reservation;
    WeakReference<NativeImages> owner = new WeakReference<>(this);
    worker.execute(() -> {
      Bitmap bitmap = null; int code = 0;
      try { if (!work.cancelled.get()) bitmap = decode(work, plan); }
      catch (Failure failure) { code = failure.code; }
      catch (OutOfMemoryError failure) { code = 4; }
      catch (Exception failure) { code = 6; }
      NativeImages pool = owner.get();
      if (pool != null) { final Bitmap result = bitmap; final int failure = code; pool.main.post(() -> pool.decoded(work, result, failure)); }
    });
  }
  static Bitmap decode(Work resource, Plan plan) throws Failure {
    BitmapFactory.Options options = new BitmapFactory.Options(); options.inScaled = false;
    options.inPreferredConfig = Bitmap.Config.ARGB_8888;
    options.inPreferredColorSpace = ColorSpace.get(ColorSpace.Named.SRGB);
    Bitmap original = BitmapFactory.decodeByteArray(resource.encoded, 0, resource.encoded.length, options);
    if (original == null) throw new Failure(1);
    if (original.getWidth() != plan.width || original.getHeight() != plan.height || original.getAllocationByteCount() > plan.rawBytes) {
      original.recycle(); throw new Failure(3);
    }
    if (resource.cancelled.get()) { original.recycle(); return null; }
    if (plan.orientation == 1) return original;
    Matrix transform = new Matrix();
    switch (plan.orientation) {
    case 2: transform.setScale(-1, 1); break;
    case 3: transform.setRotate(180); break;
    case 4: transform.setScale(1, -1); break;
    case 5: transform.setRotate(90); transform.postScale(-1, 1); break;
    case 6: transform.setRotate(90); break;
    case 7: transform.setRotate(90); transform.postScale(1, -1); break;
    case 8: transform.setRotate(270); break;
    default: break;
    }
    try {
      Bitmap result = Bitmap.createBitmap(original, 0, 0, plan.width, plan.height, transform, false);
      if (result != original) original.recycle();
      if (result.getAllocationByteCount() > plan.reservation - plan.rawBytes) { result.recycle(); throw new Failure(4); }
      return result;
    } catch (RuntimeException | OutOfMemoryError error) { original.recycle(); throw error; }
  }
  private void decoded(Work work, Bitmap bitmap, int error) {
    Resource resource = active;
    if (resource == null || resource.work != work) { if (bitmap != null) bitmap.recycle(); return; }
    finish(resource, bitmap, error);
  }
  private void finish(Resource resource, Bitmap bitmap, int error) {
    if (active != resource) return;
    active = null; resource.work = null;
    if (closed || resource.cancelled.get()) {
      // This worker result was never published; published bitmaps are never manually recycled.
      if (bitmap != null) bitmap.recycle(); retire(resource);
    } else if (bitmap == null || error != 0) fail(resource, error == 0 ? 6 : error);
    else {
      encodedBytes -= resource.encodedSize; resource.encodedSize = 0; resource.encoded = null;
      long actual = bitmap.getAllocationByteCount(); decodedBytes -= resource.reserved - actual; resource.reserved = actual;
      resource.bitmap = bitmap; resource.width = bitmap.getWidth(); resource.height = bitmap.getHeight(); resource.state = 1;
      notifyBindings(resource);
    }
    if (!closed) onReady(this::startNext);
  }
  private void notifyBindings(Resource resource) {
    for (Binding binding : new ArrayList<>(resource.bindings)) {
      final int id = binding.resourceId; final long revision = binding.revision;
      onReady(() -> { if (!binding.disposed && binding.resource == resource && binding.resourceId == id && binding.revision == revision) binding.observe(resource); });
    }
  }
  EidosNativeRegistry.Factory factory() {
    return (context, label, properties, emit, invalidate) -> {
      Binding binding = new Binding(this, context, emit, invalidate); binding.update(properties); return binding;
    };
  }
  void close() {
    if (closed) return; closed = true;
    for (Resource resource : new ArrayList<>(resources.values())) release(resource.id);
    queued.clear(); held.clear(); worker.shutdown();
    // The active worker owns its encoded data/reservation until finish, without joining UI.
  }
  static final class Image extends ImageView {
    Image(Context context) { super(context); setCropToPadding(true); }
    @Override protected void onDraw(Canvas canvas) {
      int saved = canvas.save(); canvas.clipRect(0, 0, getWidth(), getHeight()); super.onDraw(canvas); canvas.restoreToCount(saved);
    }
  }
  static final class Binding implements EidosNativeRegistry.Component {
    final NativeImages pool;
    final Image view;
    EidosNativeRegistry.Emit emit;
    Runnable invalidate;
    Resource resource;
    long revision;
    int resourceId, lastState = -1;
    boolean disposed;
    Binding(NativeImages pool, Context context, EidosNativeRegistry.Emit emit, Runnable invalidate) {
      this.pool = pool; view = new Image(context); this.emit = emit; this.invalidate = invalidate;
    }
    public View view() { return view; }
    public void update(byte[] bytes) {
      ByteBuffer input = NativeControls.input(bytes); NativeControls.require(input.remaining() >= 24);
      int id = input.getInt(); long rev = input.getLong(); int fit = input.getInt(), flags = input.getInt(), length = input.getInt();
      NativeControls.require(id != 0 && rev != 0 && fit >= 0 && fit <= 2 && (flags == 0 || flags == 1) && length >= 0 && length <= 4096 && (flags == 0 || length == 0));
      String description = NativeControls.text(input, length); NativeControls.require(!input.hasRemaining());
      view.setScaleType(fit == 0 ? ImageView.ScaleType.FIT_CENTER : fit == 1 ? ImageView.ScaleType.CENTER_CROP : ImageView.ScaleType.FIT_XY);
      view.setImportantForAccessibility(flags == 1 ? View.IMPORTANT_FOR_ACCESSIBILITY_NO : View.IMPORTANT_FOR_ACCESSIBILITY_YES);
      view.setContentDescription(flags == 1 ? null : description);
      if (resourceId == id && revision == rev) return;
      if (resource != null) resource.bindings.remove(this);
      resourceId = id; revision = rev; lastState = -1; resource = pool.resources.get(id); view.setImageDrawable(null);
      if (resource == null) throw new IllegalStateException("Unknown image resource");
      resource.bindings.add(this); final Resource captured = resource;
      pool.onReady(() -> { if (!disposed && resource == captured && resourceId == id && revision == rev) observe(captured); });
    }
    void observe(Resource value) {
      if (disposed || resource != value || value.cancelled.get() || lastState == value.state) return;
      lastState = value.state; view.setImageBitmap(value.state == 1 ? value.bitmap : null);
      final int id = resourceId, state = value.state, width = value.width, height = value.height, error = value.error;
      final long rev = revision;
      byte[] event = ByteBuffer.allocate(28).order(ByteOrder.LITTLE_ENDIAN).putInt(id).putLong(rev).putInt(state).putInt(width).putInt(height).putInt(error).array();
      if (invalidate != null) invalidate.run();
      if (emit != null) emit.send(event);
    }
    void detachImage() { view.setImageDrawable(null); }
    public float[] measure(float width, float height) {
      if (resource == null || resource.state != 1) return new float[]{0,0};
      return new float[]{resource.width,resource.height};
    }
    public void dispose() {
      disposed = true; if (resource != null) resource.bindings.remove(this);
      resource = null; detachImage(); emit = null; invalidate = null;
    }
  }
}
