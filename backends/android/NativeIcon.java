package dev.eidos;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.view.View;

/** Monochrome symbols drawn in a 24dp viewport with the current theme tint. */
final class NativeIcon extends View {
  private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
  private final Path path = new Path();
  private final boolean directional;
  private ColorStateList tint;

  NativeIcon(Context context, String name, String label) {
    super(context);
    if (label.isEmpty()) setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
    else setContentDescription(label);
    directional = name.equals("back") || name.equals("forward") || name.equals("disclosure-end");
    paint.setStyle(Paint.Style.STROKE);
    paint.setStrokeWidth(2);
    paint.setStrokeJoin(Paint.Join.ROUND);
    paint.setStrokeCap(Paint.Cap.ROUND);
    switch (name) {
    case "add": line(12, 5, 12, 19); line(5, 12, 19, 12); break;
    case "remove": line(5, 12, 19, 12); break;
    case "close": line(6, 6, 18, 18); line(6, 18, 18, 6); break;
    case "search": circle(10, 10, 6); line(14.5f, 14.5f, 20, 20); break;
    case "back": line(20, 12, 4, 12); line(11, 5, 4, 12); path.lineTo(11, 19); break;
    case "forward": line(4, 12, 20, 12); line(13, 5, 20, 12); path.lineTo(13, 19); break;
    case "disclosure-end": line(9, 6, 15, 12); path.lineTo(9, 18); break;
    case "disclosure-down": line(6, 9, 12, 15); path.lineTo(18, 9); break;
    case "check": line(4, 13, 9, 18); path.lineTo(20, 6); break;
    case "delete":
      line(4, 6, 20, 6); line(9, 3, 15, 3); line(6, 6, 7, 21);
      path.lineTo(17, 21); path.lineTo(18, 6);
      line(10, 10, 10, 17); line(14, 10, 14, 17); break;
    case "note":
      path.addRoundRect(4, 3, 20, 21, 2, 2, Path.Direction.CW);
      line(8, 8, 16, 8); line(8, 12, 16, 12); line(8, 16, 13, 16); break;
    case "checklist":
      for (int y = 8; y <= 16; y += 8) {
        line(3, y, 5, y + 2); path.lineTo(9, y - 2);
        line(12, y, 21, y);
      }
      break;
    case "link":
      line(10, 7, 7, 7); path.arcTo(2, 7, 12, 17, -90, -180, false); path.lineTo(10, 17);
      line(14, 7, 17, 7); path.arcTo(12, 7, 22, 17, -90, 180, false); path.lineTo(14, 17);
      line(8, 12, 16, 12); break;
    case "more":
      paint.setStyle(Paint.Style.FILL);
      for (int y = 5; y <= 19; y += 7) circle(12, y, 2);
      break;
    case "settings":
      circle(12, 12, 3);
      for (int i = 0; i < 32; i++) {
        double angle = (i + .5) * Math.PI / 16;
        int r = (i % 4 == 0 || i % 4 == 3) ? 10 : 8;
        float x = 12 + (float)(Math.cos(angle) * r), y = 12 + (float)(Math.sin(angle) * r);
        if (i == 0) path.moveTo(x, y); else path.lineTo(x, y);
      }
      path.close(); break;
    default: throw new IllegalArgumentException("Unknown icon " + name);
    }
  }

  private void line(float x, float y, float u, float v) {
    path.moveTo(x, y);
    path.lineTo(u, v);
  }
  private void circle(float x, float y, float r) {
    path.addCircle(x, y, r, Path.Direction.CW);
  }
  void tint(ColorStateList value) { tint = value; invalidate(); }

  @Override protected void onMeasure(int width, int height) {
    int size = Math.round(24 * getResources().getDisplayMetrics().density);
    setMeasuredDimension(resolveSize(size, width), resolveSize(size, height));
  }

  @Override protected void onDraw(Canvas canvas) {
    float scale = Math.min(getWidth(), getHeight()) / 24f;
    canvas.save();
    canvas.translate(getWidth() / 2f, getHeight() / 2f);
    canvas.scale(directional && getLayoutDirection() == LAYOUT_DIRECTION_RTL ? -scale : scale, scale);
    canvas.translate(-12, -12);
    paint.setColor(tint.getColorForState(getDrawableState(), tint.getDefaultColor()));
    canvas.drawPath(path, paint);
    canvas.restore();
  }
}
