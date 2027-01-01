package dev.eidos;
import android.content.Context;
import android.content.res.Configuration;
import android.view.ContextThemeWrapper;
import android.content.MutableContextWrapper;
import android.content.res.ColorStateList;
import android.graphics.Outline;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.LayerDrawable;
import android.graphics.drawable.RippleDrawable;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.*;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewOutlineProvider;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.widget.*;
import java.nio.charset.StandardCharsets;
import java.util.HashMap;
import java.util.concurrent.atomic.AtomicBoolean;

public final class EidosViewHost extends MutableContextWrapper {
  static { System.loadLibrary("eidos_app"); }
  private long app;
  private SystemServices services;
  private NativeEnvironment environment;
  private NativeFocus focus;
  private NativeMenus menus;
  public void menuCommand(int op,int id,int parent,int kind,int version,byte[] bytes) { if(menus==null)menus=new NativeMenus(this);menus.command(op,id,parent,kind,version,bytes); }
  View presentationView(int id) { Node node=nodes.get(id);return node==null?null:node.view; }
  private native void menuSnapshot(long app,byte[] bytes);
  void menuEvent(byte[] bytes) { if(servicesReady()){menuSnapshot(app,bytes);flush();} }
  public void windowCommand(int op,long token) { NativeWindows.command(this,op,token); }
  long application(){return app;}
  private boolean activityDetached;
  private int[] detachedRequests = new int[0];
  private final java.util.HashSet<Integer> backTargets = new java.util.HashSet<>();
  private Runnable unregisterBack;

  private View backTarget() {
    if (closed || activityDetached || !root.isAttachedToWindow()) return null;
    View target = null;
    int best = -1, last = -1;
    for (int id : backTargets) {
      Node n = nodes.get(id);
      if (n == null || !n.view.isEnabled() || !n.view.isShown()) continue;
      int depth = 0;
      for (Node p = nodes.get(n.parent); p != null; p = nodes.get(p.parent)) depth++;
      if (depth > best || (depth == best && id > last)) {
        target = n.view;
        best = depth;
        last = id;
      }
    }
    return target;
  }

  boolean navigationBack() {
    if (root.overlays != null && root.overlays.back()) return true;
    View target = backTarget();
    return target != null && target.performClick();
  }

  private static final class BackApi33 {
    static Runnable register(View root, Runnable back) {
      android.window.OnBackInvokedCallback callback = back::run;
      android.window.OnBackInvokedDispatcher dispatcher = root.findOnBackInvokedDispatcher();
      if (dispatcher == null) return null;
      dispatcher.registerOnBackInvokedCallback(android.window.OnBackInvokedDispatcher.PRIORITY_DEFAULT, callback);
      return () -> dispatcher.unregisterOnBackInvokedCallback(callback);
    }
  }

  private void releaseBack() {
    if (unregisterBack != null) { unregisterBack.run(); unregisterBack = null; }
  }

  private void updateBack() {
    if (android.os.Build.VERSION.SDK_INT < 33) return;
    if ((root.overlays == null || !root.overlays.modal()) && backTarget() == null) releaseBack();
    else if (unregisterBack == null) unregisterBack = BackApi33.register(root, this::navigationBack);
  }

  private int scheme;
  private boolean dark;
  private Context system;

  // Keep the Activity in the wrapper chain for window tokens and system services.
  Context systemContext() {
    return system;
  }

  private void bindTheme(Context context) {
    system = context;
    dark = scheme == 2 || (scheme == 0 &&
        (context.getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK)
            == Configuration.UI_MODE_NIGHT_YES);
    if (scheme == 0 && !(context instanceof EidosHost)) {
      // Embedded controls inherit the containing app's theme by default.
      setBaseContext(context);
      return;
    }
    ContextThemeWrapper themed = new ContextThemeWrapper(context, dark
        ? android.R.style.Theme_Material_NoActionBar : android.R.style.Theme_Material_Light_NoActionBar);
    if (scheme != 0) {
      Configuration override = new Configuration();
      override.uiMode = dark ? Configuration.UI_MODE_NIGHT_YES : Configuration.UI_MODE_NIGHT_NO;
      themed.applyOverrideConfiguration(override);
    }
    setBaseContext(themed);
  }

  void updateWindow() {
    android.app.Activity owner = NativeWindows.owner(this);
    if (owner instanceof EidosHost)
      ((EidosHost)owner).updateWindow(dark, NativeFields.color(this,
          android.R.attr.colorBackground, dark ? 0xff121212 : 0xfffafafa));
  }

  private void refreshTheme(Context context) {
    boolean wasDark = dark;
    bindTheme(context);
    if (root.isAttachedToWindow()) updateWindow();
    if (wasDark == dark) {
      refreshSemanticColors();
      return;
    }
    // Preserve listeners, input connections, selection and focus on the mounted views.
    if (nodes.isEmpty()) return;
    TextView label = new TextView(this);
    for (Node n : nodes.values()) {
      View view = n.view;
      if (view instanceof NativeIcon) {
        n.textColors = label.getTextColors();
      } else if (view instanceof TextView && (n.kind != 9 || view instanceof NativeControls.Choice || view instanceof NativePickers)) {
        TextView field = (TextView)view;
        TextView defaults = label;
        if (view instanceof NativeButton) {
          Button button = new Button(this);
          ((NativeButton)view).retheme(button);
          defaults = button;
        } else if (view instanceof NativeControls.Choice || view instanceof NativePickers) {
          defaults = new Button(this);
        } else if (view instanceof Switch) {
          Switch toggle = (Switch)view, sample = new Switch(this);
          toggle.setThumbDrawable(sample.getThumbDrawable());
          toggle.setTrackDrawable(sample.getTrackDrawable());
          toggle.setThumbTintList(n.thumbTint = sample.getThumbTintList());
          toggle.setTrackTintList(n.trackTint = sample.getTrackTintList());
          defaults = sample;
        } else if (view instanceof CompoundButton) {
          CompoundButton sample = n.kind == 20 ? new RadioButton(this) : new CheckBox(this);
          ((CompoundButton)view).setButtonDrawable(sample.getButtonDrawable());
          ((CompoundButton)view).setButtonTintList(sample.getButtonTintList());
          defaults = sample;
        } else if (view instanceof EditText) {
          defaults = new EditText(this);
          if (n.kind == 4) n.defaultHints = defaults.getHintTextColors();
          field.setHintTextColor(defaults.getHintTextColors());
          field.setHighlightColor(defaults.getHighlightColor());
          if (view instanceof NativeFields.Search) {
            field.setCompoundDrawableTintList(defaults.getHintTextColors());
            ((NativeFields.Search)view).clear.setImageTintList(defaults.getHintTextColors());
          }
        } else if (n.kind == 19) defaults = NativeFields.badge(this, "", "");
        n.textColors = defaults.getTextColors();
        n.background = n.kind == 13 || n.plainInsets != null ? null : defaults.getBackground();
        if (!(view instanceof NativeButton)) {
          field.setBackground(n.background);
          field.setTextColor(n.textColors);
        }
      } else if (view instanceof NativeControls.Slider || view instanceof NativeControls.Progress) {
        ProgressBar bar = (ProgressBar)view;
        ProgressBar sample = bar instanceof SeekBar ? new SeekBar(this)
            : new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        bar.setProgressDrawable(sample.getProgressDrawable());
        bar.setIndeterminateDrawable(sample.getIndeterminateDrawable());
        bar.setProgressTintList(sample.getProgressTintList());
        bar.setProgressBackgroundTintList(sample.getProgressBackgroundTintList());
        bar.setIndeterminateTintList(sample.getIndeterminateTintList());
        if (bar instanceof SeekBar) {
          ((SeekBar)bar).setThumb(((SeekBar)sample).getThumb());
          ((SeekBar)bar).setThumbTintList(((SeekBar)sample).getThumbTintList());
        }
      } else if (view instanceof NativeOtpDisplay) {
        ((NativeOtpDisplay)view).style(null, 26);
      } else if (view instanceof NativeFields.Segments) {
        ((NativeFields.Segments)view).retheme();
      } else if (view instanceof NativeNavigation) {
        ((NativeNavigation)view).retheme();
      }
      if (n.restoreAppearance != null) n.restoreAppearance.run();
      else if (n.kind == 4) {
        if (n.plainInsets != null) n.applyInsets();
        if (n.placeholderColor != null) applyPlaceholder(n);
      }
      else if (n.overlayKind != 0)
        root.overlays.surface(view, n.overlayKind, n.surfaceMask, n.surfaceColor, n.surfaceRadius);
    }
    for (Node n : nodes.values())
      if ((n.kind == 2 || n.kind == 16) && !n.explicitTint && !n.semanticTint) applyTint(n);
  }

  void detachActivity() {
    mainThread();activityDetached=true;
    releaseBack();
    if(menus!=null)menus.detachOwner();
    if(transfers!=null)transfers.detach();
    detachedRequests=services.detachOwner();
    root.environmentChanged=null;
    if(environment!=null){environment.close();environment=null;}
    if(root.getParent() instanceof ViewGroup)((ViewGroup)root.getParent()).removeView(root);
    system = getApplicationContext();
    setBaseContext(system);
  }
  void rebindActivity(Context context) {
    mainThread();refreshTheme(context);activityDetached=false;
    services=new SystemServices(this,this,decode(identifier(app)),(id,status,payload)->{if(!closed){serviceResult(app,id,status,payload);flush();}});
    environment=new NativeEnvironment(this);root.environmentChanged=this::configurationChanged;environment.initial();
    refreshSemanticColors();
    int[] cancelled=detachedRequests;detachedRequests=new int[0];
    services.cancelledOwnerRequests(cancelled);
    for (Node node : nodes.values())
      if (node.composition != null) node.composition.schedule(node.composition.buffer);
  }

  private NativeShortcuts shortcuts;
  public void shortcutCommand(int op,int id,int parent,int version,byte[] bytes,byte[] label) {
    if(shortcuts==null) {
      ensureFocusOwners(); shortcuts=new NativeShortcuts(this); root.shortcuts=shortcuts;
    }
    shortcuts.command(op,id,parent,version,bytes,label);
  }
  private void ensureFocusOwners() {
    if(focusOwners!=null)return;
    focusOwners=new java.util.IdentityHashMap<>();
    for(java.util.Map.Entry<Integer,Node> entry:nodes.entrySet())focusOwners.put(entry.getValue().view,entry.getKey());
  }
  private java.util.IdentityHashMap<View, Integer> focusOwners;
  public void focusCommand(int op, int id) { focusCommand(op, id, 0); }
  public void focusCommand(int op, int id, int index) {
    if (op == 65) {
      if (focus != null) focus.cancelPending(id);
      return;
    }
    if (focus == null) {
      ensureFocusOwners();
      focus = new NativeFocus(this);
    }
    if (op == 13 && index == 1 && composing(root.getRootView().findFocus())) return;
    focus.command(op, id, index == 1);
  }
  private NativeImages imagePool;
  private NativeImages images() { if (imagePool == null) imagePool = new NativeImages(this); return imagePool; }
  public boolean imagePrepare(int id, int version, int format, long length) { return images().prepare(id, version, format, length); }
  public void imageRegister(int id, byte[] bytes) { images().register(id, bytes); }
  public void imageRelease(int id) { if (imagePool != null) imagePool.release(id); }
  private NativeContainer root;
  private final EidosNativeRegistry registry;
  private final Handler handler = new Handler(Looper.getMainLooper());
  private final AtomicBoolean wakeQueued = new AtomicBoolean();
  private volatile boolean closed;
  private boolean controlsSuspended;
  private long wakeHandle;
  private final Runnable wakeTask = () -> {
    wakeQueued.set(false);
    if (!closed)
      drain();
  };
  private void scheduleDispatch() {
    if (!closed && wakeQueued.compareAndSet(false, true))
      handler.post(wakeTask);
  }
  private static void mainThread() {
    if (Looper.myLooper() != Looper.getMainLooper())
      throw new IllegalStateException("Eidos host requires UI thread");
  }
  public View root() { return root; }
  public void drain() {
    mainThread();
    if (!closed) {
      dispatch(app);
      flush();
    }
  }
  public void lifecycle(int event) {
    mainThread();
    if (!closed) {
      if(event==2&&transfers!=null)transfers.detach();
      if(event==2)for(Node node:nodes.values())if(node.view instanceof NativeCanvas)((NativeCanvas)node.view).input.cancel();
      lifecycle(app, event);
      if(environment!=null)environment.refresh();
      if (focus != null) focus.refresh();
      if (event == 1 || event == 2) {
        controlsSuspended = event == 2;
        for (Node node : nodes.values()) {
          if (node.view instanceof NativeControls.Ring) {
            NativeControls.Ring ring = (NativeControls.Ring) node.view;
            ring.suspended = controlsSuspended;
            ring.invalidate();
          } else if (node.view instanceof NativeControls.Progress) {
            NativeControls.Progress progress = (NativeControls.Progress) node.view;
            progress.suspended = controlsSuspended; progress.refresh();
          }
        }
      }
      flush();
    }
  }
  public void resize() {
    mainThread();
    if (!closed)
      flush();
  }

  private static final class RevealScrollView extends ScrollView {
    private java.lang.ref.WeakReference<View> pending;
    RevealScrollView(Context context) { super(context); }
    void reveal(View target) {
      pending = new java.lang.ref.WeakReference<>(target);
      requestLayout();
    }
    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {
      super.onLayout(changed, l, t, r, b);
      if (pending == null) return;
      View target = pending.get();
      pending = null;
      if (target == null || !target.isShown() || target.getHeight() == 0 || getHeight() == 0) return;
      for (View child = target; child != this; ) {
        if (!(child.getParent() instanceof View)) return;
        child = (View)child.getParent();
        if (child instanceof ScrollView && child != this) return;
      }
      android.graphics.Rect rect = new android.graphics.Rect();
      target.getDrawingRect(rect);
      offsetDescendantRectToMyCoords(target, rect);
      int top = rect.top - getPaddingTop();
      int end = rect.bottom - getHeight() + getPaddingBottom();
      scrollTo(getScrollX(), Math.max(Math.min(top, end), Math.min(getScrollY(), Math.max(top, end))));
    }
  }

  static class NativeContainer extends FrameLayout {
    @Override public void onInitializeAccessibilityNodeInfo(android.view.accessibility.AccessibilityNodeInfo info) {
      super.onInitializeAccessibilityNodeInfo(info);
      if (getChildCount() == 2 && getChildAt(0) instanceof NativeButton
          && ((NativeButton)getChildAt(0)).splitPrimary())
        info.setCollectionInfo(android.view.accessibility.AccessibilityNodeInfo.CollectionInfo.obtain(1, 2, false));
    }
    interface HoverObserver { void changed(boolean inside); }
    HoverObserver hoverObserver;
    boolean pointerInside;
    @Override public boolean dispatchHoverEvent(android.view.MotionEvent event) {
      boolean handled = super.dispatchHoverEvent(event);
      if (hoverObserver != null && event.isFromSource(android.view.InputDevice.SOURCE_CLASS_POINTER)) {
        boolean inside = event.getActionMasked() != android.view.MotionEvent.ACTION_HOVER_EXIT;
        if (pointerInside != inside) {
          pointerInside = inside;
          hoverObserver.changed(inside);
        }
      }
      return handled;
    }
    NativeOverlays overlays;
    @Override public void addFocusables(java.util.ArrayList<View> list, int direction, int mode) {
      if (overlays != null && overlays.modal()) {
        if (!overlays.inWindow()) overlays.focusables(list, direction, mode);
      }
      else super.addFocusables(list, direction, mode);
    }
    NativeShortcuts shortcuts;
    NativeTransfers transfers;
    @Override public boolean dispatchTouchEvent(android.view.MotionEvent event){if(transfers!=null)transfers.touch(event);return super.dispatchTouchEvent(event);}
    @Override public boolean dispatchDragEvent(android.view.DragEvent event){return transfers!=null&&transfers.drag(event) || super.dispatchDragEvent(event);}
    @Override public boolean dispatchKeyShortcutEvent(android.view.KeyEvent event) {
      return (overlays == null || !overlays.modal()) && shortcuts!=null&&shortcuts.handle(event,false) || super.dispatchKeyShortcutEvent(event);
    }
    @Override public boolean dispatchKeyEvent(android.view.KeyEvent event) {
      if (overlays != null && overlays.modal()) return overlays.key(event) || super.dispatchKeyEvent(event);
      return shortcuts!=null&&event.getKeyCode()==android.view.KeyEvent.KEYCODE_ESCAPE&&shortcuts.handle(event,true) || super.dispatchKeyEvent(event);
    }
    Runnable environmentChanged;
    @Override protected void onConfigurationChanged(android.content.res.Configuration configuration) {
      super.onConfigurationChanged(configuration);
      if (environmentChanged != null) environmentChanged.run();
    }
    final boolean fixedExtent;
    NativeContainer(android.content.Context context) { this(context, false); }
    NativeContainer(android.content.Context context, boolean fixedExtent) {
      super(context);
      this.fixedExtent = fixedExtent;
    }
    @Override
    protected void onMeasure(int width, int height) {
      if (fixedExtent && getLayoutParams() != null) {
        width = MeasureSpec.makeMeasureSpec(
            Math.max(0, getLayoutParams().width), MeasureSpec.EXACTLY);
        height = MeasureSpec.makeMeasureSpec(
            Math.max(0, getLayoutParams().height), MeasureSpec.EXACTLY);
      }
      super.onMeasure(width, height);
    }
    void move(View child, int index) {
      detachViewFromParent(child);
      attachViewToParent(child, Math.min(index, getChildCount()),
                         child.getLayoutParams());
      invalidate();
    }
  }
  private boolean applying, enabledDirty, pumping, scrollScheduled;
  private final HashMap<Integer, double[]> pendingScroll = new HashMap<>();
  private static final class Node {
    View view;
    NativeButton owner;
    boolean insetFree, defaultFontPadding;
    boolean explicitTint, semanticTint, focusBorder, textProbed, secondaryPlaceholder;
    TextUtils.TruncateAt ellipsis;
    ColorStateList defaultHints;
    Integer placeholderColor;
    Runnable restoreAppearance;
    View overlaySlot;
    View mounted() { return overlaySlot != null ? overlaySlot : kind == 17 ? ((NativeFields.Search)view).mount : kind == 15 ? ((NativeButton)view).mount : view; }
    EidosNativeRegistry.Component component;
    int parent, kind;
    float x, y, width, height, reportedWidth = -1, reportedHeight = -1;
    TextWatcher watcher;
    CompositionObserver composition;
    boolean contextMenu;
    int overlayKind, surfaceMask, surfaceColor;
    float surfaceRadius;
    Drawable background;
    ColorStateList textColors, thumbTint, trackTint;
    Typeface defaultTypeface;
    int defaultGravity;
    float fontSize, defaultElevation, defaultTranslationZ;
    android.animation.StateListAnimator animator;
    boolean enabled = true;
    int left, top, right, bottom;
    String defaultFontFeatures;
    Integer plainInsets;
    void applyInsets() {
      float density = view.getResources().getDisplayMetrics().density;
      int horizontal = Math.round((plainInsets & 0xffff) * density);
      int vertical = Math.round((plainInsets >>> 16) * density);
      view.setPadding(horizontal, vertical, horizontal, vertical);
    }
  }
  private final HashMap<Integer, Node> nodes = new HashMap<>();
  private final java.util.ArrayList<Node> probedText = new java.util.ArrayList<>();
  private native void serviceResult(long app, int id, int status, byte[] payload);
  public void service(int op, int id, int kind, byte[] primary, byte[] secondary) {
    services.command(op, id, kind, primary, secondary);
  }
  private native byte[] identifier(long app);
  private native long create();
  private native void destroy(long app);
  private native long setWake(long app);
  private native void clearWake(long app, long wake);
  private native void dispatch(long app);
  private native void lifecycle(long app, int event);
  private native void extensionEvent(long app, int id, byte[] payload);
  private native void invalidateNode(long app, int id);
  private native void event(long app, int id, int kind, byte[] text,
                            int checked);
  private native int updates(long app);
  private native void scroll(long app, int id, double offset, float width,
                             float height);
  private NativeTransfers transfers;
  void transferEvent(int id,byte[] bytes,int length,Runnable retired){interactions().send(2,id,bytes,length,retired);}
  int transferKind(int id){Node node=nodes.get(id);return node==null?-1:node.kind;}
  int transferHit(float x,float y,java.util.Set<Integer> candidates){
    int chosen=-1,depth=-1;android.graphics.Rect rect=new android.graphics.Rect();
    for(int id:candidates){Node node=nodes.get(id);if(node==null||!node.view.isAttachedToWindow()||!node.view.isShown())continue;int level=0,current=id;boolean eligible=true;
      while(current>=0){Node ancestor=nodes.get(current);if(ancestor==null||!ancestor.enabled||!ancestor.view.isEnabled()||!ancestor.view.isShown()){eligible=false;break;}level++;current=ancestor.parent;}
      if(!eligible||level<=depth)continue;node.view.getDrawingRect(rect);root.offsetDescendantRectToMyCoords(node.view,rect);if(rect.contains((int)x,(int)y)){chosen=id;depth=level;}
    }return chosen;
  }
  private NativeInteractionEvents interactionEvents;
  private NativeInteractionEvents interactions(){if(interactionEvents==null)interactionEvents=new NativeInteractionEvents(this);return interactionEvents;}
  private native void interactionSnapshot(long app,int channel,byte[] bytes,int length);
  void interactionEvent(int channel,int id,byte[] bytes,int length){if(app!=0&&nodes.containsKey(id)&&servicesReady()){interactionSnapshot(app,channel,bytes,length);if(app!=0)flush();}}
  public void interactionCommand(int op,int id,int version,byte[] bytes){
    Node node=nodes.get(id);if(node==null)throw new IllegalArgumentException("Unknown interaction node");
    if(op==24){if(version!=1||bytes.length!=16||!(node.view instanceof NativeCanvas))throw new IllegalArgumentException("Invalid gesture registration");java.nio.ByteBuffer data=java.nio.ByteBuffer.wrap(bytes).order(java.nio.ByteOrder.LITTLE_ENDIAN);((NativeCanvas)node.view).input.configure(data.getLong(),data.getInt(),data.getInt());}
    else if(op>=26&&op<=29){if(transfers==null){transfers=new NativeTransfers(this);root.transfers=transfers;}transfers.command(op,id,version,bytes);}
    else if(op==25){if(bytes.length!=0)throw new IllegalArgumentException("Invalid gesture removal");if(node.view instanceof NativeCanvas)((NativeCanvas)node.view).input.remove();}
  }
  private native void pointer(long app, int id, int phase, long pointer,
                              float x, float y, int buttons, int modifiers);
  private native float layout(long app, float width, float height);
  private native void readHorizontalOverflow(long app, float[] edges);
  private native void hostSnapshot(long app, byte[] payload);
  private native void invalidateMeasurements(long app);

  public interface IntentHandler { void accept(byte[] payload); }
  public interface PreferredSizeHandler { void changed(float width, float height); }
  private IntentHandler intentHandler;
  private PreferredSizeHandler sizeHandler;
  private float proposedWidth = -1, preferredWidth = -1, preferredHeight = -1;
  private float deliveredWidth = -1, deliveredHeight = -1;
  private boolean sizeQueued;
  private final Runnable sizeChanged = () -> {
    sizeQueued = false;
    if (!closed && proposedWidth >= 0 && sizeHandler != null &&
        (preferredWidth != deliveredWidth || preferredHeight != deliveredHeight)) {
      deliveredWidth = preferredWidth;
      deliveredHeight = preferredHeight;
      sizeHandler.changed(preferredWidth, preferredHeight);
    }
  };
  public void setIntentHandler(IntentHandler handler) {
    mainThread();
    if (!closed) intentHandler = handler;
  }
  public void setPreferredSizeHandler(PreferredSizeHandler handler) {
    mainThread();
    if (!closed) sizeHandler = handler;
  }
  private void requireReady() {
    mainThread();
    if (!servicesReady()) throw new IllegalStateException("Host is unavailable");
  }
  public void updateSnapshot(byte[] payload) {
    requireReady();
    hostSnapshot(app, java.util.Objects.requireNonNull(payload));
    flush();
  }
  public float sizeThatFits(float width) {
    requireReady();
    if (!Float.isFinite(width) || width < 0)
      throw new IllegalArgumentException("Invalid width");
    proposedWidth = width;
    flush();
    return preferredHeight;
  }
  public static final class HorizontalOverflow {
    public final float left, right;
    private HorizontalOverflow(float left, float right) {
      this.left = left;
      this.right = right;
    }
  }
  public HorizontalOverflow horizontalOverflow() {
    requireReady();
    float[] edges = new float[2];
    readHorizontalOverflow(app, edges);
    return new HorizontalOverflow(edges[0], edges[1]);
  }
  public void useFixedViewport() {
    requireReady();
    proposedWidth = preferredWidth = preferredHeight = -1;
    deliveredWidth = deliveredHeight = -1;
    flush();
  }
  private void configurationChanged() {
    if (!closed && !activityDetached && scheme == 0) refreshTheme(systemContext());
    else refreshSemanticColors();
    if (environment != null) environment.refresh();
    if (!closed) handler.post(() -> {
      if (!closed) {
        invalidateMeasurements(app);
        flush();
      }
    });
  }
  private static String decode(byte[] text) {
    return text == null ? "" : new String(text, StandardCharsets.UTF_8);
  }
  public EidosViewHost(Context context, EidosNativeRegistry registry) {
    this(context, registry, 0);
  }
  public EidosViewHost(Context context, EidosNativeRegistry registry,
                       long application) {
    super(context);
    mainThread();
    bindTheme(context);
    this.registry = registry;
    app = application == 0 ? create() : application;
    root = new NativeContainer(this);
    root.addOnAttachStateChangeListener(new View.OnAttachStateChangeListener(){
      public void onViewAttachedToWindow(View view){handler.post(()->{if(!closed){NativeWindows.capabilities(app,NativeWindows.owner(EidosViewHost.this) instanceof EidosHost?5:1);flush();}});}
      public void onViewDetachedFromWindow(View view){releaseBack(); if (root.overlays != null) root.overlays.detach();}
    });
    services = new SystemServices(this, this, decode(identifier(app)), (id, status, payload) -> {
      if (!closed) {
        serviceResult(app, id, status, payload);
        flush();
      }
    });
    wakeHandle = setWake(app);
    environment = new NativeEnvironment(this);
    root.environmentChanged = this::configurationChanged;
    environment.initial();
    flush();
    root.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) -> {
      if (!closed && (r - l != or - ol || b - t != ob - ot))
        arrange();
    });
  }
  public String close() {
    mainThread();
    if (closed)
      return null;
    String failure = null;
    try {
      lifecycle(app, 5);
    } catch (RuntimeException error) {
      failure = error.toString();
    }
    closed = true;
    releaseBack();
    backTargets.clear();
    if (root.overlays != null) root.overlays.close();
    root.overlays = null;
    intentHandler = null;
    sizeHandler = null;
    root.environmentChanged = null;
    if(menus!=null)menus.close();
    if(shortcuts!=null)shortcuts.close();
    root.shortcuts=null;
    if (focus != null) focus.close();
    if(focusOwners!=null)focusOwners.clear();
    if(environment!=null)environment.close();
    if (imagePool != null) imagePool.close();
    services.close();
    if(transfers!=null)transfers.close();root.transfers=null;
    if(interactionEvents!=null)interactionEvents.close();
    try {
      clearWake(app, wakeHandle);
    } catch (RuntimeException error) {
      if (failure == null)
        failure = error.toString();
    }
    handler.removeCallbacksAndMessages(null);
    applying = true;
    for (Node node : nodes.values()) {
      try {
        disconnect(node);
      } catch (RuntimeException error) {
        if (failure == null)
          failure = error.toString();
      }
    }
    nodes.clear();
    root.removeAllViews();
    if (root.getParent() instanceof ViewGroup)
      ((ViewGroup)root.getParent()).removeView(root);
    destroy(app);
    app = 0;
    return failure;
  }
  public void extension(int op, int id, int parent, byte[] label, byte[] name,
                        int version, byte[] properties) {
    byte[] owned = properties == null ? new byte[0] : properties;
    if (op == 8) {
      Node node = nodes.get(id);
      if (node == null || node.component == null)
        throw new IllegalStateException("Unknown extension");
      node.component.update(owned);
      return;
    }
    boolean image = version == 1 && "dev.eidos.image".equals(decode(name));
    EidosNativeRegistry.Component component = registry.create(
        decode(name), version, this, decode(label), owned, payload -> {
          byte[] copy = payload.clone();
          Runnable delivery = () -> {
            if (!closed && nodes.containsKey(id)) {
              extensionEvent(app, id, copy);
              flush();
            }
          };
          if (image) images().onReady(delivery); else handler.post(delivery);
        }, () -> {
          Runnable delivery = () -> {
          if (!closed && nodes.containsKey(id)) {
            invalidateNode(app, id);
            flush();
          }
          };
          if (image) images().onReady(delivery); else handler.post(delivery);
        }, image ? images().factory() : null);
    pendingComponent = component;
    try {
      apply(0, id, parent, 9, null, label, false, 0);
    } finally {
      pendingComponent = null;
    }
  }
  private EidosNativeRegistry.Component pendingComponent;
  void overlayEvent(int id, int kind) {
    Node original = nodes.get(id);
    if (closed || original == null) return;
    if (activityDetached || applying || pumping) {
      // A refreshed Gallery can reuse IDs while an event waits on the main queue.
      Runnable retry = () -> { if (nodes.get(id) == original) overlayEvent(id, kind); };
      if (!activityDetached) handler.post(retry);
      else if (kind == 5) root.post(retry);
      return;
    }
    send(id, kind, "", false);
  }
  private void send(int id, int kind, String text, boolean checked) {
    if (applying || app == 0 || !nodes.containsKey(id) ||
        !nodes.get(id).view.isEnabled())
      return;
    event(app, id, kind, text.getBytes(StandardCharsets.UTF_8), checked ? 1 : 0);
    flush();
  }
  private boolean navigate(int id, Node node, int mask, int direction) {
    if ((mask & direction) == 0 || closed || app == 0 || applying || pumping ||
        nodes.get(id) != node || !node.view.isShown() || !node.view.isEnabled()) return false;
    event(app, id, 7, new byte[0], direction);
    flush();
    return true;
  }
  private void bindNavigation(int id, Node node, int mask) {
    if (node.view instanceof NativeButton) {
      ((NativeButton)node.view).navigation = direction -> navigate(id, node, mask, direction);
    }
    node.view.setOnKeyListener((view, code, key) -> {
      if (!view.isFocused() || !key.hasNoModifiers()) return false;
      int direction;
      switch (code) {
      case KeyEvent.KEYCODE_DPAD_UP: direction = 1; break;
      case KeyEvent.KEYCODE_DPAD_DOWN: direction = 2; break;
      case KeyEvent.KEYCODE_DPAD_LEFT: direction = 4; break;
      case KeyEvent.KEYCODE_DPAD_RIGHT: direction = 8; break;
      default: return false;
      }
      if ((direction & mask) == 0) return false;
      if (view instanceof EditText) {
        Editable text = ((EditText)view).getText();
        if (direction >= 4 || BaseInputConnection.getComposingSpanStart(text) >= 0 ||
            BaseInputConnection.getComposingSpanEnd(text) >= 0) return false;
      }
      return key.getAction() == KeyEvent.ACTION_UP || (key.getAction() == KeyEvent.ACTION_DOWN &&
          navigate(id, node, mask, direction));
    });
  }
  // finishComposingText and setComposingRegion can change only spans.
  // Reconcile after the IME operation: replacing composing text temporarily
  // removes the old span, which must not count as a commit.
  private final class CompositionObserver implements SpanWatcher, Runnable {
    final Node node;
    final int id;
    Editable buffer;
    boolean marked, pending;
    CompositionObserver(Node node, int id) {
      this.node = node;
      this.id = id;
      attach(((EditText)node.view).getText());
    }
    void attach(Editable text) {
      if (buffer == text && text.getSpanStart(this) >= 0) return;
      detach();
      buffer = text;
      text.setSpan(this, 0, text.length(), Spanned.SPAN_INCLUSIVE_INCLUSIVE);
      schedule(text);
    }
    void detach() {
      if (buffer != null) buffer.removeSpan(this);
      buffer = null;
      handler.removeCallbacks(this);
      pending = false;
    }
    void schedule(Spannable text) {
      if (!pending && text == buffer && composing(node.view) != marked)
        pending = handler.post(this);
    }
    public void onSpanAdded(Spannable s, Object span, int a, int b) { schedule(s); }
    public void onSpanRemoved(Spannable s, Object span, int a, int b) { schedule(s); }
    public void onSpanChanged(Spannable s, Object span, int a, int b, int c, int d) { schedule(s); }
    public void run() {
      pending = false;
      if (closed || app == 0 || nodes.get(id) != node ||
          buffer != ((EditText)node.view).getText() || !node.view.isEnabled() ||
          !node.view.isShown() || composing(node.view) == marked) return;
      if (applying || pumping || activityDetached) {
        if (!activityDetached) schedule(buffer);
        return;
      }
      marked = composing(node.view);
      if (marked) send(id, 14, "", true);
      else {
        event(app, id, 1, buffer.toString().getBytes(StandardCharsets.UTF_8), 2);
        flush();
      }
    }
  }
  private void disconnect(Node node) {
    if (node.composition != null) node.composition.detach();
    if (node.kind == 15 || node.kind == 17) node.view.setOnKeyListener(null);
    if (node.kind == 15) ((NativeButton)node.view).navigation = null;
    if (node.component != null)
      node.component.dispose();
    if (node.view instanceof EditText && node.watcher != null) {
      ((EditText)node.view).setOnEditorActionListener(null);
      ((EditText)node.view).removeTextChangedListener(node.watcher);
    }
    if (node.view instanceof Switch)
      ((Switch)node.view).setOnCheckedChangeListener(null);
    if (node.view instanceof NativeButton) ((NativeButton)node.view).observe(null);
    node.view.setOnClickListener(null);
    if (node.contextMenu) {
      node.view.setOnLongClickListener(null);
      node.view.setOnContextClickListener(null);
    }
    if (node.view instanceof NativeVirtualList)
      ((NativeVirtualList)node.view).changed = null;
    if (node.view instanceof NativeCanvas){((NativeCanvas)node.view).input.remove();((NativeCanvas)node.view).input.sink=null;((NativeCanvas)node.view).pointer=null;}
  }
  static class PrivateInput extends EditText {
    final boolean masked;
    PrivateInput(Context context, boolean masked) {
      super(context);
      this.masked = masked;
      if (masked)
        setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD);
      setSaveEnabled(false);
    }
    @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
      super.onInitializeAccessibilityNodeInfo(info);
      if (!masked) return;
      info.setPassword(true);
      info.setText(null);
    }
    @Override public void sendAccessibilityEventUnchecked(AccessibilityEvent event) {
      if (masked) {
        event.setPassword(true);
        event.setBeforeText(null);
        event.getText().clear();
      }
      super.sendAccessibilityEventUnchecked(event);
    }
    @Override public boolean dispatchPopulateAccessibilityEvent(AccessibilityEvent event) {
      return masked || super.dispatchPopulateAccessibilityEvent(event);
    }
  }
  // The C shim consumes one typed Rust command batch synchronously on the UI
  // thread.
  public void apply(int op, int id, int parent, int kind, byte[] bytes,
                    byte[] labelBytes, boolean checked, int index) {
    if (op == 44) {
      if (id != 0 || kind < 0 || kind > 2) throw new IllegalArgumentException("Invalid color scheme");
      if (scheme != kind) {
        scheme = kind;
        if (!activityDetached) refreshTheme(systemContext());
      }
      return;
    }
    if (op == 30) {
      handler.post(() -> {
        if (!closed && intentHandler != null)
          intentHandler.accept(bytes == null ? new byte[0] : bytes);
      });
      return;
    }
    String text = decode(bytes), label = decode(labelBytes);
    if (op == 0) {
      if (nodes.containsKey(id))
        throw new IllegalStateException("Duplicate native node");
      enabledDirty = true;
      Node node = new Node();
      node.parent = parent;
      node.kind = kind;
      Node ancestor = nodes.get(parent);
      if (ancestor != null)
        node.owner = ancestor.kind == 15 ? (NativeButton)ancestor.view : ancestor.owner;
      switch (kind) {
      case 9:
        node.component = pendingComponent;
        node.view = node.component.view();
        if (node.view instanceof NativeControls.Ring) {
          NativeControls.Ring ring = (NativeControls.Ring) node.view;
          ring.suspended = controlsSuspended;
          ring.invalidate();
        } else if (node.view instanceof NativeControls.Progress) {
          NativeControls.Progress progress = (NativeControls.Progress) node.view;
          progress.suspended = controlsSuspended; progress.refresh();
        }
        break;
      case 19:
        node.view = NativeFields.badge(this, text, label);
        break;
      case 2:
        TextView field = new TextView(this);
        if (checked) field.setTextIsSelectable(true);
        field.setText(text);
        node.view = field;
        break;
      case 16:
        node.view = new NativeIcon(this, text, label);
        android.content.res.TypedArray iconColors =
            obtainStyledAttributes(new int[]{android.R.attr.textColorPrimary});
        node.textColors = iconColors.getColorStateList(0);
        iconColors.recycle();
        if (node.textColors == null) node.textColors = ColorStateList.valueOf(android.graphics.Color.BLACK);
        break;
      case 3:
      case 15:
        NativeButton button = new NativeButton(this, kind == 3 ? index : 0);
        if (kind == 15) button.compose(label);
        node.defaultGravity = button.getGravity();
        button.setText(text);
        node.view = button;
        break;
      case 17:
      case 18:
      case 4:
      case 12:
        EditText input = kind == 17 ? new NativeFields.Search(this) : kind == 12 ? new PrivateInput(this, true) : new EditText(this);
        input.setSingleLine(true);
        input.setHint(label);
        if (kind == 4) node.defaultHints = input.getHintTextColors();
        if (kind == 18)
          input.setRawInputType(InputType.TYPE_CLASS_NUMBER
              | ((index & 1) != 0 ? InputType.TYPE_NUMBER_FLAG_DECIMAL : 0)
              | ((index & 2) != 0 ? InputType.TYPE_NUMBER_FLAG_SIGNED : 0));
        if (kind == 12) {
          if (checked) {
            input.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD);
            input.setTransformationMethod(null);
          } else {
            input.setTransformationMethod(android.text.method.PasswordTransformationMethod.getInstance());
          }
          input.setContentDescription(label);
        }
        input.setText(text);
        node.view = input;
        break;
      case 13:
        node.view = new NativeOtpInput(this, index, checked, label, text);
        break;
      case 14:
        node.view = new NativeOtpDisplay(this, index, label, text);
        break;
      case 22:
        node.view = new View(this);
        node.view.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
        node.view.setFocusable(false);
        node.view.setOnClickListener(v -> {
          if (nodes.get(id) == node && v.isShown()) send(id, 0, "", false);
        });
        break;
      case 20:
      case 21:
        CompoundButton option = kind == 20 ? new RadioButton(this) : new NativeFields.Mark(this);
        if (kind == 21 && text.isEmpty() && !label.isEmpty())
          option.setContentDescription(label);
        else
          option.setText(text);
        node.view = option;
        break;
      case 5:
      case 11:
        Switch toggle = new Switch(this);
        if (kind == 11) {
          toggle.setShowText(false);
          toggle.setContentDescription(label);
        } else {
          toggle.setText(text);
        }
        toggle.setChecked(checked);
        node.view = toggle;
        break;
      case 7:
        NativeVirtualList virtual = new NativeVirtualList(this);
        if (!label.isEmpty()) virtual.setContentDescription(label);
        virtual.changed = (offset, width,
                           height) -> queueScroll(id, offset, width, height);
        node.view = virtual;
        break;
      case 8:
        NativeCanvas canvas = new NativeCanvas(this);
        canvas.input.node=id;canvas.input.sink=(channel,payload)->interactions().send(channel,id,payload);
        canvas.setContentDescription(label.isEmpty() ? text : label);
        canvas.pointer = (phase, pointerId, x, y, buttons, modifiers) -> {
          if (applying || app == 0 || !nodes.containsKey(id))
            return;
          pointer(app, id, phase, pointerId, x, y, buttons, modifiers);
          flush();
        };
        node.view = canvas;
        break;
      case 6:
        node.view = new RevealScrollView(this);
        break;
      case 0:
      case 1:
      case 10:
        node.view = new NativeContainer(this);
        break;
      default:
        throw new IllegalStateException("Unsupported native node kind " + kind);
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
        node.defaultFontPadding = ((TextView)node.view).getIncludeFontPadding();
        node.textColors = ((TextView)node.view).getTextColors();
        node.defaultTypeface = ((TextView)node.view).getTypeface();
        if (kind == 2) node.defaultFontFeatures = ((TextView)node.view).getFontFeatureSettings();
        node.fontSize = ((TextView)node.view).getTextSize();
      }
      if (node.view instanceof Switch) {
        node.thumbTint = ((Switch)node.view).getThumbTintList();
        node.trackTint = ((Switch)node.view).getTrackTintList();
      }
      if (kind == 2 || kind == 16) applyTint(node);
      node.view.setTag("eidos-" + id);
      node.view.setId(id + 1);
      nodes.put(id, node);
      if (focusOwners != null) focusOwners.put(node.view, id);
      ViewGroup container =
          ancestor == null ? root : ancestor.kind == 15 ? node.owner.content : (ViewGroup)ancestor.view;
      if (container instanceof NativeVirtualList)
        container = ((NativeVirtualList)container).rows;
      ViewGroup.LayoutParams params = container instanceof ScrollView
                                          ? new ScrollView.LayoutParams(0, 0)
                                          : new FrameLayout.LayoutParams(0, 0);
      container.addView(node.mounted(), params);
      if (kind == 3 || kind == 15 || kind == 20 || kind == 21)
        node.view.setOnClickListener(v -> send(id, 0, "", false));
      if (kind == 4 || kind == 12 || kind == 13 || kind == 17 || kind == 18) {
        node.watcher = new TextWatcher() {
          public void beforeTextChanged(CharSequence s, int start, int count,
                                        int after) {}
          public void onTextChanged(CharSequence s, int start, int before,
                                    int count) {
            boolean marked = s instanceof Spannable &&
                android.view.inputmethod.BaseInputConnection.getComposingSpanStart((Spannable)s) >= 0;
            if (node.composition != null) {
              if (nodes.get(id) != node || closed) return;
              if (!applying) node.composition.marked = marked;
            }
            send(id, 1, s.toString(), marked);
          }
          public void afterTextChanged(Editable e) {
            if (node.composition != null && nodes.get(id) == node && !closed)
              node.composition.attach(((EditText)node.view).getText());
          }
        };
        ((EditText)node.view).addTextChangedListener(node.watcher);
      }
      if (kind == 5 || kind == 11)
        ((Switch)node.view)
            .setOnCheckedChangeListener((v, value) -> send(id, 2, "", value));
    } else {
      Node node = nodes.get(id);
      if (node == null)
        throw new IllegalStateException("Unknown native node");
      if (op == 72) {
        NativeContainer container = (NativeContainer)node.view;
        container.hoverObserver = inside -> handler.post(() -> {
          if (closed || app == 0 || nodes.get(id) != node || container.pointerInside != inside)
            return;
          if (inside && (!container.isEnabled() || !container.isShown())) return;
          event(app, id, 13, new byte[0], inside ? 1 : 0);
          flush();
        });
        return;
      }
      if (op == 75) {
        if (node.composition == null) node.composition = new CompositionObserver(node, id);
      } else if (op == 64) {
        Node owner = nodes.get(index);
        if (owner != null && owner.view instanceof RevealScrollView)
          ((RevealScrollView)owner.view).reveal(node.mounted());
      } else if (op == 61) {
        node.view.setTextAlignment(View.TEXT_ALIGNMENT_CENTER);
      } else if (op == 54) {
        if (android.os.Build.VERSION.SDK_INT >= 28)
          node.view.setAccessibilityHeading(true);
      } else if (op == 53) {
        // Override only the exposed node so clearing restores native state descriptions.
        node.view.setAccessibilityDelegate(text.isEmpty() && label.isEmpty() ? null :
            new View.AccessibilityDelegate() {
              @Override public void onInitializeAccessibilityNodeInfo(View view, AccessibilityNodeInfo info) {
                super.onInitializeAccessibilityNodeInfo(view, info);
                if (android.os.Build.VERSION.SDK_INT >= 30) {
                  if (!text.isEmpty()) info.setStateDescription(text);
                } else if (label.isEmpty() && !text.isEmpty()) {
                  info.setHintText(text);
                }
                if (!label.isEmpty()) info.setHintText(label);
              }
            });
        node.view.sendAccessibilityEvent(AccessibilityEvent.TYPE_WINDOW_CONTENT_CHANGED);
      } else if (op == 52) {
        ((NativeButton)node.view).accessibilityHint(text);
      } else if (op == 49) {
        node.placeholderColor = checked ? argb(index) : null;
        applyPlaceholder(node);
      } else if (op == 48) {
        node.view.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
        node.view.setFocusable(false);
      } else if (op == 46) {
        node.plainInsets = index;
        node.background = null;
        node.view.setDefaultFocusHighlightEnabled(false);
        if (node.restoreAppearance != null) node.restoreAppearance.run();
        else {
          node.view.setBackground(null);
          node.applyInsets();
        }
      } else if (op == 69) {
        ((EditText)node.view).setHint(text);
      } else if (op == 47) {
        node.view.setContentDescription(text.isEmpty() ? null : text);
      } else if (op == 45) {
        node.view.setTag(text);
      } else if (op == 43) {
        ((NativeButton)node.view).actionState(index, checked);
      } else if (op == 42) {
        CompoundButton mark = (CompoundButton)node.view;
        if (mark instanceof NativeFields.Mark) ((NativeFields.Mark)mark).update(index);
        else mark.setChecked(index == 1);
      } else if (op == 40) {
        bindNavigation(id, node, index);
      } else if (op == 41) {
        ((NativeButton)node.view).itemInfo(label, index, checked);
      } else if (op == 38) {
        if (root.overlays == null) root.overlays = new NativeOverlays(this, handler);
        node.overlayKind = kind;
        root.overlays.surface(node.view, kind, node.surfaceMask, node.surfaceColor, node.surfaceRadius);
        node.overlaySlot = root.overlays.present(id, kind, (ViewGroup)node.view, presentationView(parent), label, checked, index);
      } else if (op == 39) {
        node.contextMenu = true;
        node.view.setOnLongClickListener(v -> { overlayEvent(id, 6); return true; });
        node.view.setOnContextClickListener(v -> { overlayEvent(id, 6); return true; });
      } else if (op == 35) {
        NativeButton button = (NativeButton)node.view;
        button.selectRow(checked, node.explicitTint);
        refreshContentTint(button.content);
      } else if (op == 36) {
        View page = node.mounted();
        if (index != 3) {
          page.animate().cancel();
          page.setTranslationX(0);
        }
        if (!checked && focus != null) focus.hidden(page);
        page.setVisibility(checked ? View.VISIBLE : View.INVISIBLE);
        if (!checked) page.clearFocus();
        if (checked && (index == 1 || index == 2) && android.animation.ValueAnimator.areAnimatorsEnabled()) {
          int direction = page.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL ? -1 : 1;
          page.setTranslationX(direction * (index == 1 ? 30 : -30) * getResources().getDisplayMetrics().density);
          page.animate().translationX(0).setDuration(180).start();
        }
      } else if (op == 37) {
        backTargets.add(id);
      } else if (op == 33) {
        node.view.setTooltipText(text.isEmpty() ? null : text);
      } else if (op == 34) {
        NativeFields.describe(node.view, label, text, checked, index == 1);
      } else if (op == 32) {
        ((NativeButton)node.view).observe(bits -> {
          if (closed || app == 0 || nodes.get(id) != node) return;
          event(app, id, 4, new byte[0], bits);
          flush();
        });
      } else if (op == 31) {
        EditText input = (EditText)node.view;
        int ime = node.kind == 17 ? EditorInfo.IME_ACTION_SEARCH : EditorInfo.IME_ACTION_DONE;
        input.setImeOptions(ime);
        input.setOnEditorActionListener((field, action, key) -> {
          if (key == null) {
            if (action != ime) return false;
          } else {
            if (key.getKeyCode() != KeyEvent.KEYCODE_ENTER &&
                key.getKeyCode() != KeyEvent.KEYCODE_NUMPAD_ENTER) return false;
            if (key.getAction() != KeyEvent.ACTION_DOWN || key.getRepeatCount() != 0)
              return true;
          }
          if (android.view.inputmethod.BaseInputConnection.getComposingSpanStart(input.getText()) >= 0)
            return false;
          if (!closed && !applying && app != 0 && nodes.get(id) == node && input.isEnabled()) {
            int bits = key == null ? 0 : (key.isShiftPressed() ? 1 : 0) |
                (key.isCtrlPressed() ? 2 : 0) | (key.isAltPressed() ? 4 : 0) | (key.isMetaPressed() ? 8 : 0);
            event(app, id, 3, new byte[0], bits);
            flush();
          }
          return true;
        });
      } else if (op == 4) {
        ((NativeContainer)node.mounted().getParent()).move(node.mounted(), index);
      } else if (op == 1) {
        if (root.overlays != null) root.overlays.remove(id, false);
        disconnect(node);
        ((ViewGroup)node.mounted().getParent()).removeView(node.mounted());
        if(menus!=null)menus.removed(id);
        if(transfers!=null)transfers.removed(id);
        if(interactionEvents!=null)interactionEvents.removed(id);
        if(shortcuts!=null)shortcuts.removedNode(id);
        if (focus != null) focus.removed(id);
        if(focusOwners!=null)focusOwners.remove(node.view);
        backTargets.remove(id);
        nodes.remove(id);
        pendingScroll.remove(id);
      } else if (op == 2 && node.view instanceof NativeOtpDisplay) {
        ((NativeOtpDisplay)node.view).update(text);
      } else if (op == 2 && node.view instanceof TextView) {
        TextView field = (TextView)node.view;
        if (field instanceof EditText &&
            android.view.inputmethod.BaseInputConnection.getComposingSpanStart(((EditText)field).getText()) >= 0)
          return;
        if (!field.getText().toString().equals(text))
          field.setText(text);
      } else if (op == 3)
        ((Switch)node.view).setChecked(checked);
    }
  }
  private void refreshContentTint(ViewGroup group) {
    for (int i = 0; i < group.getChildCount(); i++) {
      View view = group.getChildAt(i);
      Node child = nodes.get(view.getId() - 1);
      if (child == null) continue;
      if (!child.explicitTint && !child.semanticTint && (child.kind == 2 || child.kind == 16))
        applyTint(child);
      if (view instanceof NativeContainer)
        refreshContentTint((NativeContainer)view);
    }
  }
  private static void applyTint(Node n) {
    ColorStateList colors = n.owner == null ? n.textColors : n.owner.getTextColors();
    if (n.owner != null && n.owner.listRow) n.view.setSelected(n.owner.isSelected());
    if (n.view instanceof NativeIcon) ((NativeIcon)n.view).tint(colors);
    else ((TextView)n.view).setTextColor(colors);
  }
  void refreshSemanticColors() {
    if (closed || activityDetached) return;
    for (Node n : nodes.values()) {
      if (n.secondaryPlaceholder || n.placeholderColor != null) applyPlaceholder(n);
      else if ((n.semanticTint || n.focusBorder) && n.restoreAppearance != null)
        n.restoreAppearance.run();
    }
  }
  private void applyPlaceholder(Node n) {
    EditText input = (EditText)n.view;
    if (n.placeholderColor == null && !n.secondaryPlaceholder) {
      input.setHintTextColor(n.defaultHints);
    } else if (environment != null && environment.increasedContrast()) {
      input.setHintTextColor(NativeFields.color(this, android.R.attr.textColorPrimary,
          n.textColors.getDefaultColor()) | 0xff000000);
    } else if (n.placeholderColor != null) {
      input.setHintTextColor(n.placeholderColor);
    } else {
      input.setHintTextColor(NativeFields.color(this, android.R.attr.textColorSecondary,
          n.textColors.getDefaultColor()));
    }
  }
  private static int argb(int rgba) { return (rgba >>> 8) | (rgba << 24); }
  public void appearance(int id, int mask, int background, int foreground,
                         int border, float fontSize, float borderWidth,
                         float radius, float opacity, boolean enabled,
                         float elevation, byte[] family, int weight,
                         boolean italic, int hoverBackground) {
    Node n = nodes.get(id);
    if (n == null)
      throw new IllegalStateException("Unknown appearance node");
    float density = getResources().getDisplayMetrics().density;
    final int requestedWeight = weight;
    final boolean requestedItalic = italic;
    boolean secondary = n.kind == 2 && (mask & (1 << 22)) != 0 && (mask & 2) == 0;
    n.semanticTint = secondary || (n.kind == 2 && (mask & (1 << 20)) != 0);
    n.focusBorder = (n.kind == 0 || n.kind == 1 || n.kind == 10)
        && (mask & (1 << 23)) != 0 && (mask & 4) == 0;
    boolean contrast = (secondary || n.focusBorder) && environment != null && environment.increasedContrast();
    if (n.view instanceof TextView || n.kind == 14 || n.kind == 16 || n.focusBorder)
      n.restoreAppearance = () -> appearance(id, mask, background, foreground, border, fontSize,
          borderWidth, radius, opacity, enabled, elevation, family, requestedWeight, requestedItalic, hoverBackground);
    else
      n.restoreAppearance = null;
    NativeButton button = n.view instanceof NativeButton ? (NativeButton)n.view : null;
    Drawable base = button == null ? n.background : button.presentation(mask);
    boolean hover = button != null && (mask & 8192) != 0;
    if ((mask & 53) != 0 || hover) {
      GradientDrawable shape = new GradientDrawable();
      int normal = (mask & 1) != 0 ? argb(background) : 0;
      if (hover)
        shape.setColor(new ColorStateList(
            new int[][] {{android.R.attr.state_enabled, android.R.attr.state_hovered}, {}},
            new int[] {argb(hoverBackground), normal}));
      else
        shape.setColor(normal);
      if ((mask & 16) != 0)
        shape.setStroke(Math.round(borderWidth * density),
                        (mask & 4) != 0 ? argb(border) : n.focusBorder
                            ? NativeFields.color(this, contrast ? android.R.attr.textColorPrimary
                                : android.R.attr.colorControlActivated, dark ? 0xffffffff : 0xff000000)
                            : 0);
      shape.setCornerRadius((mask & 32) != 0 ? radius * density : 0);
      Drawable fill = shape;
      if ((mask & 1) == 0 && base != null)
        fill = new LayerDrawable(new Drawable[] {base, shape});
      if (button != null || n.kind == 5 || n.kind == 11) {
        TypedValue highlight = new TypedValue();
        getTheme().resolveAttribute(android.R.attr.colorControlHighlight,
                                    highlight, true);
        fill = new RippleDrawable(ColorStateList.valueOf(highlight.data), fill,
                                  null);
      }
      n.view.setBackground(fill);
    } else
      n.view.setBackground(base);
    boolean leading = n.kind == 3 && (mask & 16384) != 0;
    boolean trailing = n.kind == 3 && (mask & 524288) != 0;
    if (n.kind == 3)
      ((Button)n.view).setGravity(leading || trailing
          ? (trailing ? Gravity.END : Gravity.START) | Gravity.CENTER_VERTICAL : n.defaultGravity);
    boolean insetFree = n.kind == 2 && (mask & (1 << 26)) != 0;
    if (insetFree)
      n.view.setPadding(0, 0, 0, 0);
    else if (n.plainInsets != null)
      n.applyInsets();
    else if (trailing)
      n.view.setPaddingRelative(n.left, n.top, Math.round(12 * density), n.bottom);
    else if (leading)
      n.view.setPaddingRelative(Math.round(12 * density), n.top, n.right, n.bottom);
    else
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
    if (n.kind == 0) {
      n.surfaceMask = mask;
      n.surfaceColor = argb(background);
      n.surfaceRadius = radius * density;
      if (n.overlayKind != 0)
        root.overlays.surface(n.view, n.overlayKind, mask, n.surfaceColor, n.surfaceRadius);
    }
    if (n.view instanceof NativeOtpDisplay)
      ((NativeOtpDisplay)n.view).style((mask & 2) != 0 ? argb(foreground) : null,
                                       (mask & 8) != 0 ? fontSize : 26);
    if (n.view instanceof TextView) {
      TextView field = (TextView)n.view;
      Typeface face = n.defaultTypeface;
      if ((mask & (1024 | 2048 | 4096)) != 0) {
        if (face == null) face = Typeface.DEFAULT;
        if ((mask & 4096) == 0) italic = face.isItalic();
        boolean numeric = android.os.Build.VERSION.SDK_INT >= 28;
        if ((mask & 2048) == 0)
          weight = numeric ? face.getWeight() : (face.isBold() ? 700 : 400);
        if ((mask & 1024) != 0)
          face = Typeface.create(new String(family, StandardCharsets.UTF_8), Typeface.NORMAL);
        face = numeric ? Typeface.create(face, weight, italic)
                       : Typeface.create(face, (weight >= 600 ? Typeface.BOLD : 0)
                                               | (italic ? Typeface.ITALIC : 0));
      }
      field.setTypeface(face);
      if (n.kind == 4) {
        boolean secondaryHint = (mask & (1 << 25)) != 0;
        boolean refreshHint = secondaryHint || n.secondaryPlaceholder || n.placeholderColor != null;
        n.secondaryPlaceholder = secondaryHint;
        if (refreshHint) applyPlaceholder(n);
      }
      if (n.kind == 2) {
        TextUtils.TruncateAt ellipsis = null;
        if ((mask & (1 << 24)) != 0)
          ellipsis = (mask & (1 << 31)) != 0 ? TextUtils.TruncateAt.MIDDLE : TextUtils.TruncateAt.END;
        if (n.ellipsis != ellipsis || n.insetFree != insetFree) {
          field.setIncludeFontPadding(!insetFree && n.defaultFontPadding);
          field.setMaxLines(ellipsis != null || insetFree ? 1 : Integer.MAX_VALUE);
          n.insetFree = insetFree;
          field.setEllipsize(ellipsis);
          n.ellipsis = ellipsis;
        }
        String features = n.defaultFontFeatures;
        if ((mask & (1 << 21)) != 0)
          features = (features == null || features.isEmpty() ? "" : features + ", ") + "'tnum' 1";
        field.setFontFeatureSettings(features);
      }
      n.explicitTint = (mask & 2) != 0;
      if (n.explicitTint) field.setTextColor(argb(foreground));
      else if (n.kind == 2 && (mask & 1048576) != 0)
        field.setTextColor(NativeFields.color(this, android.R.attr.colorError, n.textColors.getDefaultColor()));
      else if (secondary)
        field.setTextColor(NativeFields.color(this, contrast ? android.R.attr.textColorPrimary
            : android.R.attr.textColorSecondary, n.textColors.getDefaultColor()));
      else if (button == null) applyTint(n);
      if (n.kind == 15) refreshContentTint(button.content);
      field.setTextSize((mask & 8) != 0 ? TypedValue.COMPLEX_UNIT_SP
                                        : TypedValue.COMPLEX_UNIT_PX,
                        (mask & 8) != 0 ? fontSize : n.fontSize);
    }
    if (n.kind == 16) {
      n.explicitTint = (mask & 2) != 0;
      if (n.explicitTint) ((NativeIcon)n.view).tint(ColorStateList.valueOf(argb(foreground)));
      else applyTint(n);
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
    n.mounted().setAlpha((mask & 64) != 0 ? opacity : 1);
    boolean nextEnabled = (mask & 128) == 0 || enabled;
    if (n.enabled != nextEnabled)
      enabledDirty = true;
    n.enabled = nextEnabled;
    if (n.kind == 15) {
      float z = (mask & 256) != 0 ? elevation * density : n.defaultElevation;
      button.content.setTranslationZ(z + 16 * density);
    }
    if ((mask & 256) != 0 || (button != null && (button.listRow || (mask & (1 << 16)) != 0))) {
      n.view.setStateListAnimator(null);
      n.view.setTranslationZ(0);
      n.view.setElevation((mask & 256) != 0 ? elevation * density : 0);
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
      if (node.view.isEnabled() != enabled) {
        node.view.setEnabled(enabled);
        if (node.composition != null) {
          if (!enabled) node.composition.marked = false;
          else node.composition.schedule(node.composition.buffer);
        }
      }
    }
  }
  private void queueScroll(int id, double offset, float width, float height) {
    if (applying)
      return;
    pendingScroll.put(id, new double[] {offset, width, height});
    if (scrollScheduled)
      return;
    scrollScheduled = true;
    root.post(() -> {
      scrollScheduled = false;
      HashMap<Integer, double[]> pending = new HashMap<>(pendingScroll);
      pendingScroll.clear();
      if (app == 0)
        return;
      for (java.util.Map.Entry<Integer, double[]> entry : pending.entrySet())
        if (nodes.containsKey(entry.getKey())) {
          double[] v = entry.getValue();
          scroll(app, entry.getKey(), v[0], (float)v[1], (float)v[2]);
          flush();
        }
    });
  }
  public void virtualMetrics(int id, double extent, double offset) {
    ((NativeVirtualList)nodes.get(id).view).metrics(extent, offset);
  }
  public void drawing(int id, float width, float height, int[] ops,
                      int[] colors, float[] args, byte[][] texts) {
    ((NativeCanvas)nodes.get(id).view)
        .replace(width, height, ops, colors, args, texts);
  }
  int[] shortcutPath(View origin) {
    View view=origin;Integer id=null;boolean inside=false;
    while(view!=null) {
      if(!view.isEnabled()||view.getVisibility()!=View.VISIBLE||view.getAlpha()==0)return null;
      if(id==null&&focusOwners!=null)id=focusOwners.get(view);
      if(view==root)inside=true;
      view=view.getParent() instanceof View?(View)view.getParent():null;
    }
    if(!inside)return null;
    java.util.ArrayList<Integer> path=new java.util.ArrayList<>();int current=id==null?0:id;
    while(current>=0) {Node node=nodes.get(current);if(node==null||!node.enabled||!node.view.isShown())return null;path.add(current);current=node.parent;}
    return path.stream().mapToInt(Integer::intValue).toArray();
  }
  int shortcutKeyboardState(View view,int id) {
    Node node=nodes.get(id);if(node==null)return 0;
    if (node.kind == 2 && view instanceof TextView && ((TextView)view).isTextSelectable())
      return EidosNativeRegistry.KeyboardState.TEXT_INPUT.ordinal();
    if(view instanceof NativeControls.Slider || view instanceof NativeControls.Choice)return 1;
    if(node.component!=null) {
      EidosNativeRegistry.KeyboardState state=node.component.keyboardState();
      return state==null?0:state.ordinal();
    }
    return view==root||node.kind==3||node.kind==15||node.kind==5||node.kind==11?1:0;
  }
  private native void shortcutSnapshot(long app,byte[] bytes);
  void shortcutInvoked(byte[] bytes) {if(servicesReady()){shortcutSnapshot(app,bytes);flush();}}
  void overlayFocusChanged() { if (focus != null) focus.refresh(); }
  View focusedView() {
    return root.overlays != null && root.overlays.inWindow()
        ? root.overlays.focused() : root.findFocus();
  }
  int focusOwner(View view) {
    while (view != null && view != root) {
      Integer id = focusOwners == null ? null : focusOwners.get(view);
      if (id != null) {
        Node node = nodes.get(id);
        return node == null || node.kind == 0 || node.kind == 1 || node.kind == 6 || node.kind == 7 || node.kind == 10 ? 0 : id;
      }
      view = view.getParent() instanceof View ? (View)view.getParent() : null;
    }
    return 0;
  }
  boolean inSubtree(int id, View subtree) {
    Node node = nodes.get(id);
    for (View view = node == null ? null : node.view; view != null;
         view = view.getParent() instanceof View ? (View)view.getParent() : null) {
      if (view == subtree) return true;
    }
    return false;
  }
  private static boolean composing(View view) {
    if (!(view instanceof EditText)) return false;
    Editable text = ((EditText)view).getText();
    return text != null && (BaseInputConnection.getComposingSpanStart(text) >= 0 ||
        BaseInputConnection.getComposingSpanEnd(text) >= 0);
  }
  void requestNativeFocus(int id, boolean selectAll) {
    Node node = nodes.get(id);
    if (node == null || !node.view.hasWindowFocus() || !root.isAttachedToWindow()
        || !node.view.isShown() || !node.view.isEnabled() || focusOwner(node.view) != id) return;
    View ancestor = node.view;
    while (ancestor != null) {
      if (!ancestor.isEnabled()) return;
      ancestor = ancestor.getParent() instanceof View ? (View)ancestor.getParent() : null;
    }
    if (selectAll) {
      if ((node.kind != 4 && node.kind != 17) || composing(node.view) ||
          composing(node.view.getRootView().findFocus())) return;
      EditText input = (EditText)node.view;
      if ((input.isFocused() || input.requestFocus()) && nodes.get(id) == node &&
          input.isFocused() && input.isShown() && !composing(input)) input.selectAll();
    } else if (node.component != null) node.component.requestFocus(); else node.view.requestFocus();
  }
  private native void focusSnapshot(long app, byte[] bytes);
  void focusChanged(byte[] bytes) {
    if (servicesReady()) { focusSnapshot(app, bytes); flush(); }
  }
  private native void environmentSnapshot(long app, byte[] bytes);
  void environmentChanged(byte[] bytes) {
    if (servicesReady()) { environmentSnapshot(app, bytes); flush(); }
  }
  boolean servicesReady() { return !closed && !activityDetached && !applying && !pumping; }
  void flush() {
    if (closed || activityDetached)
      return;
    if (pumping)
      return;
    pumping = true;
    applying = true;
    try {
      boolean needsLayout = true;
      for (int pass = 0; pass < 64; pass++) {
        int count = updates(app);
        if (enabledDirty) {
          updateEnabled();
          enabledDirty = false;
        }
        boolean viewportChanged = reportViewports();
        if (viewportChanged) {
          needsLayout = true;
          continue;
        }
        if (count == 0 && !needsLayout)
          return;
        performLayout();
        needsLayout = false;
      }
      root.post(() -> {
        if (app != 0)
          flush();
      });
    } finally {
      applying = false;
      pumping = false;
      if (root.overlays != null) root.overlays.sync();
      updateBack();
      services.resume();
      if (environment != null) environment.resume();
      if (focus != null) focus.resume();
      if(shortcuts!=null)shortcuts.resume(); if(menus!=null)menus.resume(); NativeWindows.resume();
      if (imagePool != null) imagePool.resume();
      if(interactionEvents!=null)interactionEvents.resume();
    }
  }
  public float[] measure(int id, float width, float height) {
    Node node = nodes.get(id);
    if (!node.textProbed && node.view instanceof TextView && node.view.isLaidOut()) {
      node.textProbed = true;
      probedText.add(node);
    }
    if (node.component != null)
      return node.component.measure(width, height);
    View view = node.view;
    float density = getResources().getDisplayMetrics().density;
    view.measure(View.MeasureSpec.makeMeasureSpec(
                     width < 0 ? 0 : Math.round(width * density),
                     width < 0 ? View.MeasureSpec.UNSPECIFIED
                               : View.MeasureSpec.AT_MOST),
                 View.MeasureSpec.makeMeasureSpec(
                     height < 0 ? 0 : Math.round(height * density),
                     height < 0 ? View.MeasureSpec.UNSPECIFIED
                                : View.MeasureSpec.AT_MOST));
    // Layout rounds edges in dp. Keep the final glyph and font padding
    // inside the allocated frame even on fractional-density displays.
    return new float[] {(float)Math.ceil(view.getMeasuredWidth() / density),
                        (float)Math.ceil(view.getMeasuredHeight() / density)};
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
      if (parent != null && parent.view instanceof NativeVirtualList)
        top += parent.view.getScrollY();
      FrameLayout.LayoutParams p =
          (FrameLayout.LayoutParams)n.mounted().getLayoutParams();
      if (p.width == width && p.height == height && p.leftMargin == left &&
          p.topMargin == top)
        continue;
      p.width = width;
      p.height = height;
      p.leftMargin = left;
      p.topMargin = top;
      n.mounted().setLayoutParams(p);
    }
    // A descendant may change without changing its row's outer dimensions.
    java.util.LinkedHashSet<Node> allocations = new java.util.LinkedHashSet<>();
    for (int id : ids) {
      Node n = nodes.get(id);
      if (n.view instanceof NativeVirtualList)
        allocations.add(n);
      while (n != null) {
        Node parent = nodes.get(n.parent);
        if (parent != null && parent.view instanceof NativeVirtualList)
          allocations.add(n);
        n = parent;
      }
    }
    for (Node n : allocations) {
      FrameLayout.LayoutParams p =
          (FrameLayout.LayoutParams)n.mounted().getLayoutParams();
      n.mounted().measure(
          View.MeasureSpec.makeMeasureSpec(p.width, View.MeasureSpec.EXACTLY),
          View.MeasureSpec.makeMeasureSpec(p.height, View.MeasureSpec.EXACTLY));
      n.mounted().layout(p.leftMargin, p.topMargin, p.leftMargin + p.width,
                    p.topMargin + p.height);
    }
  }

  private void arrange() { flush(); }
  private void restoreTextMeasurements() {
    // Intrinsic probes replace TextView's line layout even when Taffy sends
    // no frame delta. The mount owns the frame, but the child was probed.
    for (int i = 0; i < probedText.size(); i++) {
      Node node = probedText.get(i);
      TextView text = (TextView)node.view;
      View mount = node.mounted();
      if (!text.isLaidOut() || text.isLayoutRequested() || mount.isLayoutRequested())
        continue;
      int width = text.getWidth(), height = text.getHeight();
      if (width <= 0 || height <= 0)
        continue;
      if (text.getMeasuredWidth() == width && text.getMeasuredHeight() == height
          && text.getLayout() != null && text.getLayout().getWidth()
              == width - text.getCompoundPaddingLeft() - text.getCompoundPaddingRight())
        continue;
      // A cached exact measurement can restore dimensions without rebuilding
      // lines. Force only this leaf and finish its layout at unchanged bounds.
      text.forceLayout();
      text.measure(View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
                   View.MeasureSpec.makeMeasureSpec(height, View.MeasureSpec.EXACTLY));
      text.layout(text.getLeft(), text.getTop(), text.getRight(), text.getBottom());
    }
  }

  private void performLayout() {
    if (app == 0 || (proposedWidth < 0 && root.getWidth() == 0))
      return;
    float density = getResources().getDisplayMetrics().density;
    boolean wasApplying = applying;
    applying = true;
    try {
      if (proposedWidth < 0) {
        layout(app, root.getWidth() / density, root.getHeight() / density);
      } else {
        float height = layout(app, proposedWidth, -1);
        if (height >= 0 && (preferredHeight != height || preferredWidth != proposedWidth)) {
          preferredHeight = height;
          preferredWidth = proposedWidth;
          root.requestLayout();
          if (!sizeQueued && sizeHandler != null) {
            sizeQueued = true;
            handler.post(sizeChanged);
          }
        }
      }
      restoreTextMeasurements();
    } finally {
      for (int i = 0; i < probedText.size(); i++)
        probedText.get(i).textProbed = false;
      probedText.clear();
      applying = wasApplying;
    }
  }
  private boolean reportViewports() {
    for (java.util.Map.Entry<Integer, Node> entry : nodes.entrySet()) {
      Node n = entry.getValue();
      if (n.kind == 7 && n.width > 0 && n.height > 0 &&
          (n.reportedWidth != n.width || n.reportedHeight != n.height)) {
        n.reportedWidth = n.width;
        n.reportedHeight = n.height;
        scroll(app, entry.getKey(), ((NativeVirtualList)n.view).offset, n.width,
               n.height);
        return true;
      }
    }
    return false;
  }
}
