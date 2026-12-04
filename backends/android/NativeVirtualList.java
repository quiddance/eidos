package dev.eidos;
import android.content.Context;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.ScrollView;

final class NativeVirtualList extends ScrollView {
  interface Changed {
    void send(double offset, float width, float height);
  }
  final EidosHost.NativeContainer rows;
  Changed changed;
  double extent, offset;
  boolean applying;
  NativeVirtualList(Context context) {
    super(context);
    rows = new EidosHost.NativeContainer(context);
    addView(rows, new ScrollView.LayoutParams(0, 0));
    setFillViewport(false);
  }
  @Override
  protected void onScrollChanged(int x, int y, int oldX, int oldY) {
    super.onScrollChanged(x, y, oldX, oldY);
    if (applying || changed == null)
      return;
    float density = getResources().getDisplayMetrics().density;
    offset = Math.min(Math.max(0, offset + (y - oldY) / density),
                      Math.max(0, extent - getHeight() / density));
    changed.send(offset, getWidth() / density, getHeight() / density);
  }
  void metrics(double extent, double offset) {
    applying = true;
    try {
      this.extent = extent;
      this.offset = offset;
      float density = getResources().getDisplayMetrics().density;
      int old = getScrollY();
      int height =
          Math.max(getHeight(),
                   Math.round((float)Math.min(extent, 1_000_000) * density));
      FrameLayout.LayoutParams params =
          (FrameLayout.LayoutParams)rows.getLayoutParams();
      params.width = getWidth();
      params.height = height;
      rows.setLayoutParams(params);
      // ScrollView clamps against actual child geometry, which must precede
      // scrollTo.
      rows.measure(
          View.MeasureSpec.makeMeasureSpec(getWidth(),
                                           View.MeasureSpec.EXACTLY),
          View.MeasureSpec.makeMeasureSpec(height, View.MeasureSpec.EXACTLY));
      rows.layout(0, 0, getWidth(), height);
      double range = Math.max(0, extent - getHeight() / density);
      int physical = range > 0
                         ? (int)Math.round(offset / range *
                                           Math.max(0, height - getHeight()))
                         : 0;
      scrollTo(0, physical);
      int shift = getScrollY() - old;
      if (shift != 0)
        for (int i = 0; i < rows.getChildCount(); i++) {
          View row = rows.getChildAt(i);
          FrameLayout.LayoutParams p =
              (FrameLayout.LayoutParams)row.getLayoutParams();
          p.topMargin += shift;
          row.setLayoutParams(p);
        }
    } finally {
      applying = false;
    }
  }
}
