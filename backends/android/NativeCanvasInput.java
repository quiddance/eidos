package dev.eidos;
import android.os.SystemClock;
import android.view.*;
import java.nio.*;
import java.util.*;

final class NativeCanvasInput {
  interface Sink {
    void send(int channel, byte[] bytes);
  }
  final NativeCanvas view;
  int node, kinds, flags;
  long revision;
  Sink sink;
  final HashMap<Integer, float[]> active = new HashMap<>();
  final HashSet<Integer> gestures = new HashSet<>();
  GestureDetector pan;
  ScaleGestureDetector pinch;
  float scale = 1, angle, rotation, panX, panY, pressX, pressY;
  boolean rotating, cancelling;
  int rotationA = -1, rotationB = -1;
  NativeCanvasInput(NativeCanvas view) {
    this.view = view;
  }
  ByteBuffer buffer(int size) {
    return ByteBuffer.allocate(size).order(ByteOrder.LITTLE_ENDIAN);
  }
  void pointer(int phase, int device, long contact, double time, float x, float y, int buttons,
      int modifiers, Float pressure, float wheelX, float wheelY) {
    if (sink == null || !Double.isFinite(time) || !Float.isFinite(x) || !Float.isFinite(y)
        || !Float.isFinite(wheelX) || !Float.isFinite(wheelY)
        || (pressure != null && !Float.isFinite(pressure)))
      return;
    ByteBuffer b = buffer(72)
                       .putInt(1)
                       .putInt(node)
                       .putInt(phase)
                       .putInt(device)
                       .putLong(contact)
                       .putDouble(time)
                       .putFloat(x)
                       .putFloat(y)
                       .putInt(buttons)
                       .putInt(modifiers)
                       .putInt(pressure == null ? 0 : 1)
                       .putFloat(pressure == null ? 0 : pressure)
                       .putFloat(wheelX)
                       .putFloat(wheelY)
                       .putLong(0);
    sink.send(0, b.array());
  }
  void emit(int kind, int phase, float x, float y, float scale, float rotation) {
    if (sink == null || revision == 0 || !Float.isFinite(x) || !Float.isFinite(y)
        || !Float.isFinite(scale) || !Float.isFinite(rotation) || (kind != 0 && scale <= 0))
      return;
    if (kind != 0) {
      if (phase == 0)
        gestures.add(kind);
      else if (!gestures.contains(kind))
        return;
      if (phase >= 2)
        gestures.remove(kind);
    }
    float factor = Math.min(view.getWidth() / view.boxWidth, view.getHeight() / view.boxHeight)
        / view.getResources().getDisplayMetrics().density;
    if (Float.isFinite(factor) && factor > 0) {
      if (kind == 4) {
        float density = view.getResources().getDisplayMetrics().density;
        x -= (view.getWidth() / density - view.boxWidth * factor) / 2;
        y -= (view.getHeight() / density - view.boxHeight * factor) / 2;
      }
      x /= factor;
      y /= factor;
    }
    sink.send(1,
        buffer(56)
            .putInt(1)
            .putInt(node)
            .putLong(revision)
            .putInt(kind)
            .putInt(phase)
            .putDouble(kind == 0 ? 0 : SystemClock.uptimeMillis() / 1000.0)
            .putFloat(x)
            .putFloat(y)
            .putFloat(scale)
            .putFloat(rotation)
            .putInt(15)
            .putInt(0)
            .array());
  }
  void configure(long revision, int kinds, int flags) {
    if (revision == 0 || (kinds & ~15) != 0 || (flags & ~3) != 0)
      throw new IllegalArgumentException("Invalid canvas gesture configuration");
    cancel();
    this.revision = revision;
    this.kinds = kinds;
    this.flags = flags;
    pan = new GestureDetector(view.getContext(), new GestureDetector.SimpleOnGestureListener() {
      public boolean onDown(MotionEvent e) {
        return true;
      }
      public boolean onScroll(MotionEvent first, MotionEvent current, float dx, float dy) {
        if ((NativeCanvasInput.this.kinds & 1) == 0 || first == null)
          return false;
        float d = view.getResources().getDisplayMetrics().density;
        panX -= dx / d;
        panY -= dy / d;
        emit(1, gestures.contains(1) ? 1 : 0, panX, panY, 1, 0);
        return true;
      }
      public void onLongPress(MotionEvent e) {
        if (!cancelling && sink != null && revision != 0 && !active.isEmpty() && view.isEnabled()
            && view.isAttachedToWindow() && (NativeCanvasInput.this.kinds & 8) != 0) {
          float d = view.getResources().getDisplayMetrics().density;
          pressX = e.getX() / d;
          pressY = e.getY() / d;
          emit(4, 0, pressX, pressY, 1, 0);
        }
      }
    });
    pinch = new ScaleGestureDetector(
        view.getContext(), new ScaleGestureDetector.SimpleOnScaleGestureListener() {
          public boolean onScaleBegin(ScaleGestureDetector d) {
            if ((NativeCanvasInput.this.kinds & 2) == 0)
              return false;
            scale = 1;
            emit(2, 0, 0, 0, 1, 0);
            return true;
          }
          public boolean onScale(ScaleGestureDetector d) {
            scale *= d.getScaleFactor();
            if (Float.isFinite(scale) && scale > 0)
              emit(2, 1, 0, 0, scale, 0);
            return true;
          }
          public void onScaleEnd(ScaleGestureDetector d) {
            emit(2, cancelling ? 3 : 2, 0, 0, scale, 0);
          }
        });
    emit(0, 0, 0, 0, 0, 0);
  }
  void remove() {
    cancel();
    revision = 0;
    kinds = 0;
    flags = 0;
    pan = null;
    pinch = null;
  }
  void cancel() {
    cancelling = true;
    MotionEvent event = MotionEvent.obtain(
        SystemClock.uptimeMillis(), SystemClock.uptimeMillis(), MotionEvent.ACTION_CANCEL, 0, 0, 0);
    try {
      if (pan != null)
        pan.onTouchEvent(event);
      if (pinch != null)
        pinch.onTouchEvent(event);
    } finally {
      event.recycle();
    }
    for (Map.Entry<Integer, float[]> entry : new ArrayList<>(active.entrySet()))
      pointer(3, (int) entry.getValue()[2], Integer.toUnsignedLong(entry.getKey()),
          SystemClock.uptimeMillis() / 1000.0, entry.getValue()[0], entry.getValue()[1], 0, 0, null,
          0, 0);
    active.clear();
    for (int kind : new ArrayList<>(gestures))
      emit(kind, 3,
          kind == 1       ? panX
              : kind == 4 ? pressX
                          : 0,
          kind == 1       ? panY
              : kind == 4 ? pressY
                          : 0,
          kind == 2 ? scale : 1, kind == 3 ? rotation : 0);
    rotating = false;
    rotationA = rotationB = -1;
    cancelling = false;
    if (view.getParent() != null)
      view.getParent().requestDisallowInterceptTouchEvent(false);
  }
  boolean touch(MotionEvent e) {
    if (sink == null || !view.isEnabled())
      return false;
    int action = e.getActionMasked(), index = e.getActionIndex(),
        phase = action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN ? 0
        : action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP           ? 2
        : action == MotionEvent.ACTION_CANCEL                                                  ? 3
                                                                                               : 1;
    if (action == MotionEvent.ACTION_DOWN) {
      panX = panY = 0;
    }
    if (action == MotionEvent.ACTION_CANCEL) {
      cancel();
      return true;
    }
    float density = view.getResources().getDisplayMetrics().density;
    int start = phase == 1 || phase == 3 ? 0 : index,
        end = phase == 1 || phase == 3 ? e.getPointerCount() : index + 1;
    for (int i = start; i < end; i++) {
      int id = e.getPointerId(i), tool = e.getToolType(i),
          device = tool == MotionEvent.TOOL_TYPE_MOUSE                                   ? 1
          : tool == MotionEvent.TOOL_TYPE_STYLUS || tool == MotionEvent.TOOL_TYPE_ERASER ? 3
                                                                                         : 2;
      if (phase == 0) {
        if (active.size() >= 32)
          continue;
        active.put(id, new float[] {e.getX(i) / density, e.getY(i) / density, device});
      }
      if (!active.containsKey(id))
        continue;
      active.put(id, new float[] {e.getX(i) / density, e.getY(i) / density, device});
      Float pressure = device == 3 ? Math.max(0, Math.min(1, e.getPressure(i))) : null;
      pointer(phase, device, Integer.toUnsignedLong(id), e.getEventTime() / 1000.0,
          e.getX(i) / density, e.getY(i) / density,
          phase >= 2                    ? 0
              : e.getButtonState() == 0 ? 1
                                        : e.getButtonState() & 7,
          modifiers(e), pressure, 0, 0);
      if (phase >= 2)
        active.remove(id);
    }
    if (phase == 0) {
      view.requestFocus();
      if (view.getParent() != null && (revision == 0 || (flags & 2) != 0))
        view.getParent().requestDisallowInterceptTouchEvent(true);
    }
    if (pan != null)
      pan.onTouchEvent(e);
    if (pinch != null)
      pinch.onTouchEvent(e);
    if ((kinds & 4) != 0 && e.getPointerCount() >= 2 && phase < 2) {
      if (!rotating) {
        rotationA = e.getPointerId(0);
        rotationB = e.getPointerId(1);
        rotation = 0;
        rotating = true;
        angle = (float) Math.atan2(e.getY(1) - e.getY(0), e.getX(1) - e.getX(0));
        emit(3, 0, 0, 0, 1, 0);
      } else {
        int a = e.findPointerIndex(rotationA), b = e.findPointerIndex(rotationB);
        if (a >= 0 && b >= 0) {
          float next = (float) Math.atan2(e.getY(b) - e.getY(a), e.getX(b) - e.getX(a));
          float delta = next - angle;
          while (delta > Math.PI) delta -= 2 * Math.PI;
          while (delta < -Math.PI) delta += 2 * Math.PI;
          rotation += delta;
          angle = next;
          emit(3, 1, 0, 0, 1, rotation);
        }
      }
    }
    if (phase >= 2 && rotating
        && (e.getPointerId(index) == rotationA || e.getPointerId(index) == rotationB)) {
      emit(3, 2, 0, 0, 1, rotation);
      rotating = false;
      rotationA = rotationB = -1;
    }
    if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
      for (int kind : new ArrayList<>(gestures))
        emit(kind, phase == 3 ? 3 : 2,
            kind == 1       ? panX
                : kind == 4 ? pressX
                            : 0,
            kind == 1       ? panY
                : kind == 4 ? pressY
                            : 0,
            kind == 2 ? scale : 1, kind == 3 ? rotation : 0);
      if (view.getParent() != null)
        view.getParent().requestDisallowInterceptTouchEvent(false);
    }
    return true;
  }
  int modifiers(MotionEvent e) {
    int m = e.getMetaState();
    return ((m & KeyEvent.META_SHIFT_ON) != 0 ? 1 : 0) | ((m & KeyEvent.META_CTRL_ON) != 0 ? 2 : 0)
        | ((m & KeyEvent.META_ALT_ON) != 0 ? 4 : 0) | ((m & KeyEvent.META_META_ON) != 0 ? 8 : 0);
  }
  boolean generic(MotionEvent e) {
    if (sink == null || !view.isEnabled())
      return false;
    float d = view.getResources().getDisplayMetrics().density;
    if (e.getActionMasked() == MotionEvent.ACTION_SCROLL) {
      ViewConfiguration config = ViewConfiguration.get(view.getContext());
      pointer(6, 1, 0, e.getEventTime() / 1000.0, e.getX() / d, e.getY() / d,
          e.getButtonState() & 7, modifiers(e), null,
          -e.getAxisValue(MotionEvent.AXIS_HSCROLL) * config.getScaledHorizontalScrollFactor() / d,
          -e.getAxisValue(MotionEvent.AXIS_VSCROLL) * config.getScaledVerticalScrollFactor() / d);
      return (flags & 1) != 0;
    }
    pointer(e.getActionMasked() == MotionEvent.ACTION_HOVER_EXIT ? 5 : 4, 1, 0,
        e.getEventTime() / 1000.0, e.getX() / d, e.getY() / d, e.getButtonState() & 7, modifiers(e),
        null, 0, 0);
    return true;
  }
}
