package dev.eidos;
import android.content.Context;
import android.view.View;
import android.widget.SeekBar;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

public final class RangeControl implements EidosNativeRegistry.Component {
  private final SeekBar view;
  private final EidosNativeRegistry.Emit emit;
  private RangeControl(Context context, String label, byte[] properties,
                       EidosNativeRegistry.Emit emit) {
    this.emit = emit;
    view = new SeekBar(context);
    view.setContentDescription(label);

    update(properties);
    view.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
      public void onStartTrackingTouch(SeekBar bar) {}
      public void onStopTrackingTouch(SeekBar bar) {}
      public void onProgressChanged(SeekBar bar, int progress,
                                    boolean fromUser) {
        if (fromUser)
          emit.send(ByteBuffer.allocate(8)
                        .order(ByteOrder.LITTLE_ENDIAN)
                        .putDouble(progress)
                        .array());
      }
    });
  }
  public View view() { return view; }
  public void update(byte[] properties) {
    if (properties.length != 24)
      throw new IllegalArgumentException(
          "Range properties require three doubles");
    ByteBuffer values =
        ByteBuffer.wrap(properties).order(ByteOrder.LITTLE_ENDIAN);
    double min = values.getDouble(), max = values.getDouble(),
           value = values.getDouble();
    if (!Double.isFinite(min) || !Double.isFinite(max) ||
        !Double.isFinite(value) || min >= max || value < min || value > max)
      throw new IllegalArgumentException("Invalid range properties");
    if (min != Math.rint(min) || max != Math.rint(max) || min < 0 ||
        max > Integer.MAX_VALUE)
      throw new IllegalArgumentException(
          "Android native range requires nonnegative integer bounds");
    view.setMin((int)min);
    view.setMax((int)max);
    view.setProgress((int)Math.round(value));
  }
  public float[] measure(float width, float height) {
    float density = view.getResources().getDisplayMetrics().density;
    view.measure(
        View.MeasureSpec.makeMeasureSpec(
            Math.round((width < 0 ? 240 : width) * density),
            View.MeasureSpec.AT_MOST),
        View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED));
    return new float[] {width < 0 ? 240 : Math.min(240, width),
                        Math.max(32, view.getMeasuredHeight() / density)};
  }
  public void dispose() { view.setOnSeekBarChangeListener(null); }
  public static void register(EidosNativeRegistry registry) {
    registry.register("dev.eidos.example.range", 1,
                      (context, label, props, emit, invalidate)
                          -> new RangeControl(context, label, props, emit));
  }
}
