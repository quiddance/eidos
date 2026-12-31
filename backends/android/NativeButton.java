package dev.eidos;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.drawable.Drawable;
import android.util.TypedValue;
import android.view.View;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.FrameLayout;
import java.util.function.IntConsumer;
import java.util.function.IntPredicate;

/** Keep Android's Button responsible for ripple, keyboard, focus and accessibility. */
final class NativeButton extends Button {
  private IntConsumer observer;
  private int reported = -1;
  private ColorStateList original;
  private Drawable normal;

  void retheme(Button defaults) {
    original = defaults.getTextColors();
    normal = defaults.getBackground();
    prominent = plain = null;
    rowBackground = null;
    setBackground(presentation(style));
  }
  private Button prominent, plain;
  EidosViewHost.NativeContainer content;
  FrameLayout mount;

  private static final int TOGGLE = 1, LINK = 2, MENU = 3, SPLIT_MENU = 4,
      SPLIT_PRIMARY = 5, DISCLOSURE = 6, PICKER = 7;
  private final int role;

  NativeButton(Context context, int role) {
    super(context);
    this.role = role;
    toggleAction = role == TOGGLE;
    if (role == LINK) {
      setAllCaps(false);
      setPaintFlags(getPaintFlags() | android.graphics.Paint.UNDERLINE_TEXT_FLAG);
    }
    if (opensMenu() || role == DISCLOSURE) {
      float density = getResources().getDisplayMetrics().density;
      int size = Math.round(16 * density);
      android.graphics.Path path = new android.graphics.Path();
      path.moveTo(3, 6);
      path.lineTo(13, 6);
      path.lineTo(8, 11);
      path.close();
      Drawable arrow = new android.graphics.drawable.ShapeDrawable(
          new android.graphics.drawable.shapes.PathShape(path, 16, 16)) {
        @Override public void draw(android.graphics.Canvas canvas) {
          getPaint().setColor(getCurrentTextColor());
          int save = canvas.save();
          if (NativeButton.this.role == DISCLOSURE && !expanded)
            canvas.rotate(getLayoutDirection() == LAYOUT_DIRECTION_RTL ? 90 : -90,
                          getBounds().exactCenterX(), getBounds().exactCenterY());
          super.draw(canvas);
          canvas.restoreToCount(save);
        }
      };
      arrow.setBounds(0, 0, size, size);
      setCompoundDrawablePadding(Math.round(4 * density));
      setCompoundDrawablesRelative(null, null, arrow, null);
    }
    original = getTextColors();
    normal = getBackground();
  }

  boolean splitPrimary() { return role == SPLIT_PRIMARY; }

  private boolean opensMenu() { return role == MENU || role == SPLIT_MENU || role == PICKER; }

  void actionState(int type, boolean checked) {
    if (type == 2) {
      branch = true;
      expanded = checked;
      invalidate();
      if (android.os.Build.VERSION.SDK_INT >= 30)
        setStateDescription(expanded ? "Expanded" : "Collapsed");
    } else if (type == 0) {
      toggleAction = true;
      actionState = checked;
      setSelected(checked);
    } else if (android.os.Build.VERSION.SDK_INT >= 30) {
      setStateDescription(checked ? "Visited link" : "Link");
    }
  }

  void compose(String label) {
    setContentDescription(label);
    mount = new FrameLayout(getContext());
    mount.setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
    content = new EidosViewHost.NativeContainer(getContext()) {
      @Override public boolean dispatchTouchEvent(android.view.MotionEvent e) { return false; }
      @Override public boolean dispatchHoverEvent(android.view.MotionEvent e) { return false; }
    };
    content.setDescendantFocusability(ViewGroup.FOCUS_BLOCK_DESCENDANTS);
    content.setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);
    // Keep decorations above the elevated button even during its press animation.
    content.setOutlineProvider(null);
    content.setTranslationZ(getElevation() + 16 * getResources().getDisplayMetrics().density);
    mount.addView(this, -1, -1);
    mount.addView(content, -1, -1);
  }

  IntPredicate navigation;
  private boolean branch, expanded;
  boolean toggleAction;
  boolean actionState;

  private String accessibilityHint;

  void accessibilityHint(String text) {
    String hint = text.isEmpty() ? null : text;
    if (android.text.TextUtils.equals(accessibilityHint, hint)) return;
    accessibilityHint = hint;
    sendAccessibilityEvent(android.view.accessibility.AccessibilityEvent.TYPE_WINDOW_CONTENT_CHANGED);
  }

  void itemInfo(String label, int role, boolean expanded) {
    branch = role == 2;
    this.expanded = expanded;
    setContentDescription(label);
  }

  @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
    super.onInitializeAccessibilityNodeInfo(info);
    if (info.getHintText() == null) info.setHintText(accessibilityHint);
    if (opensMenu()) info.setCanOpenPopup(true);
    if (role == SPLIT_PRIMARY || role == SPLIT_MENU)
      info.setCollectionItemInfo(AccessibilityNodeInfo.CollectionItemInfo.obtain(
          0, 1, role == SPLIT_PRIMARY ? 0 : 1, 1, false, false));
    if (toggleAction) {
      info.setClassName("android.widget.ToggleButton");
      info.setCheckable(true);
      info.setChecked(actionState);
    }
    if (branch && android.os.Build.VERSION.SDK_INT >= 36) {
      // Compile against older SDKs too. Query only when accessibility requests a branch.
      try {
        Class<AccessibilityNodeInfo> type = AccessibilityNodeInfo.class;
        int state = type.getField(expanded ? "EXPANDED_STATE_FULL" : "EXPANDED_STATE_COLLAPSED").getInt(null);
        type.getMethod("setExpandedState", int.class).invoke(info, state);
      } catch (ReflectiveOperationException ignored) {
        // Expand and collapse remain available as standard accessibility actions.
      }
    }
    if (branch && (navigation != null || role == DISCLOSURE) && isEnabled())
      info.addAction(expanded ? AccessibilityNodeInfo.AccessibilityAction.ACTION_COLLAPSE
                              : AccessibilityNodeInfo.AccessibilityAction.ACTION_EXPAND);
  }

  @Override public boolean performAccessibilityAction(int action, android.os.Bundle args) {
    if (branch && isEnabled() && (navigation != null || role == DISCLOSURE) &&
        action == (expanded ? AccessibilityNodeInfo.ACTION_COLLAPSE : AccessibilityNodeInfo.ACTION_EXPAND))
      return role == DISCLOSURE ? performClick() : navigation.test(expanded ? 4 : 8);
    return super.performAccessibilityAction(action, args);
  }

  boolean listRow;
  private int style;
  private Drawable rowBackground;

  void selectRow(boolean selected, boolean explicitTint) {
    listRow = true;
    setSelected(selected);
    if ((style & 256) == 0) {
      setStateListAnimator(null);
      setElevation(0);
      setTranslationZ(0);
    }
    if ((style & (53 | 8192 | (1 << 15))) == 0) setBackground(rowBackground());
    if (!explicitTint && (style & (5 << 15)) == 0) setTextColor(rowColors());
  }

  private int accent() {
    return NativeFields.color(getContext(), android.R.attr.colorAccent, original.getDefaultColor());
  }

  private ColorStateList rowColors() {
    return new ColorStateList(new int[][] {{-android.R.attr.state_enabled}, {android.R.attr.state_selected}, {}},
        new int[] {original.getColorForState(new int[]{-android.R.attr.state_enabled}, original.getDefaultColor()),
                   accent(), original.getDefaultColor()});
  }

  private Drawable rowBackground() {
    if (rowBackground == null) {
      android.graphics.drawable.GradientDrawable shape = new android.graphics.drawable.GradientDrawable();
      shape.setColor(new ColorStateList(new int[][] {{android.R.attr.state_selected}, {}},
          new int[] {(accent() & 0xffffff) | 0x20000000, 0}));
      int highlight = NativeFields.color(getContext(), android.R.attr.colorControlHighlight, 0x33000000);
      rowBackground = new android.graphics.drawable.RippleDrawable(ColorStateList.valueOf(highlight),
          shape, new android.graphics.drawable.ColorDrawable(0xffffffff));
    }
    return rowBackground;
  }

  Drawable presentation(int mask) {
    style = mask;
    ColorStateList colors = listRow ? rowColors() : original;
    Drawable background = listRow ? rowBackground() : normal;
    if ((mask & (1 << 15)) != 0) {
      if (prominent == null)
        prominent = new Button(getContext(), null, 0, android.R.style.Widget_Material_Button_Colored);
      background = prominent.getBackground();
      colors = prominent.getTextColors();
    } else if (!listRow && (mask & (1 << 16)) != 0) {
      if (plain == null)
        plain = new Button(getContext(), null, android.R.attr.borderlessButtonStyle);
      background = plain.getBackground();
      colors = plain.getTextColors();
    } else if ((mask & (1 << 17)) != 0) {
      TypedValue color = new TypedValue();
      if (getContext().getTheme().resolveAttribute(android.R.attr.colorError, color, true)) {
        colors = new ColorStateList(new int[][] {{android.R.attr.state_enabled}, {}},
            new int[] {color.data, original.getColorForState(new int[]{-android.R.attr.state_enabled}, original.getDefaultColor())});
      }
    }
    setTextColor(colors);
    return background;
  }

  void observe(IntConsumer listener) {
    observer = listener;
    if (listener != null) report();
  }

  @Override protected void drawableStateChanged() {
    super.drawableStateChanged();
    if (observer != null) report();
  }

  private void report() {
    int next = !isEnabled() ? 4 : ((isHovered() ? 1 : 0) | (isPressed() ? 2 : 0));
    if (reported == next) return;
    reported = next;
    post(() -> { if (observer != null) observer.accept(next); });
  }
}
