package dev.eidos;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Paint;
import android.view.Menu;
import android.view.MenuItem;
import android.view.View;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.Button;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.TabWidget;
import android.widget.Toolbar;

final class NativeNavigation extends LinearLayout {
  private final Toolbar toolbar;
  private final TabWidget strip;
  private final HorizontalScrollView scroll;
  private EidosNativeRegistry.Emit emit;
  private NativeControls.ChoiceState model;
  private int visibleActions = -1;

  NativeNavigation(Context c, boolean tabs, EidosNativeRegistry.Emit emit) {
    super(c);
    this.emit = emit;
    if (tabs) {
      toolbar = null;
      strip = new TabWidget(c) {
        @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
          super.onInitializeAccessibilityNodeInfo(info);
          info.setCollectionInfo(AccessibilityNodeInfo.CollectionInfo.obtain(
              1, getChildCount(), false, AccessibilityNodeInfo.CollectionInfo.SELECTION_MODE_SINGLE));
        }
      };
      strip.setStripEnabled(false);
      strip.setDividerDrawable((android.graphics.drawable.Drawable)null);
      scroll = new HorizontalScrollView(c);
      scroll.setHorizontalScrollBarEnabled(false);
      scroll.addView(strip);
      addView(scroll, -1, -1);
    } else {
      strip = null;
      scroll = null;
      toolbar = new Toolbar(c);
      toolbar.setContentInsetsRelative(0, 0);
      toolbar.setOnMenuItemClickListener(item -> {
        if (emit == null || !isEnabled() || !isShown()
            || toolbar.getMenu().findItem(item.getItemId()) != item) return false;
        emit.send(model.event(item.getItemId() - 1));
        return true;
      });
      addView(toolbar, -1, -1);
    }
  }

  private Button tab(String text, int index) {
    Context c = getContext();
    Button b = new Button(c, null, android.R.attr.borderlessButtonStyle) {
      @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
        super.onInitializeAccessibilityNodeInfo(info);
        info.setCollectionItemInfo(AccessibilityNodeInfo.CollectionItemInfo.obtain(
            0, 1, index, 1, false, isSelected()));
      }
    };
    b.setEnabled(isEnabled());
    b.setText(text);
    b.setAllCaps(false);
    b.setSingleLine();
    b.setMinWidth(Math.round(48 * getResources().getDisplayMetrics().density));
    ColorStateList colors = b.getTextColors();
    b.setTextColor(new ColorStateList(new int[][] {{-android.R.attr.state_enabled},
        {android.R.attr.state_selected}, {}}, new int[] {
        colors.getColorForState(new int[]{-android.R.attr.state_enabled}, colors.getDefaultColor()),
        NativeFields.color(c, android.R.attr.colorAccent, colors.getDefaultColor()), colors.getDefaultColor()}));
    strip.addView(b, new LinearLayout.LayoutParams(-2, -1));
    // TabWidget installs a TabHost callback. Eidos owns the selected index.
    b.setOnClickListener(v -> {
      if (emit != null && isEnabled() && strip.getChildAt(index) == v)
        emit.send(model.event(index));
    });
    return b;
  }

  void retheme() {
    NativeControls.ChoiceState previous = model;
    model = null;
    if (previous != null) update(previous);
  }
  void update(byte[] bytes) { update(new NativeControls.ChoiceState(bytes)); }
  private void update(NativeControls.ChoiceState next) {
    if (strip != null ? (next.selected == -1) != (next.labels.length == 0) : next.selected != -1)
      throw new IllegalArgumentException("Invalid navigation selection");
    boolean rebuild = model == null || !java.util.Arrays.equals(model.labels, next.labels);
    model = next;
    if (toolbar != null) {
      toolbar.dismissPopupMenus();
      if (!rebuild) return;
      Menu menu = toolbar.getMenu();
      menu.clear();
      visibleActions = -1;
      if (android.os.Build.VERSION.SDK_INT >= 28) menu.setGroupDividerEnabled(true);
      int group = 0;
      for (int i = 0; i < next.labels.length; i++) {
        if (next.labels[i].isEmpty()) group++;
        else {
          MenuItem item = menu.add(group, i + 1, i, next.labels[i]).setEnabled(isEnabled());
          Button action = new Button(getContext(), null, android.R.attr.borderlessButtonStyle);
          action.setText(next.labels[i]);
          action.setSingleLine();
          action.setEnabled(isEnabled());
          action.setOnClickListener(v -> {
            if (isEnabled() && emit != null && menu.findItem(item.getItemId()) == item)
              menu.performIdentifierAction(item.getItemId(), 0);
          });
          item.setActionView(action);
        }
      }
      return;
    }
    if (rebuild) strip.removeAllViews();
    for (int i = 0; i < next.labels.length; i++) {
      Button child = rebuild ? tab(next.labels[i], i) : (Button)strip.getChildAt(i);
      child.setPaintFlags(i == next.selected ? child.getPaintFlags() | Paint.UNDERLINE_TEXT_FLAG
                                            : child.getPaintFlags() & ~Paint.UNDERLINE_TEXT_FLAG);
    }
    if (next.selected >= 0) {
      strip.setCurrentTab(next.selected);
      View child = strip.getChildAt(next.selected);
      child.post(() -> {
        if (child.isSelected() && child.getParent() == strip)
          scroll.scrollTo(child.getLeft() - (scroll.getWidth() - child.getWidth()) / 2, 0);
      });
    }
    requestLayout();
  }

  @Override protected void onMeasure(int width, int height) {
    if (toolbar != null) {
      // The platform presenter budgets against the whole display. A toolbar
      // may be much narrower inside a pane or an embedded application.
      int limit = MeasureSpec.getMode(width) == MeasureSpec.UNSPECIFIED
          ? Integer.MAX_VALUE : MeasureSpec.getSize(width);
      Menu menu = toolbar.getMenu();
      int reserve = Math.round(56 * getResources().getDisplayMetrics().density);
      int used = 0, visible = menu.size();
      for (int i = 0; i < menu.size(); i++) {
        View action = menu.getItem(i).getActionView();
        action.measure(0, height);
        used += action.getMeasuredWidth();
        if (used > limit - reserve) visible = Math.min(visible, i);
        if (used > limit) break;
      }
      if (used <= limit) visible = menu.size();
      if (visibleActions != visible) {
        toolbar.dismissPopupMenus();
        visibleActions = visible;
        for (int i = 0; i < menu.size(); i++)
          menu.getItem(i).setShowAsAction(i < visible
              ? MenuItem.SHOW_AS_ACTION_ALWAYS : MenuItem.SHOW_AS_ACTION_NEVER);
      }
    }
    super.onMeasure(width, height);
  }

  @Override public void setEnabled(boolean enabled) {
    super.setEnabled(enabled);
    if (strip != null) strip.setEnabled(enabled);
    if (toolbar != null) {
      if (!enabled) toolbar.dismissPopupMenus();
      Menu menu = toolbar.getMenu();
      for (int i = 0; i < menu.size(); i++) menu.getItem(i).setEnabled(enabled).getActionView().setEnabled(enabled);
    }
  }

  @Override protected void onVisibilityChanged(View changed, int visibility) {
    super.onVisibilityChanged(changed, visibility);
    if (visibility != VISIBLE && toolbar != null) toolbar.dismissPopupMenus();
  }

  void dispose() {
    emit = null;
    if (toolbar != null) {
      toolbar.dismissPopupMenus();
      toolbar.setOnMenuItemClickListener(null);
    }
  }
}
