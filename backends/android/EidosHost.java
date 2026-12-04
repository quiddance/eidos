package dev.eidos;
import android.app.Activity;
import android.content.res.ColorStateList;
import android.graphics.Outline;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.LayerDrawable;
import android.graphics.drawable.RippleDrawable;
import android.os.Bundle;
import android.text.*;
import android.util.TypedValue;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewOutlineProvider;
import android.widget.*;
import java.nio.charset.StandardCharsets;
import java.util.HashMap;

public final class EidosHost extends Activity {
  static { System.loadLibrary("eidos_app"); }
  private long app;
  private NativeContainer root;
  private static final class NativeContainer extends FrameLayout {
    NativeContainer(android.content.Context context) { super(context); }
    void move(View child, int index) {
      detachViewFromParent(child);
      attachViewToParent(child, Math.min(index, getChildCount()),
                         child.getLayoutParams());
      invalidate();
    }
  }
  private boolean applying, enabledDirty;
  private static final class Node {
    View view;
    int parent, kind;
    float x, y, width, height;
    TextWatcher watcher;
    Drawable background;
    ColorStateList textColors, thumbTint, trackTint;
    float fontSize, defaultElevation, defaultTranslationZ;
    android.animation.StateListAnimator animator;
    boolean enabled = true;
    int left, top, right, bottom;
  }
  private final HashMap<Integer, Node> nodes = new HashMap<>();
  private native long create();
  private native void destroy(long app);
  private native void event(long app, int id, int kind, byte[] text,
                            boolean checked);
  private native void updates(long app);
  private native void layout(long app, float width, float height);
  private static String decode(byte[] text) {
    return text == null ? "" : new String(text, StandardCharsets.UTF_8);
  }
  @Override
  public void onCreate(Bundle state) {
    super.onCreate(state);
    app = create();
    root = new NativeContainer(this);
    setContentView(root);
    flush();
    root.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) -> {
      if (r - l != or - ol || b - t != ob - ot)
        arrange();
    });
  }
  @Override
  public void onDestroy() {
    applying = true;
    for (Node node : nodes.values())
      disconnect(node);
    nodes.clear();
    if (app != 0) {
      destroy(app);
      app = 0;
    }
    super.onDestroy();
  }
  private void send(int id, int kind, String text, boolean checked) {
    if (applying || app == 0 || !nodes.containsKey(id) ||
        !nodes.get(id).view.isEnabled())
      return;
    event(app, id, kind, text.getBytes(StandardCharsets.UTF_8), checked);
    flush();
  }
  private void disconnect(Node node) {
    if (node.view instanceof EditText && node.watcher != null)
      ((EditText)node.view).removeTextChangedListener(node.watcher);
    if (node.view instanceof Switch)
      ((Switch)node.view).setOnCheckedChangeListener(null);
    node.view.setOnClickListener(null);
  }
  // The C shim consumes one typed Rust command batch synchronously on the UI
  // thread.
  public void apply(int op, int id, int parent, int kind, byte[] bytes,
                    byte[] labelBytes, boolean checked, int index) {
    String text = decode(bytes), label = decode(labelBytes);
    if (op == 0) {
      if (nodes.containsKey(id))
        throw new IllegalStateException("Duplicate native node");
      enabledDirty = true;
      Node node = new Node();
      node.parent = parent;
      node.kind = kind;
      switch (kind) {
      case 2:
        TextView field = new TextView(this);
        field.setText(text);
        node.view = field;
        break;
      case 3:
        Button button = new Button(this);
        button.setText(text);
        node.view = button;
        break;
      case 4:
        EditText input = new EditText(this);
        input.setSingleLine(true);
        input.setHint(label);
        input.setText(text);
        node.view = input;
        break;
      case 5:
        Switch toggle = new Switch(this);
        toggle.setText(text);
        toggle.setChecked(checked);
        node.view = toggle;
        break;
      case 6:
        node.view = new ScrollView(this);
        break;
      default:
        node.view = new NativeContainer(this);
      }
      node.background = node.view.getBackground();
      node.animator = node.view.getStateListAnimator();
      node.defaultElevation = node.view.getElevation();
      node.defaultTranslationZ = node.view.getTranslationZ();
      node.left = node.view.getPaddingLeft();
      node.top = node.view.getPaddingTop();
      node.right = node.view.getPaddingRight();
      node.bottom = node.view.getPaddingBottom();
      if (node.view instanceof TextView) {
        node.textColors = ((TextView)node.view).getTextColors();
        node.fontSize = ((TextView)node.view).getTextSize();
      }
      if (node.view instanceof Switch) {
        node.thumbTint = ((Switch)node.view).getThumbTintList();
        node.trackTint = ((Switch)node.view).getTrackTintList();
      }
      node.view.setTag("eidos-" + id);
      node.view.setId(id + 1);
      nodes.put(id, node);
      ViewGroup container =
          parent < 0 ? root : (ViewGroup)nodes.get(parent).view;
      ViewGroup.LayoutParams params = container instanceof ScrollView
                                          ? new ScrollView.LayoutParams(0, 0)
                                          : new FrameLayout.LayoutParams(0, 0);
      container.addView(node.view, params);
      if (kind == 3)
        node.view.setOnClickListener(v -> send(id, 0, "", false));
      if (kind == 4) {
        node.watcher = new TextWatcher() {
          public void beforeTextChanged(CharSequence s, int start, int count,
                                        int after) {}
          public void onTextChanged(CharSequence s, int start, int before,
                                    int count) {
            send(id, 1, s.toString(), false);
          }
          public void afterTextChanged(Editable e) {}
        };
        ((EditText)node.view).addTextChangedListener(node.watcher);
      }
      if (kind == 5)
        ((Switch)node.view)
            .setOnCheckedChangeListener((v, value) -> send(id, 2, "", value));
    } else {
      Node node = nodes.get(id);
      if (node == null)
        throw new IllegalStateException("Unknown native node");
      if (op == 4) {
        ((NativeContainer)node.view.getParent()).move(node.view, index);
      } else if (op == 1) {
        disconnect(node);
        ((ViewGroup)node.view.getParent()).removeView(node.view);
        nodes.remove(id);
      } else if (op == 2 && node.view instanceof TextView) {
        TextView field = (TextView)node.view;
        if (!field.getText().toString().equals(text))
          field.setText(text);
      } else if (op == 3)
        ((Switch)node.view).setChecked(checked);
    }
  }
  private static int argb(int rgba) { return (rgba >>> 8) | (rgba << 24); }
  public void appearance(int id, int mask, int background, int foreground,
                         int border, float fontSize, float borderWidth,
                         float radius, float opacity, boolean enabled,
                         float elevation) {
    Node n = nodes.get(id);
    if (n == null)
      throw new IllegalStateException("Unknown appearance node");
    float density = getResources().getDisplayMetrics().density;
    if ((mask & 53) != 0) {
      GradientDrawable shape = new GradientDrawable();
      shape.setColor((mask & 1) != 0 ? argb(background) : 0);
      if ((mask & 16) != 0)
        shape.setStroke(Math.round(borderWidth * density),
                        (mask & 4) != 0 ? argb(border) : 0);
      shape.setCornerRadius((mask & 32) != 0 ? radius * density : 0);
      Drawable fill = shape;
      if ((mask & 1) == 0 && n.background != null)
        fill = new LayerDrawable(new Drawable[] {n.background, shape});
      if (n.kind == 3 || n.kind == 5) {
        TypedValue highlight = new TypedValue();
        getTheme().resolveAttribute(android.R.attr.colorControlHighlight,
                                    highlight, true);
        fill = new RippleDrawable(ColorStateList.valueOf(highlight.data), fill,
                                  null);
      }
      n.view.setBackground(fill);
    } else
      n.view.setBackground(n.background);
    n.view.setPadding(n.left, n.top, n.right, n.bottom);
    if ((mask & 32) != 0) {
      n.view.setOutlineProvider(new ViewOutlineProvider() {
        @Override
        public void getOutline(View view, Outline outline) {
          outline.setRoundRect(0, 0, view.getWidth(), view.getHeight(),
                               radius * density);
        }
      });
      n.view.setClipToOutline(true);
    } else {
      n.view.setClipToOutline(false);
      n.view.setOutlineProvider(ViewOutlineProvider.BACKGROUND);
    }
    if (n.view instanceof TextView) {
      TextView field = (TextView)n.view;
      field.setTextColor((mask & 2) != 0
                             ? ColorStateList.valueOf(argb(foreground))
                             : n.textColors);
      field.setTextSize((mask & 8) != 0 ? TypedValue.COMPLEX_UNIT_SP
                                        : TypedValue.COMPLEX_UNIT_PX,
                        (mask & 8) != 0 ? fontSize : n.fontSize);
    }
    if (n.view instanceof Switch) {
      ((Switch)n.view)
          .setThumbTintList((mask & 2) != 0
                                ? ColorStateList.valueOf(argb(foreground))
                                : n.thumbTint);
      ((Switch)n.view)
          .setTrackTintList((mask & 2) != 0
                                ? ColorStateList.valueOf(argb(foreground))
                                : n.trackTint);
    }
    n.view.setAlpha((mask & 64) != 0 ? opacity : 1);
    boolean nextEnabled = (mask & 128) == 0 || enabled;
    if (n.enabled != nextEnabled)
      enabledDirty = true;
    n.enabled = nextEnabled;
    if ((mask & 256) != 0) {
      n.view.setStateListAnimator(null);
      n.view.setTranslationZ(0);
      n.view.setElevation(elevation * density);
    } else {
      n.view.setElevation(n.defaultElevation);
      n.view.setTranslationZ(n.defaultTranslationZ);
      n.view.setStateListAnimator(n.animator);
      if (n.animator != null)
        n.animator.jumpToCurrentState();
    }
  }
  private void updateEnabled() {
    for (Node node : nodes.values()) {
      boolean enabled = node.enabled;
      Node parent = nodes.get(node.parent);
      while (enabled && parent != null) {
        enabled = parent.enabled;
        parent = nodes.get(parent.parent);
      }
      if (node.view.isEnabled() != enabled)
        node.view.setEnabled(enabled);
    }
  }
  private void flush() {
    applying = true;
    try {
      updates(app);
      if (enabledDirty) {
        updateEnabled();
        enabledDirty = false;
      }
      arrange();
    } finally {
      applying = false;
    }
  }
  public float[] measure(int id, float width, float height) {
    View view = nodes.get(id).view;
    float density = getResources().getDisplayMetrics().density;
    view.measure(View.MeasureSpec.makeMeasureSpec(
                     width < 0 ? 0 : (int)(width * density),
                     width < 0 ? View.MeasureSpec.UNSPECIFIED
                               : View.MeasureSpec.AT_MOST),
                 View.MeasureSpec.makeMeasureSpec(
                     height < 0 ? 0 : (int)(height * density),
                     height < 0 ? View.MeasureSpec.UNSPECIFIED
                                : View.MeasureSpec.AT_MOST));
    return new float[] {view.getMeasuredWidth() / density,
                        view.getMeasuredHeight() / density};
  }
  public void frames(int[] ids, float[] frames) {
    for (int i = 0; i < ids.length; i++) {
      Node n = nodes.get(ids[i]);
      n.x = frames[4 * i];
      n.y = frames[4 * i + 1];
      n.width = frames[4 * i + 2];
      n.height = frames[4 * i + 3];
    }
    float density = getResources().getDisplayMetrics().density;
    for (int id : ids) {
      Node n = nodes.get(id), parent = nodes.get(n.parent);
      int width = Math.round(n.width * density),
          height = Math.round(n.height * density);
      int left = Math.round((n.x - (parent == null ? 0 : parent.x)) * density),
          top = Math.round((n.y - (parent == null ? 0 : parent.y)) * density);
      FrameLayout.LayoutParams p =
          (FrameLayout.LayoutParams)n.view.getLayoutParams();
      if (p.width == width && p.height == height && p.leftMargin == left &&
          p.topMargin == top)
        continue;
      p.width = width;
      p.height = height;
      p.leftMargin = left;
      p.topMargin = top;
      n.view.setLayoutParams(p);
    }
  }
  private void arrange() {
    if (app == 0 || root.getWidth() == 0)
      return;
    float density = getResources().getDisplayMetrics().density;
    layout(app, root.getWidth() / density, root.getHeight() / density);
  }
}
