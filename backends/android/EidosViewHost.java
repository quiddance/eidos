package dev.eidos;
import android.content.Context;
import android.content.MutableContextWrapper;
import android.content.res.ColorStateList;
import android.graphics.Outline;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.LayerDrawable;
import android.graphics.drawable.RippleDrawable;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.*;
import android.util.TypedValue;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewOutlineProvider;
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
  void detachActivity() {
    mainThread();activityDetached=true;
    if(menus!=null)menus.detachOwner();
    if(transfers!=null)transfers.detach();
    detachedRequests=services.detachOwner();
    root.environmentChanged=null;
    if(environment!=null){environment.close();environment=null;}
    if(root.getParent() instanceof ViewGroup)((ViewGroup)root.getParent()).removeView(root);
    setBaseContext(getApplicationContext());
  }
  void rebindActivity(Context context) {
    mainThread();setBaseContext(context);activityDetached=false;
    services=new SystemServices(this,this,decode(identifier(app)),(id,status,payload)->{if(!closed){serviceResult(app,id,status,payload);flush();}});
    environment=new NativeEnvironment(this);root.environmentChanged=this::configurationChanged;environment.initial();
    int[] cancelled=detachedRequests;detachedRequests=new int[0];
    services.cancelledOwnerRequests(cancelled);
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
  public void focusCommand(int op, int id) {
    if (focus == null) {
      ensureFocusOwners();
      focus = new NativeFocus(this);
    }
    focus.command(op, id);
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
          if (node.view instanceof NativeControls.Progress) {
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

  static final class NativeContainer extends FrameLayout {
    NativeShortcuts shortcuts;
    NativeTransfers transfers;
    @Override public boolean dispatchTouchEvent(android.view.MotionEvent event){if(transfers!=null)transfers.touch(event);return super.dispatchTouchEvent(event);}
    @Override public boolean dispatchDragEvent(android.view.DragEvent event){return transfers!=null&&transfers.drag(event) || super.dispatchDragEvent(event);}
    @Override public boolean dispatchKeyShortcutEvent(android.view.KeyEvent event) {
      return shortcuts!=null&&shortcuts.handle(event,false) || super.dispatchKeyShortcutEvent(event);
    }
    @Override public boolean dispatchKeyEvent(android.view.KeyEvent event) {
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
    EidosNativeRegistry.Component component;
    int parent, kind;
    float x, y, width, height, reportedWidth = -1, reportedHeight = -1;
    TextWatcher watcher;
    Drawable background;
    ColorStateList textColors, thumbTint, trackTint;
    float fontSize, defaultElevation, defaultTranslationZ;
    android.animation.StateListAnimator animator;
    boolean enabled = true;
    int left, top, right, bottom;
  }
  private final HashMap<Integer, Node> nodes = new HashMap<>();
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
                            boolean checked);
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
  public void useFixedViewport() {
    requireReady();
    proposedWidth = preferredWidth = preferredHeight = -1;
    deliveredWidth = deliveredHeight = -1;
    flush();
  }
  private void configurationChanged() {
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
    this.registry = registry;
    app = application == 0 ? create() : application;
    root = new NativeContainer(this);
    root.addOnAttachStateChangeListener(new View.OnAttachStateChangeListener(){
      public void onViewAttachedToWindow(View view){handler.post(()->{if(!closed){NativeWindows.capabilities(app,NativeWindows.owner(EidosViewHost.this) instanceof EidosHost?5:1);flush();}});}
      public void onViewDetachedFromWindow(View view){}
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
  private void send(int id, int kind, String text, boolean checked) {
    if (applying || app == 0 || !nodes.containsKey(id) ||
        !nodes.get(id).view.isEnabled())
      return;
    event(app, id, kind, text.getBytes(StandardCharsets.UTF_8), checked);
    flush();
  }
  private void disconnect(Node node) {
    if (node.component != null)
      node.component.dispose();
    if (node.view instanceof EditText && node.watcher != null)
      ((EditText)node.view).removeTextChangedListener(node.watcher);
    if (node.view instanceof Switch)
      ((Switch)node.view).setOnCheckedChangeListener(null);
    node.view.setOnClickListener(null);
    if (node.view instanceof NativeVirtualList)
      ((NativeVirtualList)node.view).changed = null;
    if (node.view instanceof NativeCanvas){((NativeCanvas)node.view).input.remove();((NativeCanvas)node.view).input.sink=null;((NativeCanvas)node.view).pointer=null;}
  }
  // The C shim consumes one typed Rust command batch synchronously on the UI
  // thread.
  public void apply(int op, int id, int parent, int kind, byte[] bytes,
                    byte[] labelBytes, boolean checked, int index) {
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
      switch (kind) {
      case 9:
        node.component = pendingComponent;
        node.view = node.component.view();
        if (node.view instanceof NativeControls.Progress) {
          NativeControls.Progress progress = (NativeControls.Progress) node.view;
          progress.suspended = controlsSuspended; progress.refresh();
        }
        break;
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
      case 7:
        NativeVirtualList virtual = new NativeVirtualList(this);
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
        node.view = new ScrollView(this);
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
      if (focusOwners != null) focusOwners.put(node.view, id);
      ViewGroup container =
          parent < 0 ? root : (ViewGroup)nodes.get(parent).view;
      if (container instanceof NativeVirtualList)
        container = ((NativeVirtualList)container).rows;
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
        if(menus!=null)menus.removed(id);
        if(transfers!=null)transfers.removed(id);
        if(interactionEvents!=null)interactionEvents.removed(id);
        if(shortcuts!=null)shortcuts.removedNode(id);
        if (focus != null) focus.removed(id);
        if(focusOwners!=null)focusOwners.remove(node.view);
        nodes.remove(id);
        pendingScroll.remove(id);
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
    if(view instanceof NativeControls.Slider || view instanceof NativeControls.Choice)return 1;
    if(node.component!=null) {
      EidosNativeRegistry.KeyboardState state=node.component.keyboardState();
      return state==null?0:state.ordinal();
    }
    return view==root||node.kind==3||node.kind==5?1:0;
  }
  private native void shortcutSnapshot(long app,byte[] bytes);
  void shortcutInvoked(byte[] bytes) {if(servicesReady()){shortcutSnapshot(app,bytes);flush();}}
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
  void requestNativeFocus(int id) {
    Node node = nodes.get(id);
    if (node == null || !root.hasWindowFocus() || !root.isAttachedToWindow()
        || !node.view.isShown() || !node.view.isEnabled() || focusOwner(node.view) != id) return;
    View ancestor = node.view;
    while (ancestor != null) {
      if (!ancestor.isEnabled()) return;
      ancestor = ancestor.getParent() instanceof View ? (View)ancestor.getParent() : null;
    }
    if (node.component != null) node.component.requestFocus(); else node.view.requestFocus();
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
    if (node.component != null)
      return node.component.measure(width, height);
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
      if (parent != null && parent.view instanceof NativeVirtualList)
        top += parent.view.getScrollY();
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
          (FrameLayout.LayoutParams)n.view.getLayoutParams();
      n.view.measure(
          View.MeasureSpec.makeMeasureSpec(p.width, View.MeasureSpec.EXACTLY),
          View.MeasureSpec.makeMeasureSpec(p.height, View.MeasureSpec.EXACTLY));
      n.view.layout(p.leftMargin, p.topMargin, p.leftMargin + p.width,
                    p.topMargin + p.height);
    }
  }

  private void arrange() { flush(); }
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
    } finally {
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
