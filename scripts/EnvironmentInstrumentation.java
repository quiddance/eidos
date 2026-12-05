package dev.eidos;
import android.app.Instrumentation;
import android.content.Context;
import android.content.ContextWrapper;
import android.content.res.Configuration;
import android.content.res.Resources;
import android.os.Bundle;
import android.view.View;
import android.view.ViewGroup;
import android.widget.TextView;
import java.lang.reflect.Field;
import java.util.concurrent.atomic.AtomicReference;

public final class EnvironmentInstrumentation extends Instrumentation {
  EidosViewHost host;
  OwnedContext context;
  int stage;
  static final class OwnedContext extends ContextWrapper {
    Resources resources;
    OwnedContext(Context base) { super(base); setNight(false); }
    void setNight(boolean dark) {
      Configuration config = new Configuration(getBaseContext().getResources().getConfiguration());
      config.uiMode = (config.uiMode & ~Configuration.UI_MODE_NIGHT_MASK)
          | (dark ? Configuration.UI_MODE_NIGHT_YES : Configuration.UI_MODE_NIGHT_NO);
      resources = getBaseContext().createConfigurationContext(config).getResources();
    }
    @Override public Resources getResources() { return resources; }
  }
  void step(Runnable work) {
    stage++; AtomicReference<Throwable> failure = new AtomicReference<>();
    runOnMainSync(() -> { try { work.run(); } catch (Throwable error) { failure.set(error); } });
    waitForIdleSync();
    if (failure.get() != null) throw new AssertionError("Stage " + stage, failure.get());
  }
  boolean contains(View view, String text) {
    if (view instanceof TextView && ((TextView)view).getText().toString().contains(text)) return true;
    if (view instanceof ViewGroup) for (int i=0; i<((ViewGroup)view).getChildCount(); i++)
      if (contains(((ViewGroup)view).getChildAt(i), text)) return true;
    return false;
  }
  void require(boolean value, String name) { if (!value) throw new AssertionError(name); }
  void applying(boolean value) {
    try { Field field = EidosViewHost.class.getDeclaredField("applying"); field.setAccessible(true); field.setBoolean(host, value); }
    catch (Exception error) { throw new AssertionError(error); }
  }
  @Override public void onCreate(Bundle arguments) { super.onCreate(arguments); start(); }
  @Override public void onStart() {
    Bundle result = new Bundle();
    try {
      step(() -> { context = new OwnedContext(getTargetContext()); host = new EidosViewHost(context, new EidosNativeRegistry()); });
      step(() -> require(contains(host.root(), "Color preference: Light"), "initial real Rust light snapshot"));
      step(() -> {
        NativeEnvironment probe = new NativeEnvironment(host);
        int[] value = probe.snapshot();
        require(value[0] == 1 && value[1] == 1 && value[2] >= 0 && value[2] <= 2, "native policy snapshot");
        if (android.os.Build.VERSION.SDK_INT >= 33)
          require(value[2] == (android.animation.ValueAnimator.areAnimatorsEnabled() ? 1 : 2), "actual native animator policy");
        probe.close();
        applying(true); context.setNight(true);
        host.root().dispatchConfigurationChanged(context.getResources().getConfiguration());
      });
      step(() -> require(contains(host.root(), "Color preference: Light"), "held borrowed batch"));
      step(() -> { applying(false); host.resize(); });
      step(() -> require(contains(host.root(), "Color preference: Dark"), "configuration real Rust dark update"));
      step(() -> {
        context.setNight(false);
        for (int i=0; i<20; i++) host.root().dispatchConfigurationChanged(context.getResources().getConfiguration());
        host.lifecycle(1);
      });
      step(() -> require(contains(host.root(), "Color preference: Light"), "coalesced configuration and resume"));
      step(() -> {
        context.setNight(true);
        host.root().dispatchConfigurationChanged(context.getResources().getConfiguration());
        require(host.close() == null, "host close");
        host.root().dispatchConfigurationChanged(context.getResources().getConfiguration());
      });
      result.putString("stream", "Eidos environment PASS: native policy, owned configuration, batch safety, resume and close\n");
      finish(-1, result);
    } catch (Throwable error) {
      result.putString("stream", "Eidos environment FAIL stage " + stage + "\n" + android.util.Log.getStackTraceString(error));
      runOnMainSync(() -> { if (host != null) host.close(); });
      finish(0, result);
    }
  }
}
