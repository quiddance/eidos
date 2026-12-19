package dev.eidos;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.inputmethod.EditorInfo;
import android.widget.*;

final class NativeFields {
  private static int dp(Context c, int n) {
    return Math.round(c.getResources().getDisplayMetrics().density * n);
  }

  static int color(Context c, int attr, int fallback) {
    android.content.res.TypedArray a = c.obtainStyledAttributes(new int[]{attr});
    int value = a.getColor(0, fallback);
    a.recycle();
    return value;
  }

  static TextView badge(Context c, String text, String label) {
    TextView view = new TextView(c) {
      @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
        super.onInitializeAccessibilityNodeInfo(info);
        if (!label.isEmpty()) info.setContentDescription(label + ", " + getText());
      }
    };
    view.setTextSize(12);
    view.setSingleLine(true);
    view.setGravity(Gravity.CENTER);
    view.setMinWidth(dp(c, 20));
    view.setMinHeight(dp(c, 20));
    view.setPadding(dp(c, 6), dp(c, 2), dp(c, 6), dp(c, 2));
    int fill = color(c, android.R.attr.colorAccent, 0xff006a60);
    GradientDrawable shape = new GradientDrawable();
    shape.setCornerRadius(dp(c, 100));
    shape.setColor(fill);
    view.setBackground(shape);
    view.setTextColor(Color.luminance(fill) > .179 ? Color.BLACK : Color.WHITE);
    view.setText(text);
    return view;
  }

  static final class Search extends EditText {
    final FrameLayout mount;
    final ImageButton clear;
    Search(Context c) {
      super(c);
      mount = new FrameLayout(c);
      mount.setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
      setMinHeight(dp(c, 48));
      setImeOptions(EditorInfo.IME_ACTION_SEARCH);
      setCompoundDrawablesRelativeWithIntrinsicBounds(android.R.drawable.ic_menu_search, 0, 0, 0);
      setCompoundDrawableTintList(getHintTextColors());
      setCompoundDrawablePadding(dp(c, 8));
      setPaddingRelative(getPaddingStart(), getPaddingTop(), dp(c, 48), getPaddingBottom());
      mount.addView(this, -1, -1);
      clear = new ImageButton(c, null, android.R.attr.borderlessButtonStyle);
      clear.setImageResource(android.R.drawable.ic_menu_close_clear_cancel);
      clear.setImageTintList(getHintTextColors());
      clear.setContentDescription("Clear search");
      clear.setVisibility(INVISIBLE);
      clear.setOnClickListener(v -> { requestFocus(); getText().clear(); });
      mount.addView(clear, new FrameLayout.LayoutParams(dp(c, 48), dp(c, 48),
          Gravity.END | Gravity.CENTER_VERTICAL));
    }
    @Override protected void onTextChanged(CharSequence s, int start, int before, int count) {
      super.onTextChanged(s, start, before, count);
      if (clear != null) clear.setVisibility(s.length() == 0 ? INVISIBLE : VISIBLE);
    }
    @Override public void setEnabled(boolean enabled) {
      super.setEnabled(enabled);
      if (clear != null) clear.setEnabled(enabled);
    }
  }

  static void describe(View view, String label, String help, boolean invalid, boolean required) {
    view.setAccessibilityDelegate(new View.AccessibilityDelegate() {
      @Override public void onInitializeAccessibilityNodeInfo(View v, AccessibilityNodeInfo info) {
        super.onInitializeAccessibilityNodeInfo(v, info);
        String hint = label + (required ? " *" : "");
        if (!invalid && !help.isEmpty()) hint += ", " + help;
        info.setHintText(hint);
        info.setContentInvalid(invalid);
        info.setError(invalid ? help : null);
        // Older compile SDKs only expose the hint. Keep that fallback on older devices.
        if (required && android.os.Build.VERSION.SDK_INT >= 36) {
          try {
            AccessibilityNodeInfo.class.getMethod("setFieldRequired", boolean.class).invoke(info, true);
          } catch (ReflectiveOperationException ignored) {
            // The required mark remains in the hint.
          }
        }
      }
    });
    view.sendAccessibilityEvent(android.view.accessibility.AccessibilityEvent.TYPE_WINDOW_CONTENT_CHANGED);
  }

  static final class Mark extends CheckBox {
    private final android.graphics.Paint dash = new android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG);
    private boolean mixed;

    Mark(Context c) { super(c); }

    void update(int state) {
      setChecked(state == 1);
      if (mixed == (state == 2)) return;
      mixed = state == 2;
      if (android.os.Build.VERSION.SDK_INT >= 30) setStateDescription(mixed ? "Mixed" : null);
      else setContentDescription(mixed ? getText() + ", Mixed" : null);
      invalidate();
    }

    @Override protected void onDraw(android.graphics.Canvas canvas) {
      super.onDraw(canvas);
      if (!mixed || getButtonDrawable() == null) return;
      android.graphics.Rect bounds = getButtonDrawable().getBounds();
      float x = bounds.exactCenterX(), y = bounds.exactCenterY();
      float radius = Math.min(bounds.width(), bounds.height()) * .2f;
      dash.setColor(getCurrentTextColor());
      canvas.drawRect(x - radius, y - radius / 4, x + radius, y + radius / 4, dash);
    }
  }

  static final class Segments extends RadioGroup {
    private NativeControls.ChoiceState model;
    private EidosNativeRegistry.Emit emit;
    Segments(Context c, EidosNativeRegistry.Emit emit) {
      super(c);
      this.emit = emit;
      setOrientation(HORIZONTAL);
    }
    @Override public void setEnabled(boolean enabled) {
      super.setEnabled(enabled);
      for (int i = 0; i < getChildCount(); i++) getChildAt(i).setEnabled(enabled);
    }
    void dispose() {
      emit = null;
      for (int i = 0; i < getChildCount(); i++) getChildAt(i).setOnClickListener(null);
    }
    void retheme() {
      NativeControls.ChoiceState previous = model;
      model = null;
      if (previous != null) update(previous);
    }
    void update(byte[] bytes) { update(new NativeControls.ChoiceState(bytes)); }
    private void update(NativeControls.ChoiceState next) {
      if (model == null || model.revision != next.revision) {
        boolean restore = hasFocus();
        for (int i = 0; i < getChildCount(); i++) getChildAt(i).setOnClickListener(null);
        clearCheck();
        removeAllViews();
        Context c = getContext();
        int accent = color(c, android.R.attr.colorAccent, 0xff006a60);
        int outline = color(c, android.R.attr.textColorSecondary, 0xff747775);
        for (int i = 0; i < next.labels.length; i++) {
          final int index = i;
          RadioButton item = new RadioButton(c);
          item.setId(View.generateViewId());
          item.setButtonDrawable(null);
          item.setGravity(Gravity.CENTER);
          item.setText(next.labels[i]);
          item.setEnabled(isEnabled());
          item.setSaveEnabled(false);
          item.setMinHeight(dp(c, 48));
          item.setMinWidth(dp(c, 48));
          item.setPadding(dp(c, 12), dp(c, 4), dp(c, 12), dp(c, 4));
          GradientDrawable shape = new GradientDrawable();
          float l = i == 0 ? dp(c, 24) : 0;
          float r = i == next.labels.length - 1 ? dp(c, 24) : 0;
          if (getResources().getConfiguration().getLayoutDirection() == LAYOUT_DIRECTION_RTL) {
            float tmp = l; l = r; r = tmp;
          }
          shape.setCornerRadii(new float[]{l,l,r,r,r,r,l,l});
          shape.setStroke(Math.max(1, dp(c, 1)), outline);
          shape.setColor(new ColorStateList(new int[][]{{android.R.attr.state_checked}, {}},
              new int[]{0x40000000 | (accent & 0xffffff), Color.TRANSPARENT}));
          item.setBackground(new RippleDrawable(ColorStateList.valueOf(
              color(c, android.R.attr.colorControlHighlight, 0x33000000)), shape, null));
          item.setOnClickListener(v -> {
            if (emit != null && isEnabled() && model.revision == next.revision)
              emit.send(model.event(index));
          });
          addView(item, new RadioGroup.LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT, 1));
        }
        if (restore && getChildCount() > 0) getChildAt(Math.max(0, next.selected)).requestFocus();
      }
      model = next;
      if (next.selected < 0) clearCheck(); else check(getChildAt(next.selected).getId());
      for (int i = 0; i < getChildCount(); i++) {
        RadioButton item = (RadioButton)getChildAt(i);
        item.setSelected(i == next.selected);
        item.setPaintFlags(i == next.selected
            ? item.getPaintFlags() | android.graphics.Paint.UNDERLINE_TEXT_FLAG
            : item.getPaintFlags() & ~android.graphics.Paint.UNDERLINE_TEXT_FLAG);
      }
    }
  }
}
