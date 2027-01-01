package dev.eidos;

import android.animation.ValueAnimator;
import android.content.ComponentCallbacks;
import android.content.BroadcastReceiver;
import android.content.Intent;
import android.content.IntentFilter;
import android.os.Build;
import android.os.PowerManager;
import android.content.Context;
import android.content.res.Configuration;
import android.database.ContentObserver;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import java.lang.ref.WeakReference;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.Arrays;

final class NativeEnvironment implements ComponentCallbacks {
  private final WeakReference<EidosViewHost> host;
  private Context context;
  private final Handler handler = new Handler(Looper.getMainLooper());
  private boolean dirty, queued, observing;
  private int[] last;
  private Api33 scaleListener;
  private Api34 contrast;
  private static final class Api34 implements android.app.UiModeManager.ContrastChangeListener {
    final android.app.UiModeManager manager;
    final WeakReference<EidosViewHost> host;
    boolean increased;
    Api34(Context context, WeakReference<EidosViewHost> host) {
      this.host = host;
      manager = context.getSystemService(android.app.UiModeManager.class);
      if (manager != null) {
        manager.addContrastChangeListener(context.getMainExecutor(), this);
        increased = manager.getContrast() > 0;
      }
    }
    @Override public void onContrastChanged(float value) {
      if (increased == (value > 0)) return;
      increased = value > 0;
      EidosViewHost owner = host.get();
      if (owner != null) owner.refreshSemanticColors();
    }
    void close() { if (manager != null) manager.removeContrastChangeListener(this); }
  }
  boolean increasedContrast() {
    if (Build.VERSION.SDK_INT < 34 || context == null) return false;
    if (contrast == null) contrast = new Api34(context, host);
    return contrast.increased;
  }
  private final BroadcastReceiver power = new BroadcastReceiver() {
    @Override public void onReceive(Context context, Intent intent) { refresh(); }
  };
  private static final class Api33 implements ValueAnimator.DurationScaleChangeListener {
    private final WeakReference<NativeEnvironment> owner;
    Api33(NativeEnvironment value) { owner = new WeakReference<>(value); }
    @Override public void onChanged(float scale) {
      NativeEnvironment value = owner.get();
      if (value != null) value.refresh();
    }
  }
  private final Runnable delivery = () -> { queued = false; deliver(); };
  private final ContentObserver motion = new ContentObserver(handler) {
    @Override public void onChange(boolean selfChange) { refresh(); }
  };
  NativeEnvironment(EidosViewHost host) {
    this.host = new WeakReference<>(host);
    context = host.systemContext();
    context.registerComponentCallbacks(this);
    if (Build.VERSION.SDK_INT >= 33) {
      scaleListener = new Api33(this);
      ValueAnimator.registerDurationScaleChangeListener(scaleListener);
    } else {
      context.registerReceiver(power, new IntentFilter(PowerManager.ACTION_POWER_SAVE_MODE_CHANGED));
    }
    if (Build.VERSION.SDK_INT < 33) try {
      context.getContentResolver().registerContentObserver(
          Settings.Global.getUriFor(Settings.Global.ANIMATOR_DURATION_SCALE), false, motion);
      observing = true;
    } catch (SecurityException unavailable) {
      // Resume/configuration refresh still samples the public animator policy.
    }
  }
  int[] snapshot() {
    if (context == null) return new int[] {1, 0, 0};
    int mode = context.getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK;
    int color = mode == Configuration.UI_MODE_NIGHT_YES ? 2 : mode == Configuration.UI_MODE_NIGHT_NO ? 1 : 0;
    int reduced;
    if (Build.VERSION.SDK_INT >= 33) {
      reduced = ValueAnimator.areAnimatorsEnabled() ? 1 : 2;
    } else {
      PowerManager manager = (PowerManager) context.getSystemService(Context.POWER_SERVICE);
      if (manager != null && manager.isPowerSaveMode()) reduced = 2;
      else {
        try {
          float scale = Settings.Global.getFloat(context.getContentResolver(), Settings.Global.ANIMATOR_DURATION_SCALE);
          reduced = Float.isFinite(scale) && scale >= 0 ? (scale == 0 ? 2 : 1) : 0;
        } catch (Settings.SettingNotFoundException | SecurityException unavailable) { reduced = 0; }
      }
    }
    return new int[] {1, color, reduced};
  }
  void initial() { dirty = true; deliver(); }
  void refresh() { if (context != null) { dirty = true; resume(); } }
  void resume() {
    EidosViewHost owner = host.get();
    if (!dirty || queued || owner == null || !owner.servicesReady()) return;
    queued = true;
    handler.post(delivery);
  }
  private void deliver() {
    EidosViewHost owner = host.get();
    if (!dirty || context == null || owner == null || !owner.servicesReady()) return;
    dirty = false;
    int[] value = snapshot();
    if (Arrays.equals(value, last)) return;
    last = value;
    ByteBuffer bytes = ByteBuffer.allocate(12).order(ByteOrder.LITTLE_ENDIAN);
    for (int word : value) bytes.putInt(word);
    owner.environmentChanged(bytes.array());
  }
  @Override public void onConfigurationChanged(Configuration configuration) { refresh(); }
  @Override public void onLowMemory() {}
  void close() {
    Context previous = context;
    context = null; dirty = false;
    handler.removeCallbacksAndMessages(null);
    if (previous != null) {
      previous.unregisterComponentCallbacks(this);
      if (contrast != null) { contrast.close(); contrast = null; }
      if (Build.VERSION.SDK_INT >= 33) {
        if (scaleListener != null) ValueAnimator.unregisterDurationScaleChangeListener(scaleListener);
        scaleListener = null;
      } else previous.unregisterReceiver(power);
      if (observing) previous.getContentResolver().unregisterContentObserver(motion);
    }
    host.clear();
  }
}
