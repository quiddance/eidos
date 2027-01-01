package dev.eidos;
import android.os.Handler;
import android.os.Looper;
import android.view.View;
import android.view.ViewTreeObserver;
import java.lang.ref.WeakReference;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

final class NativeFocus implements ViewTreeObserver.OnGlobalFocusChangeListener,
    ViewTreeObserver.OnWindowFocusChangeListener, View.OnAttachStateChangeListener {
  private final WeakReference<EidosViewHost> host;
  private final Handler handler = new Handler(Looper.getMainLooper());
  private ViewTreeObserver tree;
  private Integer pending;
  private boolean dirty, queued, closed, selectAll;
  private int last = -1;
  private final Runnable delivery = () -> { queued = false; deliver(); };
  NativeFocus(EidosViewHost owner) {
    host = new WeakReference<>(owner);
    owner.root().addOnAttachStateChangeListener(this);
    attach();
  }
  void command(int op, int id, boolean select) {
    if (op == 13) {
      pending = id;
      selectAll = select;
    }
    refresh();
  }
  void hidden(View subtree) {
    EidosViewHost owner = host.get();
    if (pending != null && owner != null && owner.inSubtree(pending, subtree)) pending = null;
    refresh();
  }
  private void detach() {
    if (tree != null && tree.isAlive()) {
      tree.removeOnGlobalFocusChangeListener(this);
      tree.removeOnWindowFocusChangeListener(this);
    }
    tree = null;
  }
  private void attach() {
    detach();
    EidosViewHost owner = host.get();
    if (owner != null && owner.root().isAttachedToWindow()) {
      tree = owner.root().getViewTreeObserver();
      tree.addOnGlobalFocusChangeListener(this);
      tree.addOnWindowFocusChangeListener(this);
    }
    refresh();
  }
  @Override public void onViewAttachedToWindow(View view) { attach(); }
  @Override public void onViewDetachedFromWindow(View view) { pending = null; detach(); refresh(); }
  @Override public void onGlobalFocusChanged(View oldFocus, View newFocus) { refresh(); }
  @Override public void onWindowFocusChanged(boolean focused) { refresh(); }
  void cancelPending(int id) { if (pending != null && pending == id) pending = null; }
  void removed(int id) { cancelPending(id); refresh(); }
  void refresh() { if (!closed) { dirty = true; resume(); } }
  void resume() {
    EidosViewHost owner = host.get();
    if (!dirty || queued || owner == null || !owner.servicesReady()) return;
    queued = true; handler.post(delivery);
  }
  private void deliver() {
    EidosViewHost owner = host.get();
    if (closed || !dirty || owner == null || !owner.servicesReady()) return;
    dirty = false;
    if (pending != null) { int id = pending; pending = null; owner.requestNativeFocus(id, selectAll); }
    if (closed || host.get() != owner || !owner.servicesReady()) return;
    int focused = owner.root().isAttachedToWindow() ? owner.focusOwner(owner.focusedView()) : 0;
    if (last == focused) return;
    last = focused;
    owner.focusChanged(ByteBuffer.allocate(12).order(ByteOrder.LITTLE_ENDIAN)
        .putInt(1).putInt(focused).putInt(0).array());
  }
  void close() {
    closed = true; pending = null; handler.removeCallbacksAndMessages(null); detach();
    EidosViewHost owner = host.get();
    if (owner != null) owner.root().removeOnAttachStateChangeListener(this);
    host.clear();
  }
}
