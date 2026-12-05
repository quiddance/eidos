package dev.eidos;

import android.content.Context;
import android.graphics.Rect;
import android.os.Bundle;
import android.view.*;
import android.view.accessibility.AccessibilityNodeInfo;
import java.nio.*;

final class NativeSplitDivider extends View implements EidosNativeRegistry.Component {
  private long revision;private int axis,collapsed;private double position,minFirst,minSecond;
  private EidosNativeRegistry.Emit emit;private int pointer=-1;private float start;private double origin,extent;
  private final android.graphics.Paint dividerPaint=new android.graphics.Paint();
  private TouchDelegate touchDelegate;private View touchParent;private boolean disposed;
  NativeSplitDivider(Context context,String label,byte[] bytes,EidosNativeRegistry.Emit emit){super(context);this.emit=emit;android.util.TypedValue color=new android.util.TypedValue();getContext().getTheme().resolveAttribute(android.R.attr.colorControlNormal,color,true);dividerPaint.setColor(color.data);setContentDescription(label);setFocusable(true);setFocusableInTouchMode(true);setClickable(true);setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_YES);update(bytes);}
  public void update(byte[] bytes){NativeControls.require(bytes.length==40);ByteBuffer data=ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);long next=data.getLong();int nextAxis=data.getInt(),nextCollapsed=data.getInt();double nextPosition=data.getDouble(),first=data.getDouble(),second=data.getDouble();NativeControls.require(next!=0&&nextAxis>=0&&nextAxis<=1&&nextCollapsed>=0&&nextCollapsed<=2&&Double.isFinite(nextPosition)&&nextPosition>=0&&nextPosition<=1&&Double.isFinite(first)&&first>=0&&Double.isFinite(second)&&second>=0);if(revision!=next)cancel();revision=next;axis=nextAxis;collapsed=nextCollapsed;position=nextPosition;minFirst=first;minSecond=second;setPointerIcon(PointerIcon.getSystemIcon(getContext(),axis==0?PointerIcon.TYPE_HORIZONTAL_DOUBLE_ARROW:PointerIcon.TYPE_VERTICAL_DOUBLE_ARROW));announceValue();}
  private void announceValue(){if(android.os.Build.VERSION.SDK_INT>=30)setStateDescription(Math.round(position*100)+"%");}
  private void change(double value){if(disposed||!isEnabled()||!Double.isFinite(value))return;value=Math.max(0,Math.min(1,value));if(value==position&&collapsed==0)return;position=value;collapsed=0;announceValue();EidosNativeRegistry.Emit callback=emit;if(callback!=null)callback.send(ByteBuffer.allocate(16).order(ByteOrder.LITTLE_ENDIAN).putLong(revision).putDouble(value).array());}
  private void cancel(){pointer=-1;setPressed(false);if(getParent()!=null)getParent().requestDisallowInterceptTouchEvent(false);}
  @Override public boolean onTouchEvent(MotionEvent event){if(disposed||!isEnabled())return false;int action=event.getActionMasked();if(action==MotionEvent.ACTION_DOWN){if(!(getParent() instanceof View))return false;View parent=(View)getParent();float density=getResources().getDisplayMetrics().density;extent=(axis==0?parent.getWidth():parent.getHeight())/density-8-minFirst-minSecond;if(extent<=0)return false;origin=(axis==0?getLeft():getTop())/density;start=axis==0?event.getRawX():event.getRawY();pointer=event.getPointerId(0);setPressed(true);requestFocus();getParent().requestDisallowInterceptTouchEvent(true);return true;}
    if(pointer<0)return false;if(action==MotionEvent.ACTION_CANCEL){cancel();return true;}int index=event.findPointerIndex(pointer);if(index<0){cancel();return true;}if(action==MotionEvent.ACTION_MOVE||action==MotionEvent.ACTION_UP){float current=axis==0?event.getRawX():event.getRawY();change((origin+(current-start)/getResources().getDisplayMetrics().density-minFirst)/extent);if(action==MotionEvent.ACTION_UP)cancel();return true;}if(action==MotionEvent.ACTION_POINTER_UP&&event.getPointerId(event.getActionIndex())==pointer)cancel();return true;}
  @Override public boolean onKeyDown(int key,KeyEvent event){if(isEnabled()){if(key==KeyEvent.KEYCODE_MOVE_HOME){change(0);return true;}if(key==KeyEvent.KEYCODE_MOVE_END){change(1);return true;}if(key==(axis==0?KeyEvent.KEYCODE_DPAD_LEFT:KeyEvent.KEYCODE_DPAD_UP)){change(position-0.05);return true;}if(key==(axis==0?KeyEvent.KEYCODE_DPAD_RIGHT:KeyEvent.KEYCODE_DPAD_DOWN)){change(position+0.05);return true;}}return super.onKeyDown(key,event);}
  @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info){super.onInitializeAccessibilityNodeInfo(info);info.setClassName("android.widget.SeekBar");info.setRangeInfo(AccessibilityNodeInfo.RangeInfo.obtain(AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_FLOAT,0,1,(float)position));info.setText(Math.round(position*100)+"%");if(isEnabled()){info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SET_PROGRESS);info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_FORWARD);info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_BACKWARD);}}
  @Override public boolean performAccessibilityAction(int action,Bundle args){if(isEnabled()){if(action==AccessibilityNodeInfo.ACTION_SCROLL_FORWARD){change(position+0.05);return true;}if(action==AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD){change(position-0.05);return true;}if(action==AccessibilityNodeInfo.AccessibilityAction.ACTION_SET_PROGRESS.getId()&&args!=null){float value=args.getFloat(AccessibilityNodeInfo.ACTION_ARGUMENT_PROGRESS_VALUE,Float.NaN);if(Float.isFinite(value)){change(value);return true;}}}return super.performAccessibilityAction(action,args);}
  @Override public void setEnabled(boolean enabled){if(!enabled)cancel();super.setEnabled(enabled);}
  @Override public void onWindowFocusChanged(boolean focused){super.onWindowFocusChanged(focused);if(!focused)cancel();}
  private void hitSlop(){if(disposed||!(getParent() instanceof View))return;View parent=(View)getParent();if(parent.getTouchDelegate()!=null&&parent.getTouchDelegate()!=touchDelegate)return;Rect bounds=new Rect();getHitRect(bounds);int extra=Math.round(8*getResources().getDisplayMetrics().density);if(axis==0)bounds.inset(-extra,0);else bounds.inset(0,-extra);touchDelegate=new TouchDelegate(bounds,this);touchParent=parent;parent.setTouchDelegate(touchDelegate);}
  @Override protected void onAttachedToWindow(){super.onAttachedToWindow();post(this::hitSlop);}
  @Override protected void onLayout(boolean changed,int left,int top,int right,int bottom){super.onLayout(changed,left,top,right,bottom);hitSlop();}
  @Override protected void onDetachedFromWindow(){cancel();removeHitSlop();super.onDetachedFromWindow();}
  private void removeHitSlop(){if(touchParent!=null&&touchParent.getTouchDelegate()==touchDelegate)touchParent.setTouchDelegate(null);touchParent=null;touchDelegate=null;}
  @Override protected void onDraw(android.graphics.Canvas canvas){super.onDraw(canvas);float thickness=getResources().getDisplayMetrics().density;if(axis==0)canvas.drawRect((getWidth()-thickness)/2,0,(getWidth()+thickness)/2,getHeight(),dividerPaint);else canvas.drawRect(0,(getHeight()-thickness)/2,getWidth(),(getHeight()+thickness)/2,dividerPaint);}
  public View view(){return this;}
  public float[] measure(float width,float height){return new float[]{axis==0?8:Math.max(24,width),axis==0?Math.max(24,height):8};}
  public void dispose(){disposed=true;cancel();removeHitSlop();emit=null;}
  public EidosNativeRegistry.KeyboardState keyboardState(){return EidosNativeRegistry.KeyboardState.NAVIGATION;}
}
