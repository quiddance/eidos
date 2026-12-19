package dev.eidos;

import android.app.Activity;
import android.app.Dialog;
import android.graphics.Rect;
import android.graphics.drawable.ColorDrawable;
import android.view.Gravity;
import android.view.Window;
import android.view.WindowManager;
import android.widget.PopupWindow;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.os.Handler;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewTreeObserver;
import android.view.accessibility.AccessibilityManager;
import android.view.inputmethod.InputMethodManager;
import android.widget.FrameLayout;
import java.util.ArrayList;
import java.util.IdentityHashMap;

final class NativeOverlays {
  private static final int DRAWER = 5;
  private final EidosViewHost host;
  private final Handler handler;
  private final ArrayList<Layer> layers = new ArrayList<>();
  private final IdentityHashMap<View, Block> blocked = new IdentityHashMap<>();

  private static final class Block {
    final int accessibility, focus;
    Block(View child) {
      accessibility = child.getImportantForAccessibility();
      focus = child instanceof ViewGroup ? ((ViewGroup)child).getDescendantFocusability() : 0;
      child.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);
      if (child instanceof ViewGroup)
        ((ViewGroup)child).setDescendantFocusability(ViewGroup.FOCUS_BLOCK_DESCENDANTS);
    }
    void restore(View child) {
      child.setImportantForAccessibility(accessibility);
      if (child instanceof ViewGroup) ((ViewGroup)child).setDescendantFocusability(focus);
    }
  }

  NativeOverlays(EidosViewHost host, Handler handler) {
    this.host = host;
    this.handler = handler;
  }

  private final class Layer implements ViewTreeObserver.OnPreDrawListener {
    final int id, kind;
    final ViewGroup panel, parent;
    final View opener, previous;
    final Rect bounds = new Rect();
    final Runnable dismiss;
    View backdrop, slot;
    boolean outside;
    Dialog dialog;
    PopupWindow popup;
    FrameLayout content;
    int width, height;

    void mountWindow() {
      slot = new View(host);
      slot.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
      slot.setVisibility(View.INVISIBLE);
      int index = parent.indexOfChild(panel);
      parent.removeView(panel);
      parent.addView(slot, index, panel.getLayoutParams());
      content = new FrameLayout(host) {
        @Override public void requestChildFocus(View child, View focused) {
          super.requestChildFocus(child, focused);
          host.overlayFocusChanged();
        }
        @Override public void clearChildFocus(View child) {
          super.clearChildFocus(child);
          host.overlayFocusChanged();
        }
        @Override public void onWindowFocusChanged(boolean focused) {
          super.onWindowFocusChanged(focused);
          host.overlayFocusChanged();
        }
        @Override public boolean dispatchKeyEvent(KeyEvent event) {
          return key(event) || super.dispatchKeyEvent(event);
        }
      };
      content.addView(panel, -1, -1);
    }

    void syncWindow() {
      if (!slot.isAttachedToWindow()) return;
      Activity owner = NativeWindows.owner(host);
      if (owner == null || owner.isFinishing() || owner.isDestroyed()) return;
      int w = slot.getLayoutParams().width, h = slot.getLayoutParams().height;
      if (w <= 0 || h <= 0) return;
      boolean resize = width != w || height != h;
      width = w;
      height = h;
      if (kind == 1) {
        if (!opener.isAttachedToWindow()) return;
        if (popup != null) {
          if (resize) popup.update(opener, (opener.getWidth() - w) / 2, dp(8), w, h);
          return;
        }
        popup = new PopupWindow(content, w, h, true);
        popup.setBackgroundDrawable(new ColorDrawable(0));
        popup.setElevation(dp(8));
        popup.setOutsideTouchable(true);
        popup.setInputMethodMode(PopupWindow.INPUT_METHOD_NEEDED);
        popup.setOnDismissListener(dismiss::run);
        popup.showAsDropDown(opener, (opener.getWidth() - w) / 2, dp(8), Gravity.LEFT);
      } else {
        if (dialog == null) {
          dialog = new Dialog(host);
          dialog.requestWindowFeature(Window.FEATURE_NO_TITLE);
          dialog.setCanceledOnTouchOutside(outside);
          dialog.setOnCancelListener(ignored -> dismiss.run());
          dialog.setContentView(content);
          Window window = dialog.getWindow();
          window.setBackgroundDrawable(new ColorDrawable(0));
          window.setGravity(kind == 3 ? Gravity.BOTTOM : Gravity.CENTER);
          window.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE);
          dialog.show();
          resize = true;
        }
        if (resize) dialog.getWindow().setLayout(w, h);
      }
    }

    void releaseWindow() {
      if (popup != null) {
        popup.setOnDismissListener(null);
        popup.setExitTransition(null);
        popup.dismiss();
        popup = null;
      }
      if (dialog != null) {
        dialog.setOnCancelListener(null);
        dialog.dismiss();
        dialog = null;
      }
      if (content != null && content.getParent() instanceof ViewGroup)
        ((ViewGroup)content.getParent()).removeView(content);
      focusPending = true;
    }
    boolean focusPending;
    Layer(int id, int kind, ViewGroup panel, View opener) {
      this.id = id;
      this.kind = kind;
      this.panel = panel;
      this.parent = (ViewGroup)panel.getParent();
      this.opener = opener;
      previous = parent.findFocus();
      dismiss = () -> {
        if (layers.contains(this) && (kind == 4 || this == top())) host.overlayEvent(id, 5);
      };
    }

    @Override public boolean onPreDraw() {
      if (kind == DRAWER) {
        if (panel.getWidth() == 0) return true;
        panel.getViewTreeObserver().removeOnPreDrawListener(this);
        if (android.animation.ValueAnimator.areAnimatorsEnabled()) {
          panel.setTranslationX(panel.getWidth());
          panel.animate().translationX(0).setDuration(220)
              .setInterpolator(new android.view.animation.DecelerateInterpolator()).start();
          backdrop.setAlpha(0);
          backdrop.animate().alpha(1).setDuration(180).start();
        }
        return true;
      }
      if (opener == null || !opener.isShown() || !panel.isShown() || !opener.isAttachedToWindow()) return true;
      // Native scrolling moves the anchor independently of Taffy's document coordinates.
      opener.getDrawingRect(bounds);
      parent.offsetDescendantRectToMyCoords(opener, bounds);
      int gap = dp(8), w = panel.getWidth(), h = panel.getHeight();
      int below = parent.getHeight() - bounds.bottom;
      int y = below >= h + gap || below >= bounds.top ? bounds.bottom + gap : bounds.top - h - gap;
      int x = bounds.centerX() - w / 2;
      panel.setTranslationX(Math.max(0, Math.min(x, parent.getWidth() - w)) - panel.getLeft());
      panel.setTranslationY(Math.max(0, Math.min(y, parent.getHeight() - h)) - panel.getTop());
      return true;
    }
  }

  private int dp(int value) {
    return Math.round(value * host.getResources().getDisplayMetrics().density);
  }

  private Layer top() {
    for (int i = layers.size() - 1; i >= 0; i--)
      if (layers.get(i).kind != 4) return layers.get(i);
    return null;
  }

  boolean modal() { return top() != null; }
  View focused() { return top().panel.findFocus(); }
  boolean inWindow() { return modal() && top().slot != null; }
  void focusables(ArrayList<View> list, int direction, int mode) {
    top().panel.addFocusables(list, direction, mode);
  }
  boolean back() {
    Layer layer = top();
    if (layer == null) return false;
    layer.dismiss.run();
    return true;
  }

  boolean key(KeyEvent event) {
    if (!modal() || event.getKeyCode() != KeyEvent.KEYCODE_ESCAPE) return false;
    if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) back();
    return true;
  }

  // A theme can set only the radius, only the surface color, or both.
  void surface(View panel, int kind, int mask, int background, float radius) {
    GradientDrawable surface = new GradientDrawable();
    surface.setColor((mask & 1) != 0 ? background :
        NativeFields.color(host, android.R.attr.colorBackgroundFloating, 0xfffafafa));
    surface.setCornerRadius((mask & 32) != 0 ? radius : dp(kind == 2 || kind == 3 ? 24 : 12));
    panel.setBackground(surface);
    panel.setClipToOutline(true);
  }

  View present(int id, int kind, ViewGroup panel, View opener, String label, boolean outside, int duration) {
    Layer layer = new Layer(id, kind, panel, opener);
    layers.add(layer);
    if (kind == 4) {
      panel.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);
      panel.post(() -> {
        if (layers.contains(layer)) panel.announceForAccessibility(label);
      });
      if (duration > 0) {
        AccessibilityManager manager = host.getSystemService(AccessibilityManager.class);
        if (Build.VERSION.SDK_INT >= 29 && manager != null)
          duration = manager.getRecommendedTimeoutMillis(duration, AccessibilityManager.FLAG_CONTENT_TEXT);
        handler.postDelayed(layer.dismiss, duration);
      }
      return null;
    }
    if (Build.VERSION.SDK_INT >= 28) panel.setAccessibilityPaneTitle(label);
    panel.setClickable(true);
    panel.setFocusableInTouchMode(true);
    // A drawer starts in browse mode, even if the page underneath was editing.
    panel.setDescendantFocusability(kind == DRAWER
        ? ViewGroup.FOCUS_BEFORE_DESCENDANTS : ViewGroup.FOCUS_AFTER_DESCENDANTS);
    if (kind == DRAWER && panel.isAttachedToWindow())
      host.getSystemService(InputMethodManager.class).hideSoftInputFromWindow(panel.getWindowToken(), 0);
    layer.focusPending = true;
    // A drawer shares the owner's safe viewport, including keyboard resizing.
    if (kind != DRAWER && NativeWindows.owner(host) instanceof EidosHost &&
        (kind != 1 || (opener != null && outside))) {
      layer.outside = outside;
      layer.mountWindow();
      return layer.slot;
    }
    View scrim = new View(host);
    layer.backdrop = scrim;
    if (kind != 1) scrim.setBackgroundColor(0x66000000);
    scrim.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
    scrim.setOnClickListener(v -> { if (outside) layer.dismiss.run(); });
    layer.parent.addView(scrim, layer.parent.indexOfChild(panel), new FrameLayout.LayoutParams(-1, -1));
    if (kind == 1 || kind == DRAWER) panel.getViewTreeObserver().addOnPreDrawListener(layer);
    return null;
  }

  void sync() {
    if (layers.isEmpty() && blocked.isEmpty()) return;
    Layer modal = top();
    if (modal != null) {
      for (int i = 0; i < modal.parent.getChildCount(); i++) {
        View child = modal.parent.getChildAt(i);
        if (child == modal.panel || child == modal.backdrop) continue;
        if (!blocked.containsKey(child)) blocked.put(child, new Block(child));
      }
    }
    blocked.entrySet().removeIf(entry -> {
      View child = entry.getKey();
      if (modal != null && child.getParent() != null && child != modal.panel && child != modal.backdrop)
        return false;
      entry.getValue().restore(child);
      return true;
    });
    int level = 0;
    for (Layer layer : layers) {
      if (layer.slot != null) {
        layer.syncWindow();
        continue;
      }
      if (layer.backdrop != null) layer.backdrop.setElevation(dp(32 + level));
      layer.panel.setTranslationZ(dp(40 + level));
      level += 16;
    }
    if (modal != null && modal.focusPending && modal.panel.isAttachedToWindow()) {
      modal.focusPending = false;
      modal.panel.post(() -> {
        if (modal == top() && !modal.panel.hasFocus()) modal.panel.requestFocus();
      });
    }
  }

  void remove(int id, boolean closing) {
    for (int i = 0; i < layers.size(); i++) {
      Layer layer = layers.get(i);
      if (layer.id != id) continue;
      boolean active = layer == top();
      layers.remove(i);
      handler.removeCallbacks(layer.dismiss);
      if (layer.slot != null) layer.releaseWindow();
      else if (layer.kind == 1 || layer.kind == DRAWER)
        layer.panel.getViewTreeObserver().removeOnPreDrawListener(layer);
      if (layer.kind == DRAWER) {
        if (layer.panel.hasFocus() && layer.panel.isAttachedToWindow())
          host.getSystemService(InputMethodManager.class).hideSoftInputFromWindow(layer.panel.getWindowToken(), 0);
        layer.panel.animate().cancel();
        layer.backdrop.animate().cancel();
      }
      if (layer.backdrop != null) layer.parent.removeView(layer.backdrop);
      if (active && !closing) {
        Layer next = top();
        layer.parent.post(() -> {
          if (top() != next) return;
          View restore = layer.opener != null && layer.opener.isShown() ? layer.opener : layer.previous;
          if (restore != null && restore.isShown()) restore.requestFocus();
        });
      }
      return;
    }
  }
  void detach() {
    for (int i = layers.size() - 1; i >= 0; i--) layers.get(i).releaseWindow();
  }

  void close() {
    while (!layers.isEmpty()) remove(layers.get(0).id, true);
    sync();
  }
}
