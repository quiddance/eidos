package dev.eidos;
import android.content.Context;
import android.graphics.*;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import java.nio.charset.StandardCharsets;

final class NativeCanvas extends View {
  interface Pointer {
    void send(int phase, long id, float x, float y, int buttons, int modifiers);
  }
  Pointer pointer;
  final NativeCanvasInput input=new NativeCanvasInput(this);
  int[] operations = new int[0], colors = new int[0];
  float[] arguments = new float[0];
  String[] texts = new String[0];
  float boxWidth, boxHeight;
  final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
  final Path path = new Path();
  final Matrix matrix = new Matrix();
  final float[] transform = new float[9];
  NativeCanvas(Context context) {
    super(context);
    setFocusable(true);
    setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_YES);
  }
  void replace(float width, float height, int[] ops, int[] rgba, float[] args,
               byte[][] utf8) {
    boxWidth = width;
    boxHeight = height;
    operations = ops;
    colors = rgba;
    arguments = args;
    texts = new String[ops.length];
    for (int i = 0; i < ops.length; i++)
      texts[i] =
          utf8[i] == null ? "" : new String(utf8[i], StandardCharsets.UTF_8);
    invalidate();
  }
  @Override
  protected void onDraw(Canvas canvas) {
    super.onDraw(canvas);
    if (boxWidth <= 0 || boxHeight <= 0)
      return;
    int saved = canvas.save();
    canvas.clipRect(0, 0, getWidth(), getHeight());
    float scale = Math.min(getWidth() / boxWidth, getHeight() / boxHeight);
    canvas.translate((getWidth() - boxWidth * scale) / 2,
                     (getHeight() - boxHeight * scale) / 2);
    canvas.scale(scale, scale);
    for (int i = 0; i < operations.length; i++) {
      int p = i * 8, op = operations[i];
      float[] a = arguments;
      paint.setColor((colors[i] >>> 8) | (colors[i] << 24));
      paint.setStyle(Paint.Style.FILL);
      float x = a[p], y = a[p + 1], right = x + a[p + 2], bottom = y + a[p + 3];
      switch (op) {
      case 0:
        canvas.save();
        break;
      case 1:
        canvas.restore();
        break;
      case 2:
        transform[0] = a[p];
        transform[1] = a[p + 2];
        transform[2] = a[p + 4];
        transform[3] = a[p + 1];
        transform[4] = a[p + 3];
        transform[5] = a[p + 5];
        transform[6] = 0;
        transform[7] = 0;
        transform[8] = 1;
        matrix.setValues(transform);
        canvas.concat(matrix);
        break;
      case 3:
        canvas.clipRect(x, y, right, bottom);
        break;
      case 5:
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(a[p + 4]);
      case 4:
        canvas.drawRect(x, y, right, bottom, paint);
        break;
      case 7:
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(a[p + 5]);
      case 6:
        canvas.drawRoundRect(x, y, right, bottom, a[p + 4], a[p + 4], paint);
        break;
      case 9:
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(a[p + 4]);
      case 8:
        canvas.drawOval(x, y, right, bottom, paint);
        break;
      case 10:
        path.reset();
        break;
      case 11:
        path.moveTo(x, y);
        break;
      case 12:
        path.lineTo(x, y);
        break;
      case 13:
        path.quadTo(x, y, a[p + 2], a[p + 3]);
        break;
      case 14:
        path.cubicTo(x, y, a[p + 2], a[p + 3], a[p + 4], a[p + 5]);
        break;
      case 15:
        path.close();
        break;
      case 17:
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(x);
      case 16:
        canvas.drawPath(path, paint);
        path.reset();
        break;
      case 18:
        paint.setStrokeWidth(a[p + 4]);
        canvas.drawLine(x, y, a[p + 2], a[p + 3], paint);
        break;
      case 19:
        paint.setTextSize(a[p + 2]);
        canvas.drawText(texts[i], x, y - paint.ascent(), paint);
        break;
      case 20:
        canvas.clipPath(path);
        path.reset();
        break;
      default:
        throw new IllegalStateException("Unknown drawing operation");
      }
    }
    canvas.restoreToCount(saved);
  }
  @Override
  protected void onDetachedFromWindow(){input.cancel();super.onDetachedFromWindow();}
  @Override public void setEnabled(boolean value){if(!value&&input!=null)input.cancel();super.setEnabled(value);}
  @Override public boolean onGenericMotionEvent(MotionEvent e){boolean handled=input.generic(e);return handled||super.onGenericMotionEvent(e);}
  @Override public boolean onHoverEvent(MotionEvent e) {
    if(input.sink!=null)return input.generic(e);
    if (pointer == null || !isEnabled())
      return false;
    float density = getResources().getDisplayMetrics().density;
    pointer.send(e.getActionMasked() == MotionEvent.ACTION_HOVER_EXIT ? 5 : 4,
                 0, e.getX() / density, e.getY() / density,
                 e.getButtonState() & 7, 0);
    return true;
  }
  @Override
  public boolean onTouchEvent(MotionEvent e) {
    if(input.sink!=null)return input.touch(e);
    if (!isEnabled() || pointer == null)
      return false;
    int action = e.getActionMasked(), index = e.getActionIndex();
    int phase = action == MotionEvent.ACTION_DOWN ||
                        action == MotionEvent.ACTION_POINTER_DOWN
                    ? 0
                : action == MotionEvent.ACTION_UP ||
                        action == MotionEvent.ACTION_POINTER_UP
                    ? 2
                : action == MotionEvent.ACTION_CANCEL ? 3
                                                      : 1;
    if (phase == 0) {
      requestFocus();
      if (getParent() != null)
        getParent().requestDisallowInterceptTouchEvent(true);
    }
    float density = getResources().getDisplayMetrics().density;
    int meta = e.getMetaState();
    int modifiers = ((meta & KeyEvent.META_SHIFT_ON) != 0 ? 1 : 0) |
                    ((meta & KeyEvent.META_CTRL_ON) != 0 ? 2 : 0) |
                    ((meta & KeyEvent.META_ALT_ON) != 0 ? 4 : 0) |
                    ((meta & KeyEvent.META_META_ON) != 0 ? 8 : 0);
    int start = phase == 1 || phase == 3 ? 0 : index,
        end = phase == 1 || phase == 3 ? e.getPointerCount() : index + 1;
    for (int i = start; i < end && pointer != null; i++)
      pointer.send(phase, e.getPointerId(i), e.getX(i) / density,
                   e.getY(i) / density,
                   phase == 2 || phase == 3        ? 0
                   : (e.getButtonState() & 7) == 0 ? 1
                                                   : e.getButtonState() & 7,
                   modifiers);
    if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL)
      if (getParent() != null)
        getParent().requestDisallowInterceptTouchEvent(false);
    return true;
  }
}
