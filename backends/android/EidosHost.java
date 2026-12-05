package dev.eidos;
import android.app.Activity;
import android.os.Bundle;

public final class EidosHost extends Activity {
  private EidosViewHost viewHost;
  public EidosViewHost getViewHost() { return viewHost; }
  @Override
  public void onCreate(Bundle state) {
    super.onCreate(state);
    EidosNativeRegistry registry = new EidosNativeRegistry();
    ApplicationNative.register(registry);
    viewHost = new EidosViewHost(this, registry);
    setContentView(viewHost.root());
    viewHost.lifecycle(0);
  }
  @Override
  public void onStart() {
    super.onStart();
    viewHost.lifecycle(1);
  }
  @Override
  public void onResume() {
    super.onResume();
    viewHost.lifecycle(3);
  }
  @Override
  public void onPause() {
    viewHost.lifecycle(4);
    super.onPause();
  }
  @Override
  public void onStop() {
    viewHost.lifecycle(2);
    super.onStop();
  }
  @Override
  public void onDestroy() {
    if (viewHost != null) {
      String failure = viewHost.close();
      if (failure != null) android.util.Log.e("Eidos", failure);
    }
    super.onDestroy();
  }
}
