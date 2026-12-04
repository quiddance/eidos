package dev.eidos;
import android.app.Activity;
import android.os.Bundle;
import android.os.Handler;
import android.widget.FrameLayout;
public final class ClosingFixture extends Activity {
  static { System.loadLibrary("eidos_app"); }
  private static native long cleanupCount();
  private static native long cancelledCount();
  @Override
  public void onCreate(Bundle state) {
    super.onCreate(state);
    FrameLayout parent = new FrameLayout(this);
    setContentView(parent);
    EidosViewHost host = new EidosViewHost(this, new EidosNativeRegistry());
    parent.addView(host.root());
    String error = host.close();
    if (error == null || !error.contains("application callback panicked") ||
        cleanupCount() != 1 || parent.getChildCount() != 0 ||
        host.close() != null)
      throw new AssertionError("Closing failure did not clean host");
    new Handler(getMainLooper()).postDelayed(() -> {
      if (cancelledCount() != 1)
        throw new AssertionError("Worker not cancelled");
      try (java.io.FileOutputStream output =
               new java.io.FileOutputStream(new java.io.File(
                   getExternalFilesDir(null), "closing-check.txt"))) {
        output.write(
            "PASS: closing failure cleaned native host and cancelled worker"
                .getBytes(java.nio.charset.StandardCharsets.UTF_8));
      } catch (java.io.IOException failure) {
        throw new RuntimeException(failure);
      }
      finish();
    }, 300);
  }
}
