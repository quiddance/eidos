package dev.eidos;
import android.app.Activity;
import android.content.res.Configuration;
import android.graphics.Color;
import android.graphics.Insets;
import android.os.Build;
import android.os.Bundle;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.widget.FrameLayout;

public final class EidosHost extends Activity {
  private EidosViewHost viewHost;
  private boolean retained;
  private long windowToken;
  public EidosViewHost getViewHost() { return viewHost; }
  @Override
  public void onCreate(Bundle state) {
    // The window background is visible behind transparent system bars.
    boolean dark = (getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK)
        == Configuration.UI_MODE_NIGHT_YES;
    if (dark) setTheme(android.R.style.Theme_Material_NoActionBar);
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
    installContent();
    viewHost.updateWindow();
    windowToken=NativeWindows.token(viewHost.application());
    viewHost.root().post(()->{if(!isDestroyed())NativeWindows.attached(this,viewHost);});
    if(!(previous instanceof EidosViewHost))viewHost.lifecycle(0);
  }

  private void installContent() {
    if (Build.VERSION.SDK_INT >= 30) {
      // Size the host itself so Taffy and input coordinates use the same viewport.
      FrameLayout content = new FrameLayout(this);
      getWindow().setDecorFitsSystemWindows(false);
      if (Build.VERSION.SDK_INT < 35) {
        getWindow().setStatusBarColor(Color.TRANSPARENT);
        getWindow().setNavigationBarColor(Color.TRANSPARENT);
      }
      content.setOnApplyWindowInsetsListener((view, insets) -> {
        Insets padding = insets.getInsets(WindowInsets.Type.systemBars()
            | WindowInsets.Type.displayCutout() | WindowInsets.Type.ime());
        view.setPadding(padding.left, padding.top, padding.right, padding.bottom);
        return insets;
      });
      content.addView(viewHost.root(), FrameLayout.LayoutParams.MATCH_PARENT,
          FrameLayout.LayoutParams.MATCH_PARENT);
      setContentView(content);
    } else {
      getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE);
      setContentView(viewHost.root());
    }
  }

  void updateWindow(boolean dark, int background) {
    getWindow().setBackgroundDrawable(new android.graphics.drawable.ColorDrawable(background));
    if (Build.VERSION.SDK_INT >= 30) {
      int lightBars = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS
          | WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;
      getWindow().getInsetsController().setSystemBarsAppearance(dark ? 0 : lightBars, lightBars);
    } else {
      getWindow().setStatusBarColor(background);
      getWindow().setNavigationBarColor(background);
      android.view.View decor = getWindow().getDecorView();
      int light = android.view.View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR
          | android.view.View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR;
      decor.setSystemUiVisibility((decor.getSystemUiVisibility() & ~light) | (dark ? 0 : light));
    }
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
  @Override public void onBackPressed() {
    if (viewHost == null || !viewHost.navigationBack()) super.onBackPressed();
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
