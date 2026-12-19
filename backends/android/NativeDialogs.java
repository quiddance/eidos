package dev.eidos;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Application;
import android.os.Bundle;
import android.view.ViewTreeObserver;
import android.content.Context;
import android.content.ContextWrapper;
import java.lang.ref.WeakReference;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.CodingErrorAction;
import java.nio.charset.StandardCharsets;
import java.util.WeakHashMap;

// UI-thread only; keys represent actual native owners, including embedded hosts.
final class PresentationLease {
  private static final WeakHashMap<Activity, PresentationLease> owners = new WeakHashMap<>();
  private final WeakReference<Activity> owner;
  private PresentationLease(Activity owner) { this.owner = new WeakReference<>(owner); }
  static PresentationLease acquire(Activity owner) {
    if (owners.containsKey(owner)) return null;
    PresentationLease lease = new PresentationLease(owner); owners.put(owner, lease); return lease;
  }
  void release() { Activity value = owner.get(); if (value != null && owners.get(value) == this) owners.remove(value); owner.clear(); }
}

final class NativeDialogs {
  private Activity activity;
  private final SystemServices.Reply reply;
  private AlertDialog dialog;
  private PresentationLease lease;
  private int request;
  private boolean accepted;
  private boolean ownerPaused;
  private Runnable completion;
  private ViewTreeObserver focusObserver;
  private ViewTreeObserver.OnWindowFocusChangeListener focusListener;
  private Application.ActivityLifecycleCallbacks lifecycle;
  private void observeOwner() {
    final Activity owner = activity;
    final int ticket = request;
    ownerPaused = false;
    focusObserver = owner.getWindow().getDecorView().getViewTreeObserver();
    focusListener = focused -> { if (activity == owner && request == ticket && focused) deliverCompletion(); };
    focusObserver.addOnWindowFocusChangeListener(focusListener);
    lifecycle = new Application.ActivityLifecycleCallbacks() {
      public void onActivityPaused(Activity value) { if (value == owner && activity == owner && request == ticket) { ownerPaused = true; deliverCompletion(); } }
      public void onActivityResumed(Activity value) { if (value == owner && activity == owner && request == ticket) ownerPaused = false; }
      public void onActivityDestroyed(Activity value) { if (value == owner && activity == owner && request == ticket) cancel(request); }
      public void onActivityCreated(Activity value, Bundle state) {}
      public void onActivityStarted(Activity value) {}
      public void onActivityStopped(Activity value) {}
      public void onActivitySaveInstanceState(Activity value, Bundle state) {}
    };
    owner.getApplication().registerActivityLifecycleCallbacks(lifecycle);
  }
  private void unobserveOwner() {
    if (focusListener != null) {
      ViewTreeObserver observer = focusObserver;
      if (observer != null && !observer.isAlive() && activity != null) observer = activity.getWindow().getDecorView().getViewTreeObserver();
      if (observer != null && observer.isAlive()) observer.removeOnWindowFocusChangeListener(focusListener);
    }
    if (lifecycle != null && activity != null) activity.getApplication().unregisterActivityLifecycleCallbacks(lifecycle);
    focusObserver = null; focusListener = null; lifecycle = null;
  }
  private void deliverCompletion() {
    if (completion == null || activity == null || (!ownerPaused && !activity.hasWindowFocus())) return;
    Runnable result = completion; completion = null; request = 0;
    unobserveOwner(); result.run();
  }
  private final Context themed;
  NativeDialogs(Context context, SystemServices.Reply reply) {
    themed = context;
    this.reply = reply;
    while (context instanceof ContextWrapper && !(context instanceof Activity)) {
      Context next = ((ContextWrapper)context).getBaseContext(); if (next == context) break; context = next;
    }
    if (context instanceof Activity) activity = (Activity)context;
  }
  boolean available() { return activity != null && !activity.isFinishing() && !activity.isDestroyed() && !activity.getFragmentManager().isStateSaved() && activity.hasWindowFocus() && activity.getWindow().getDecorView().isAttachedToWindow(); }
  static String[] decode(byte[] bytes, boolean confirm) {
    if (bytes.length > 16916 || bytes.length < 20) return null;
    try {
      ByteBuffer data = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
      if (data.getInt() != 1) return null;
      String[] fields = new String[4];
      for (int index = 0; index < 4; index++) {
        if (data.remaining() < 4) return null;
        int count = data.getInt(), maximum = index == 1 ? 16384 : index == 0 ? 256 : 128;
        if (count < 0 || count > maximum || count > data.remaining()) return null;
        if ((index == 2 || index == 3 && confirm) && count == 0 || index == 3 && !confirm && count != 0) return null;
        ByteBuffer field = data.slice(); field.limit(count);
        String text = StandardCharsets.UTF_8.newDecoder().onMalformedInput(CodingErrorAction.REPORT).onUnmappableCharacter(CodingErrorAction.REPORT).decode(field).toString();
        for (int offset = 0; offset < text.length(); offset++) {
          char value = text.charAt(offset);
          if (index == 1 && (value == '\t' || value == '\n')) continue;
          if (value < 32 || value >= 127 && value <= 159 || index != 1 && (value == 0x2028 || value == 0x2029)) return null;
        }
        fields[index] = text; data.position(data.position() + count);
      }
      return data.hasRemaining() ? null : fields;
    } catch (java.nio.charset.CharacterCodingException invalid) { return null; }
  }
  void start(int id, int kind, byte[] bytes) {
    String[] fields = decode(bytes, kind == 10);
    if (fields == null) { fail(id, 6, "Invalid dialog input"); return; }
    if (request != 0) { fail(id, 8, "A dialog is already active"); return; }
    if (!available()) { fail(id, 5, "Dialog owner unavailable"); return; }
    lease = PresentationLease.acquire(activity);
    if (lease == null) { fail(id, 8, "Owner presentation is busy"); return; }
    request = id; accepted = false;
    try {
      observeOwner();
      AlertDialog.Builder builder = new AlertDialog.Builder(themed).setTitle(fields[0]).setMessage(fields[1])
          .setPositiveButton(fields[2], (value, which) -> accepted = true);
      if (kind == 10) builder.setNegativeButton(fields[3], (value, which) -> accepted = false);
      dialog = builder.create();
      dialog.setOnCancelListener(value -> accepted = false);
      dialog.setOnDismissListener(value -> finish(id, kind, accepted));
      dialog.show();
    } catch (RuntimeException failure) { cancel(id); fail(id, 5, "Dialog presentation unavailable"); }
  }
  private void fail(int id, int status, String text) { reply.send(id, status, text.getBytes(StandardCharsets.UTF_8)); }
  private void finish(int id, int kind, boolean accepted) {
    if (dialog == null || request != id) return;
    dialog.setOnCancelListener(null); dialog.setOnDismissListener(null); dialog = null;
    if (lease != null) lease.release(); lease = null;
    completion = () -> reply.send(id, 0, kind == 10 ? ByteBuffer.allocate(4).order(ByteOrder.LITTLE_ENDIAN).putInt(accepted ? 1 : 0).array() : new byte[0]);
    deliverCompletion();
  }
  void cancel(int id) {
    if (request != id) return;
    AlertDialog owned = dialog; dialog = null; request = 0; completion = null; unobserveOwner();
    try { if (owned != null) { owned.setOnCancelListener(null); owned.setOnDismissListener(null); owned.dismiss(); } }
    catch (RuntimeException unavailable) { /* A disappearing owner cannot receive further dialog callbacks. */ }
    finally { if (lease != null) lease.release(); lease = null; }
  }
  void close() { cancel(request); activity = null; }
}
