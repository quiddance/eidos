package dev.eidos;
import android.content.Context;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.ScrollView;

final class NativeVirtualList extends ScrollView {
  interface Changed {
    void send(double offset, float width, float height);
  }
  final EidosViewHost.NativeContainer rows;
  Changed changed;
  double extent, offset;
  boolean applying;
  private boolean mouseDispatch, touchDispatch;
  NativeVirtualList(Context context) {
    super(context);
    rows = new EidosViewHost.NativeContainer(context, true);
    addView(rows, new ScrollView.LayoutParams(0, 0));
    setFillViewport(false);
  }
  @Override
  public boolean dispatchTouchEvent(MotionEvent event) {
    boolean previous = mouseDispatch;
    mouseDispatch = event.isFromSource(InputDevice.SOURCE_MOUSE) &&
                    event.isButtonPressed(MotionEvent.BUTTON_PRIMARY);
    try {
      return super.dispatchTouchEvent(event);
    } finally {
      mouseDispatch = previous;
    }
  }
  @Override
  public boolean onTouchEvent(MotionEvent event) {
    boolean previous = touchDispatch;
    touchDispatch = true;
    try {
      return super.onTouchEvent(event);
    } finally {
      touchDispatch = previous;
    }
  }
  @Override
  public void onNestedScroll(View target, int dxConsumed, int dyConsumed,
                             int dxUnconsumed, int dyUnconsumed) {
    boolean previous = touchDispatch;
    touchDispatch = true;
    try {
      super.onNestedScroll(target, dxConsumed, dyConsumed, dxUnconsumed,
                           dyUnconsumed);
    } finally {
      touchDispatch = previous;
    }
  }
  @Override
  public void requestChildFocus(View child, View focused) {
    boolean previous = touchDispatch;
    touchDispatch = true;
    try {
      super.requestChildFocus(child, focused);
    } finally {
      touchDispatch = previous;
    }
  }
  @Override
  public boolean requestChildRectangleOnScreen(View child,
                                               android.graphics.Rect rectangle,
                                               boolean immediate) {
    boolean previous = touchDispatch;
    touchDispatch = true;
    try {
      return super.requestChildRectangleOnScreen(child, rectangle, immediate);
    } finally {
      touchDispatch = previous;
    }
  }
  @Override
  protected void onScrollChanged(int x, int y, int oldX, int oldY) {
    super.onScrollChanged(x, y, oldX, oldY);
    if (applying || changed == null)
      return;
    float density = getResources().getDisplayMetrics().density;
    double logicalRange = Math.max(0, extent - getHeight() / density);
    // View handles a mouse scrollbar drag before calling onTouchEvent. Using
    // that dispatch boundary preserves Android's exact native thumb hit test.
    if (mouseDispatch && !touchDispatch) {
      int physicalRange = Math.max(0, rows.getHeight() - getHeight());
      offset =
          physicalRange > 0
              ? Math.min(Math.max(0, (double)y / physicalRange * logicalRange),
                         logicalRange)
              : 0;
    } else {
      offset =
          Math.min(Math.max(0, offset + (y - oldY) / density), logicalRange);
    }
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
      if (params.width != getWidth() || params.height != height) {
        params.width = getWidth();
        params.height = height;
        rows.setLayoutParams(params);
      }
      // ScrollView clamps against actual document bounds. Offset-only updates
      // must not remeasure every newly mounted row before its final frame
      // arrives.
      if (rows.getWidth() != getWidth() || rows.getHeight() != height) {
        rows.measure(
            View.MeasureSpec.makeMeasureSpec(getWidth(),
                                             View.MeasureSpec.EXACTLY),
            View.MeasureSpec.makeMeasureSpec(height, View.MeasureSpec.EXACTLY));
        rows.layout(0, 0, getWidth(), height);
      }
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
          row.offsetTopAndBottom(shift);
        }
    } finally {
      applying = false;
    }
  }
}
