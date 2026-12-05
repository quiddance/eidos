package dev.eidos;
import android.app.Activity;
import android.os.Bundle;

public final class EidosHost extends Activity {
  private EidosViewHost viewHost;
  private boolean retained;
  private long windowToken;
  public EidosViewHost getViewHost() { return viewHost; }
  @Override
  public void onCreate(Bundle state) {
    super.onCreate(state);
    Object previous=getLastNonConfigurationInstance();
    if(previous instanceof EidosViewHost){viewHost=(EidosViewHost)previous;viewHost.rebindActivity(this);}
    else {
    EidosNativeRegistry registry = new EidosNativeRegistry();
    ApplicationNative.register(registry);
    long application=0;
    String encoded=getIntent().getStringExtra(NativeWindows.EXTRA_TOKEN);
    if(encoded!=null && NativeWindows.PROCESS.equals(getIntent().getStringExtra(NativeWindows.EXTRA_PROCESS)))try{application=NativeWindows.claim(Long.parseUnsignedLong(encoded));}catch(NumberFormatException ignored){}
    if(encoded!=null && NativeWindows.PROCESS.equals(getIntent().getStringExtra(NativeWindows.EXTRA_PROCESS)) && application==0){finish();return;}
    // Tokens are process-local; a restored document after process death gets a fresh root.
    viewHost = new EidosViewHost(this, registry,application);
    }
    setContentView(viewHost.root());
    windowToken=NativeWindows.token(viewHost.application());
    viewHost.root().post(()->{if(!isDestroyed())NativeWindows.attached(this,viewHost);});
    if(!(previous instanceof EidosViewHost))viewHost.lifecycle(0);
  }
  @Override
  public void onStart() {
    super.onStart();
    if(viewHost!=null)viewHost.lifecycle(1);
  }
  @Override
  public void onResume() {
    super.onResume();
    if(viewHost!=null)viewHost.lifecycle(3);
  }
  @Override
  public void onPause() {
    if(viewHost!=null)viewHost.lifecycle(4);
    super.onPause();
  }
  @Override
  public void onStop() {
    if(viewHost!=null)viewHost.lifecycle(2);
    super.onStop();
  }
  @Override public Object onRetainNonConfigurationInstance(){if(viewHost==null)return null;retained=true;viewHost.detachActivity();return viewHost;}
  @Override
  public void onDestroy() {
    NativeWindows.detached(this,windowToken,!retained);
    if (viewHost != null && !retained) {
      String failure = viewHost.close();
      if (failure != null) android.util.Log.e("Eidos", failure);
    }
    super.onDestroy();
  }
}
