package dev.eidos;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.os.Bundle;
import android.view.View;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.Button;
import android.widget.PopupMenu;
import android.widget.ProgressBar;
import android.widget.SeekBar;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.CharacterCodingException;
import java.nio.charset.CodingErrorAction;
import java.nio.charset.StandardCharsets;
import java.util.HashSet;

final class NativeControls {
  private static final int RESOLUTION = 1_048_576;
  static ByteBuffer input(byte[] bytes) {
    require(bytes.length <= RESOLUTION);
    return ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
  }
  static void require(boolean valid) {
    if (!valid) throw new IllegalArgumentException("Invalid native control properties");
  }
  static String text(ByteBuffer input, int size) {
    require(size >= 0 && size <= input.remaining());
    ByteBuffer part = input.slice(); part.limit(size); input.position(input.position() + size);
    try {
      String value = StandardCharsets.UTF_8.newDecoder().onMalformedInput(CodingErrorAction.REPORT)
          .onUnmappableCharacter(CodingErrorAction.REPORT).decode(part).toString();
      require(value.indexOf('\0') < 0); return value;
    } catch (CharacterCodingException error) { throw new IllegalArgumentException("Invalid control UTF-8", error); }
  }
  static final class SliderState {
    final long revision;
    final double min, max, step;
    double value;
    SliderState(byte[] bytes) {
      ByteBuffer in = input(bytes); require(in.remaining() == 40);
      revision = in.getLong(); min = in.getDouble(); max = in.getDouble(); value = in.getDouble(); step = in.getDouble();
      double span = max - min;
      require(revision != 0 && Double.isFinite(min) && Double.isFinite(max) && Double.isFinite(value)
          && Double.isFinite(step) && min < max && Double.isFinite(span) && value >= min && value <= max && step >= 0);
      if (step != 0) require(Math.ceil(span / step) <= RESOLUTION
          && step >= Math.ulp(Math.max(Math.max(Math.abs(min), Math.abs(max)), span))
          && min + step > min && max - step < max);
    }
    double snap(double proposed) {
      double next = Math.min(max, Math.max(min, proposed));
      if (step == 0) return next;
      double index = Math.floor((next - min) / step);
      double lower = Math.min(max, Math.max(min, min + index * step));
      double upper = Math.min(max, Math.max(min, min + (index + 1) * step));
      return next - lower < upper - next ? lower : upper;
    }
    double increment(boolean forward) {
      double delta = step > 0 ? step : (max - min) / 100;
      double next = value + (forward ? delta : -delta);
      if (next == value) next = forward ? Math.nextUp(value) : Math.nextDown(value);
      return snap(next);
    }
    byte[] event(double next) { return ByteBuffer.allocate(16).order(ByteOrder.LITTLE_ENDIAN).putLong(revision).putDouble(next).array(); }
    String description() { return Double.toString(value) + ", " + min + " to " + max; }
    boolean floatRange() { return Float.isFinite((float) min) && Float.isFinite((float) max) && Float.isFinite((float) value) && (float) min < (float) max; }
  }
  static final class ChoiceState {
    final long revision;
    final int selected;
    final String[] labels;
    ChoiceState(byte[] bytes) {
      ByteBuffer in = input(bytes); require(in.remaining() >= 16);
      revision = in.getLong(); int count = in.getInt(); selected = in.getInt();
      require(revision != 0 && count >= 0 && count <= 4096 && (selected == -1 || selected >= 0 && selected < count));
      labels = new String[count]; HashSet<String> keys = new HashSet<>();
      for (int i = 0; i < count; i++) {
        require(in.remaining() >= 8); int key = in.getInt(), label = in.getInt();
        require(key >= 1 && key <= 256 && label >= 0 && label <= 4096);
        require(keys.add(text(in, key))); labels[i] = text(in, label);
      }
      require(!in.hasRemaining());
    }
    byte[] event(int index) { return ByteBuffer.allocate(12).order(ByteOrder.LITTLE_ENDIAN).putLong(revision).putInt(index).array(); }
  }
  static final class ProgressState {
    final boolean indeterminate, decorative, animated;
    final double fraction;
    ProgressState(byte[] bytes, boolean options) { this(bytes, options, false); }
    ProgressState(byte[] bytes, boolean options, boolean ring) {
      ByteBuffer in = input(bytes); require(in.remaining() == 12);
      int mode = in.getInt(); fraction = in.getDouble();
      indeterminate = mode != 0 && mode != 2;
      decorative = mode >= 2 && !(ring && mode == 4);
      animated = mode == 1 || mode == 3;
      require(mode >= 0 && mode <= (ring ? 5 : options ? 4 : 1) && Double.isFinite(fraction) && fraction >= 0 &&
              fraction <= 1 && (!indeterminate || fraction == 0));
    }
  }
  private abstract static class Component implements EidosNativeRegistry.Component {
    final View view;
    Component(View view, String label) { this.view = view; view.setContentDescription(label); }
    public View view() { return view; }
    private int spec(float logical, float density) {
      if (!Float.isFinite(logical) || logical < 0) return View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED);
      int pixels = (int) Math.min(0x3fffffff, Math.max(0, (double) logical * density));
      return View.MeasureSpec.makeMeasureSpec(pixels, View.MeasureSpec.AT_MOST);
    }
    public float[] measure(float width, float height) {
      float density = view.getResources().getDisplayMetrics().density;
      int w = spec(width, density), h = spec(height, density);
      view.measure(w, h);
      return new float[] {(float)Math.ceil(view.getMeasuredWidth() / density),
                          (float)Math.ceil(view.getMeasuredHeight() / density)};
    }
  }
  static final class Slider extends SeekBar {
    SliderState model;
    EidosNativeRegistry.Emit emit;
    Slider(Context context, EidosNativeRegistry.Emit emit) {
      super(context); this.emit = emit; setMax(RESOLUTION);
      setMinimumWidth((int) (240 * getResources().getDisplayMetrics().density));
      setOnSeekBarChangeListener(new OnSeekBarChangeListener() {
        public void onStartTrackingTouch(SeekBar bar) {}
        public void onStopTrackingTouch(SeekBar bar) {}
        public void onProgressChanged(SeekBar bar, int progress, boolean user) {
          if (user && model != null) edit(model.min + ((double) progress / RESOLUTION) * (model.max - model.min));
        }
      });
    }
    void update(byte[] bytes) { model = new SliderState(bytes); display(); }
    void display() {
      setProgress((int) Math.round((model.value - model.min) / (model.max - model.min) * RESOLUTION));
      if (android.os.Build.VERSION.SDK_INT >= 30) setStateDescription(model.description());
    }
    void edit(double proposed) {
      if (!isEnabled() || model == null || !Double.isFinite(proposed)) return;
      double value = model.snap(proposed);
      if (value == model.value) { display(); return; }
      byte[] event = model.event(value); model.value = value; display();
      if (emit != null) emit.send(event);
    }
    private boolean semanticKey(int code) {
      return code == android.view.KeyEvent.KEYCODE_DPAD_LEFT || code == android.view.KeyEvent.KEYCODE_DPAD_RIGHT
          || code == android.view.KeyEvent.KEYCODE_DPAD_UP || code == android.view.KeyEvent.KEYCODE_DPAD_DOWN
          || code == android.view.KeyEvent.KEYCODE_MOVE_HOME || code == android.view.KeyEvent.KEYCODE_MOVE_END;
    }
    @Override public boolean onKeyDown(int code, android.view.KeyEvent event) {
      if (model != null && isEnabled() && semanticKey(code)) {
        if (code == android.view.KeyEvent.KEYCODE_MOVE_HOME) edit(model.min);
        else if (code == android.view.KeyEvent.KEYCODE_MOVE_END) edit(model.max);
        else {
          boolean forward = code == android.view.KeyEvent.KEYCODE_DPAD_UP
              || (code == android.view.KeyEvent.KEYCODE_DPAD_RIGHT && getLayoutDirection() != View.LAYOUT_DIRECTION_RTL)
              || (code == android.view.KeyEvent.KEYCODE_DPAD_LEFT && getLayoutDirection() == View.LAYOUT_DIRECTION_RTL);
          edit(model.increment(forward));
        }
        return true;
      }
      return super.onKeyDown(code, event);
    }
    @Override public boolean onKeyUp(int code, android.view.KeyEvent event) {
      if (semanticKey(code)) return isEnabled();
      return super.onKeyUp(code, event);
    }
    @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
      super.onInitializeAccessibilityNodeInfo(info);
      if (model == null) return;
      info.setText(model.description());
      info.setRangeInfo(model.floatRange() ? AccessibilityNodeInfo.RangeInfo.obtain(AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_FLOAT, (float) model.min, (float) model.max, (float) model.value) : null);
      info.removeAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SET_PROGRESS);
      if (isEnabled() && model.floatRange()) info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SET_PROGRESS);
      if (isEnabled()) {
        info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_FORWARD);
        info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_BACKWARD);
      }
    }
    @Override public void onInitializeAccessibilityEvent(AccessibilityEvent event) {
      super.onInitializeAccessibilityEvent(event);
      if (model == null) return;
      event.setItemCount(0); event.setCurrentItemIndex(-1); event.setFromIndex(-1); event.setToIndex(-1);
      event.getText().clear(); event.getText().add(model.description());
    }
    @Override public boolean performAccessibilityAction(int action, Bundle arguments) {
      if (model != null && isEnabled()) {
        if (action == AccessibilityNodeInfo.ACTION_SCROLL_FORWARD || action == AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD) {
          edit(model.increment(action == AccessibilityNodeInfo.ACTION_SCROLL_FORWARD)); return true;
        }
        if (action == AccessibilityNodeInfo.AccessibilityAction.ACTION_SET_PROGRESS.getId()) {
          if (!model.floatRange() || arguments == null || !arguments.containsKey(AccessibilityNodeInfo.ACTION_ARGUMENT_PROGRESS_VALUE)) return false;
          float value = arguments.getFloat(AccessibilityNodeInfo.ACTION_ARGUMENT_PROGRESS_VALUE);
          if (!Float.isFinite(value)) return false;
          edit(value); return true;
        }
      }
      // Never delegate semantic progress actions to SeekBar's normalized index implementation.
      if (action == AccessibilityNodeInfo.AccessibilityAction.ACTION_SET_PROGRESS.getId()
          || action == AccessibilityNodeInfo.ACTION_SCROLL_FORWARD || action == AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD) return false;
      return super.performAccessibilityAction(action, arguments);
    }
  }
  static final class Choice extends Button {
    ChoiceState model;
    PopupMenu popup;
    EidosNativeRegistry.Emit emit;
    Choice(Context context, EidosNativeRegistry.Emit emit) {
      super(context); this.emit = emit; setAllCaps(false); setOnClickListener(view -> open());
    }
    void update(byte[] bytes) {
      ChoiceState next = new ChoiceState(bytes);
      if (model == null || model.revision != next.revision) dismiss();
      model = next; setText(next.selected < 0 ? "—" : next.labels[next.selected]);
      if (android.os.Build.VERSION.SDK_INT >= 30) setStateDescription(getText());
    }
    @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
      super.onInitializeAccessibilityNodeInfo(info);
      info.setText(getText());
      if (android.os.Build.VERSION.SDK_INT < 30) {
        CharSequence label = getContentDescription();
        info.setContentDescription((label == null ? "" : label + ", ") + getText());
      }
    }
    void open() {
      if (!isEnabled() || model == null || model.labels.length == 0) return;
      dismiss(); final ChoiceState captured = model;
      PopupMenu menu = new PopupMenu(getContext(), this); popup = menu;
      for (int i = 0; i < captured.labels.length; i++) menu.getMenu().add(0, i + 1, i, captured.labels[i]).setCheckable(true).setChecked(i == captured.selected);
      menu.setOnMenuItemClickListener(item -> {
        if (isEnabled() && model != null && model.revision == captured.revision && emit != null) emit.send(captured.event(item.getItemId() - 1));
        return true;
      });
      menu.setOnDismissListener(closed -> { if (popup == closed) popup = null; });
      menu.show();
    }
    void dismiss() { if (popup != null) { popup.dismiss(); popup = null; } }
    @Override public void setEnabled(boolean enabled) { super.setEnabled(enabled); if (!enabled) dismiss(); }
    @Override protected void onDetachedFromWindow() { dismiss(); super.onDetachedFromWindow(); }
  }
  private static boolean separatorVertical(byte[] bytes) {
    require(bytes.length == 4);
    int axis = input(bytes).getInt();
    require(axis == 0 || axis == 1);
    return axis == 1;
  }
  static final class Separator extends View {
    final boolean vertical;
    final android.graphics.drawable.Drawable divider;
    Separator(Context context, byte[] properties) {
      super(context);
      vertical = separatorVertical(properties);
      setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
      setFocusable(false);
      setClickable(false);
      android.content.res.TypedArray theme = context.obtainStyledAttributes(
          new int[]{android.R.attr.listDivider, android.R.attr.colorForeground});
      android.graphics.drawable.Drawable line = theme.getDrawable(0);
      divider = line != null ? line : new android.graphics.drawable.ColorDrawable(
          (theme.getColor(1, android.graphics.Color.GRAY) & 0xffffff) | 0x33000000);
      theme.recycle();
    }
    @Override protected void onDraw(Canvas canvas) {
      int length = vertical ? getHeight() : getWidth();
      int offset = ((vertical ? getWidth() : getHeight()) - 1) / 2;
      int saved = canvas.save();
      if (vertical) {
        canvas.translate(0, getHeight());
        canvas.rotate(-90);
      }
      divider.setBounds(0, offset, length, offset + 1);
      divider.draw(canvas);
      canvas.restoreToCount(saved);
    }
  }
  static final class Ring extends View {
    private final Paint ink = new Paint(Paint.ANTI_ALIAS_FLAG);
    private ProgressState model;
    boolean suspended;
    Ring(Context context) {
      super(context);
      setFocusable(false);
      setClickable(false);
      ink.setStyle(Paint.Style.STROKE);
      ink.setStrokeCap(Paint.Cap.ROUND);
      android.content.res.TypedArray colors = context.obtainStyledAttributes(new int[]{android.R.attr.colorAccent});
      ink.setColor(colors.getColor(0, android.graphics.Color.GRAY));
      colors.recycle();
    }
    void update(byte[] bytes) {
      model = new ProgressState(bytes, false, true);
      setImportantForAccessibility(model.decorative ? IMPORTANT_FOR_ACCESSIBILITY_NO : IMPORTANT_FOR_ACCESSIBILITY_YES);
      if (android.os.Build.VERSION.SDK_INT >= 30)
        setStateDescription(model.indeterminate ? null : java.text.NumberFormat.getPercentInstance().format(model.fraction));
      if (!model.decorative) sendAccessibilityEvent(AccessibilityEvent.TYPE_WINDOW_CONTENT_CHANGED);
      invalidate();
    }
    @Override protected void onMeasure(int width, int height) {
      int size = Math.round(24 * getResources().getDisplayMetrics().density);
      setMeasuredDimension(resolveSize(size, width), resolveSize(size, height));
    }
    @Override protected void onDraw(Canvas canvas) {
      if (model == null) return;
      float x = getWidth() / 2f, y = getHeight() / 2f;
      float size = Math.min(getWidth(), getHeight()), radius = size * .4375f;
      ink.setStrokeWidth(size / 8f);
      int alpha = ink.getAlpha();
      ink.setAlpha(alpha / 5);
      canvas.drawCircle(x, y, radius, ink);
      ink.setAlpha(alpha);
      float start = -90;
      if (!suspended && model.animated && isAttachedToWindow() && isShown() && getWindowVisibility() == VISIBLE
          && android.animation.ValueAnimator.areAnimatorsEnabled()) {
        start += (getDrawingTime() % 1000) * .36f;
        postInvalidateOnAnimation();
      }
      float sweep = model.indeterminate ? 108 : (float)(360 * model.fraction);
      if (sweep > 0) canvas.drawArc(x-radius, y-radius, x+radius, y+radius, start, sweep, false, ink);
    }
    @Override public boolean dispatchTouchEvent(android.view.MotionEvent event) { return false; }
    @Override public CharSequence getAccessibilityClassName() { return ProgressBar.class.getName(); }
    @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
      super.onInitializeAccessibilityNodeInfo(info);
      if (model != null && !model.indeterminate)
        info.setRangeInfo(AccessibilityNodeInfo.RangeInfo.obtain(
            AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_FLOAT, 0, 1, (float) model.fraction));
    }
  }
  static final class Progress extends ProgressBar {
    boolean spinning, unknown, disposed, suspended;
    double fraction;
    final boolean options;
    Progress(Context context, boolean options) {
      super(context, null, android.R.attr.progressBarStyleHorizontal); setMax(RESOLUTION);
      this.options = options;
      setMinimumWidth((int) (200 * getResources().getDisplayMetrics().density));
    }
    void update(byte[] bytes) {
      ProgressState model = new ProgressState(bytes, options);
      if (options) setImportantForAccessibility(model.decorative ? IMPORTANT_FOR_ACCESSIBILITY_NO : IMPORTANT_FOR_ACCESSIBILITY_AUTO);
      // ProgressBar may restart its own indeterminate drawable on attach. An
      // inactive indicator uses the empty horizontal track instead.
      unknown = model.indeterminate;
      spinning = model.animated;
      fraction = model.fraction;
      if (android.os.Build.VERSION.SDK_INT >= 30) setStateDescription(unknown ? "In progress" : java.text.NumberFormat.getPercentInstance().format(model.fraction));
      setIndeterminate(spinning); setProgress((int) Math.round(model.fraction * RESOLUTION));
      refresh();
    }
    void refresh() {
      android.graphics.drawable.Drawable drawable = getIndeterminateDrawable();
      if (drawable instanceof android.graphics.drawable.Animatable) {
        android.graphics.drawable.Animatable animation = (android.graphics.drawable.Animatable) drawable;
        if (spinning && !disposed && !suspended && isAttachedToWindow() && isShown() && getWindowVisibility() == View.VISIBLE) animation.start(); else animation.stop();
      }
    }
    @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
      super.onInitializeAccessibilityNodeInfo(info);
      info.setRangeInfo(unknown ? null : AccessibilityNodeInfo.RangeInfo.obtain(AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_FLOAT, 0, 1, (float) fraction));
      info.setText(unknown ? "In progress" : Double.toString(fraction));
    }
    @Override public void onInitializeAccessibilityEvent(AccessibilityEvent event) {
      super.onInitializeAccessibilityEvent(event);
      event.setItemCount(0); event.setCurrentItemIndex(-1); event.setFromIndex(-1); event.setToIndex(-1);
      event.getText().clear(); event.getText().add(unknown ? "In progress" : Double.toString(fraction));
    }
    @Override protected void onAttachedToWindow() { super.onAttachedToWindow(); refresh(); }
    @Override protected void onDetachedFromWindow() { super.onDetachedFromWindow(); refresh(); }
    @Override protected void onVisibilityChanged(View changed, int visibility) { super.onVisibilityChanged(changed, visibility); refresh(); }
    @Override protected void onWindowVisibilityChanged(int visibility) { super.onWindowVisibilityChanged(visibility); refresh(); }
  }
  static EidosNativeRegistry.Factory factory(String name, int version) {
    if (version != 1) return null;
    switch (name) {
    case "dev.eidos.slider": return (context, label, properties, emit, invalidate) -> {
      Slider control = new Slider(context, emit);
      Component component = new Component(control, label) {
        public void update(byte[] bytes) { control.update(bytes); }
        public void dispose() { control.emit = null; control.setOnSeekBarChangeListener(null); }
      };
      component.update(properties); return component;
    };
    case "dev.eidos.tabs":
    case "dev.eidos.toolbar": return (context, label, properties, emit, invalidate) -> {
      NativeNavigation control = new NativeNavigation(context, name.equals("dev.eidos.tabs"), emit);
      Component component = new Component(control, label) {
        public void update(byte[] bytes) { control.update(bytes); }
        public void dispose() { control.dispose(); }
        public EidosNativeRegistry.KeyboardState keyboardState() {
          return EidosNativeRegistry.KeyboardState.NAVIGATION;
        }
      };
      component.update(properties); return component;
    };
    case "dev.eidos.segmented": return (context, label, properties, emit, invalidate) -> {
      NativeFields.Segments control = new NativeFields.Segments(context, emit);
      Component component = new Component(control, label) {
        public void update(byte[] bytes) { control.update(bytes); }
        public void dispose() { control.dispose(); }
        public EidosNativeRegistry.KeyboardState keyboardState() {
          return EidosNativeRegistry.KeyboardState.NAVIGATION;
        }
      };
      component.update(properties); return component;
    };
    case "dev.eidos.choice": return (context, label, properties, emit, invalidate) -> {
      Choice control = new Choice(context, emit);
      Component component = new Component(control, label) {
        public void update(byte[] bytes) { control.update(bytes); }
        public void dispose() { control.dismiss(); control.emit = null; control.setOnClickListener(null); }
      };
      component.update(properties); return component;
    };
    case "dev.eidos.separator": return (context, label, properties, emit, invalidate) -> {
      Separator line = new Separator(context, properties);
      return new Component(line, null) {
        public void update(byte[] bytes) { require(separatorVertical(bytes) == line.vertical); }
        public float[] measure(float width, float height) {
          return line.vertical ? new float[]{1, 0} : new float[]{0, 1};
        }
        public void dispose() {}
      };
    };
    case "dev.eidos.progress-ring": return (context, label, properties, emit, invalidate) -> {
      Ring ring = new Ring(context);
      Component component = new Component(ring, label) {
        public void update(byte[] bytes) { ring.update(bytes); }
        public void dispose() { ring.model = null; }
      };
      component.update(properties); return component;
    };
    case "dev.eidos.progress":
    case "dev.eidos.progress-options": return (context, label, properties, emit, invalidate) -> {
      Progress control = new Progress(context, name.equals("dev.eidos.progress-options"));
      Component component = new Component(control, label) {
        public void update(byte[] bytes) { control.update(bytes); }
        public void dispose() { control.disposed = true; control.setIndeterminate(false); control.refresh(); }
      };
      component.update(properties); return component;
    };
    default: return null;
    }
  }
}
