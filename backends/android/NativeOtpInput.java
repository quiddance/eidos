package dev.eidos;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.text.InputFilter;
import android.text.InputType;
import android.util.TypedValue;
import android.view.View;

// Keep one editable buffer, selection and IME connection across all groups.
final class NativeOtpInput extends EidosViewHost.PrivateInput {
  private final OtpCells cells;

  NativeOtpInput(Context context, int ends, boolean masked, String label, String value) {
    super(context, masked);
    cells = new OtpCells(this, ends);
    setSingleLine(true);
    setRawInputType(InputType.TYPE_CLASS_NUMBER |
        (masked ? InputType.TYPE_NUMBER_VARIATION_PASSWORD : 0));
    if (masked)
      setTransformationMethod(android.text.method.PasswordTransformationMethod.getInstance());
    setContentDescription(label);
    setLayoutDirection(View.LAYOUT_DIRECTION_LTR);
    setBackground(null);
    setPadding(0, 0, 0, 0);
    setTextSize(TypedValue.COMPLEX_UNIT_SP, 26);
    setFilters(new InputFilter[] {(source, start, end, dest, from, to) -> {
      if (start == end) return null;
      int room = cells.count - dest.length() + (to - from);
      StringBuilder digits = new StringBuilder(cells.count);
      for (int i = start; i < end && digits.length() < room; ++i) {
        char c = source.charAt(i);
        if (c >= '0' && c <= '9') digits.append(c);
      }
      if (digits.length() == end - start) return null;
      return digits.length() == 0 ? dest.subSequence(from, to) : digits.toString();
    }});
    setText(value);
    setSelection(length());
  }

  @Override protected void onMeasure(int width, int height) {
    super.onMeasure(MeasureSpec.makeMeasureSpec(resolveSize(Math.round(360 * cells.density), width),
                                              MeasureSpec.EXACTLY),
                    MeasureSpec.makeMeasureSpec(resolveSize(Math.round(52 * cells.density), height),
                                              MeasureSpec.EXACTLY));
  }

  @Override public int getOffsetForPosition(float x, float y) {
    return cells.offset(x, length());
  }

  @Override protected void onSelectionChanged(int start, int end) {
    super.onSelectionChanged(start, end);
    invalidate();
  }

  @Override protected void onDraw(Canvas canvas) {
    canvas.translate(getScrollX(), getScrollY());
    cells.draw(canvas, getText(), masked, getCurrentTextColor(), getTextSize(),
               isFocused(), getSelectionStart(), getSelectionEnd());
  }
}

final class OtpCells {
  private final View view;
  final int ends, count, gaps;
  final float density;
  private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
  private final char[] glyph = new char[1];

  OtpCells(View view, int ends) {
    this.view = view;
    if (ends == 0) throw new IllegalArgumentException("Missing code groups");
    this.ends = ends;
    count = 32 - Integer.numberOfLeadingZeros(ends);
    gaps = Integer.bitCount(ends) - 1;
    density = view.getResources().getDisplayMetrics().density;
  }

  private float gap() {
    return Math.min(12 * density, view.getWidth() / (2f * count));
  }
  boolean groupEnd(int i) { return (ends & (1 << i)) != 0; }

  int offset(float x, int length) {
    float gap = gap(), cell = (view.getWidth() - gaps * gap) / count;
    for (int i = 0; i < length; ++i) {
      if (x < cell / 2) return i;
      x -= cell + (groupEnd(i) ? gap : 0);
    }
    return length;
  }

  void draw(Canvas canvas, CharSequence digits, boolean masked, int color, float size,
            boolean focused, int anchor, int cursor) {
    float gap = gap(), cell = (view.getWidth() - gaps * gap) / count;
    float h = view.getHeight(), inset = density, radius = Math.min(9 * density, cell / 3);
    int start = Math.min(anchor, cursor);
    int end = Math.max(anchor, cursor);
    int accent = android.graphics.Color.red(color) > 128 ? 0xff83baff : 0xff1769d0;
    paint.setStrokeWidth(density);
    paint.setTextAlign(Paint.Align.CENTER);
    paint.setTextSize(Math.min(size, Math.min(cell * .82f, h * .6f)));
    float baseline = (h - paint.ascent() - paint.descent()) / 2;
    float left = 0, group = 0;
    for (int i = 0; i < count; ++i) {
      float right = left + cell;
      boolean active = focused && (start == end ? i == Math.min(start, count - 1)
                                                   : i >= start && i < end);
      if (active) {
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(accent);
        paint.setAlpha(start == end ? 38 : 78);
        canvas.drawRoundRect(left + inset, inset, right - inset, h - inset, radius, radius, paint);
        if (start == end) {
          paint.setColor(accent);
          canvas.drawRect(left + cell * .24f, h - 5 * inset, right - cell * .24f, h - 3 * inset, paint);
        }
      }
      if (i < digits.length()) {
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(color);
        glyph[0] = masked ? '•' : digits.charAt(i);
        canvas.drawText(glyph, 0, 1, left + cell / 2, baseline, paint);
      }
      paint.setStyle(Paint.Style.STROKE);
      paint.setColor(color);
      paint.setAlpha(95);
      if (groupEnd(i)) {
        canvas.drawRoundRect(group + inset, inset, right - inset, h - inset, radius, radius, paint);
        group = right + gap;
        left = group;
      } else {
        canvas.drawLine(right, inset, right, h - inset, paint);
        left = right;
      }
    }
  }
}

final class NativeOtpDisplay extends View {
  private final OtpCells cells;
  private final String label;
  private String digits;
  private int color;
  private float size;

  NativeOtpDisplay(Context context, int ends, String label, String value) {
    super(context);
    this.label = label;
    cells = new OtpCells(this, ends);
    setFocusable(false);
    setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_YES);
    style(null, 26);
    update(value);
  }

  void style(Integer foreground, float sp) {
    color = foreground == null ? NativeFields.color(getContext(), android.R.attr.textColorPrimary, android.graphics.Color.BLACK) : foreground;
    size = TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, sp,
                                     getResources().getDisplayMetrics());
    invalidate();
  }

  void update(String value) {
    digits = value;
    StringBuilder spoken = new StringBuilder(label);
    for (int i = 0; i < digits.length(); ++i) {
      if (i == 0 || cells.groupEnd(i - 1)) spoken.append(' ');
      spoken.append(digits.charAt(i));
    }
    setContentDescription(spoken);
    invalidate();
  }

  @Override protected void onMeasure(int width, int height) {
    setMeasuredDimension(resolveSize(Math.round(360 * cells.density), width),
                         resolveSize(Math.round(52 * cells.density), height));
  }

  @Override protected void onDraw(Canvas canvas) {
    cells.draw(canvas, digits, false, color, size, false, 0, 0);
  }
}
