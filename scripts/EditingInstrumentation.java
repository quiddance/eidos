package dev.eidos;

import android.app.*;
import android.content.Intent;
import android.os.Bundle;
import android.text.Editable;
import android.text.style.StyleSpan;
import android.view.*;
import android.view.inputmethod.*;
import android.widget.*;
import java.nio.*;
import java.util.concurrent.atomic.AtomicReference;
import java.util.function.BooleanSupplier;

/** Owned native controls through the actual generated Rust labs; no physical IME claim. */
public final class EditingInstrumentation extends Instrumentation {
  Activity activity; EidosViewHost host; String stage="startup"; final StringBuilder diagnostics=new StringBuilder();
  static void require(boolean value,String message){if(!value)throw new AssertionError(message);}
  void step(String name,Runnable action){stage=name;AtomicReference<Throwable> failure=new AtomicReference<>();runOnMainSync(()->{try{action.run();}catch(Throwable error){failure.set(error);}});waitForIdleSync();if(failure.get()!=null)throw new AssertionError(name,failure.get());}
  void await(String name,BooleanSupplier condition)throws Exception{long end=android.os.SystemClock.uptimeMillis()+3000;boolean[] done={false};while(!done[0]&&android.os.SystemClock.uptimeMillis()<end){step(name,()->done[0]=condition.getAsBoolean());if(!done[0])Thread.sleep(20);}require(done[0],name);}
  View find(View view,String label){if(label.contentEquals(view.getContentDescription()==null?"":view.getContentDescription())||view instanceof TextView&&label.contentEquals(((TextView)view).getText()))return view;if(view instanceof ViewGroup)for(int i=0;i<((ViewGroup)view).getChildCount();i++){View found=find(((ViewGroup)view).getChildAt(i),label);if(found!=null)return found;}return null;}
  <T> T first(View view,Class<T> type){if(type.isInstance(view))return type.cast(view);if(view instanceof ViewGroup)for(int i=0;i<((ViewGroup)view).getChildCount();i++){T found=first(((ViewGroup)view).getChildAt(i),type);if(found!=null)return found;}return null;}
  <T extends View> T labeled(View view,Class<T> type,String label){if(type.isInstance(view)&&label.contentEquals(view.getContentDescription()==null?"":view.getContentDescription()))return type.cast(view);if(view instanceof ViewGroup)for(int i=0;i<((ViewGroup)view).getChildCount();i++){T found=labeled(((ViewGroup)view).getChildAt(i),type,label);if(found!=null)return found;}return null;}
  void click(String label){View view=find(host.root(),label);require(view!=null&&view.performClick(),"Missing/click refused: "+label);}
  boolean status(String text){return find(host.root(),text)!=null;}
  AlertDialog dialog(NativePickers picker){try{java.lang.reflect.Field field=NativePickers.class.getDeclaredField("dialog");field.setAccessible(true);return (AlertDialog)field.get(picker);}catch(Exception error){throw new AssertionError(error);}}
  void editorDiagnostics(NativeEditor editor,String phase){
    StringBuilder labels=new StringBuilder();collectEditorLabels(host.root(),labels);
    diagnostics.append("Owned editor "+phase+" native="+org.json.JSONObject.quote(editor.getText().toString())+" selection="+editor.getSelectionStart()+".."+editor.getSelectionEnd()+" composition="+BaseInputConnection.getComposingSpanStart(editor.getText())+".."+BaseInputConnection.getComposingSpanEnd(editor.getText())+" error="+editor.getError()+" Rust="+labels).append("\n");
  }
  void collectEditorLabels(View view,StringBuilder labels){if(view instanceof TextView){String text=((TextView)view).getText().toString();if(text.startsWith("Document text:")||text.startsWith("Selection:")||text.startsWith("Composition:"))labels.append(org.json.JSONObject.quote(text)).append("; ");}if(view instanceof ViewGroup)for(int i=0;i<((ViewGroup)view).getChildCount();i++)collectEditorLabels(((ViewGroup)view).getChildAt(i),labels);}
  void editor()throws Exception{
    NativeEditor editor=first(host.root(),NativeEditor.class);require(editor!=null,"Native editor missing");InputConnection[] connection={null};Editable[] identity={null};String[] prior={null,null,null};
    step("native InputConnection",()->{require(editor.requestFocus(),"Native focus refused");connection[0]=editor.onCreateInputConnection(new EditorInfo());require(connection[0]!=null,"No InputConnection");identity[0]=editor.getText();prior[0]=editor.getText().toString();connection[0].beginBatchEdit();connection[0].setSelection(0,editor.length());connection[0].commitText("A\r\nB\rC😀",1);connection[0].endBatchEdit();});
    await("LF paste reaches Rust",()->status("Document text: A\nB\nC😀"));
    step("native edit before Undo",()->{prior[1]=editor.getText().toString();connection[0].setSelection(editor.length(),editor.length());connection[0].beginBatchEdit();connection[0].commitText(" undo",1);connection[0].endBatchEdit();});
    await("native edit reaches Rust before Undo",()->status("Document text: A\nB\nC😀 undo"));
    step("InputConnection native Undo",()->{prior[2]=editor.getText().toString();editorDiagnostics(editor,"before Undo");require(connection[0].performContextMenuAction(android.R.id.undo),"Native Undo action refused");editorDiagnostics(editor,"immediately after Undo");});
    try{await("Undo restores exact prior native and Rust text",()->{String actual=editor.getText().toString();return !actual.equals(prior[2])&&(actual.equals(prior[0])||actual.equals(prior[1]))&&status("Document text: "+actual);});}finally{step("Undo final diagnostics",()->editorDiagnostics(editor,"after bounded delivery"));}
    step("native Redo",()->require(connection[0].performContextMenuAction(android.R.id.redo),"Native Redo refused"));
    await("Redo restores exact pre-Undo native and Rust text",()->editor.getText().toString().equals(prior[2])&&status("Document text: "+prior[2]));
    step("prepare composition text through InputConnection",()->{require(editor.getText()==identity[0],"Undo/Redo replaced Editable");connection[0].beginBatchEdit();connection[0].setSelection(0,editor.length());connection[0].commitText("A\nB\nC😀",1);connection[0].endBatchEdit();});
    await("composition baseline reaches Rust",()->status("Document text: A\nB\nC😀"));
    step("composition begins",()->{connection[0].setSelection(0,1);connection[0].setComposingText("xy",1);});
    await("composition native echo",()->BaseInputConnection.getComposingSpanStart(editor.getText())==0&&BaseInputConnection.getComposingSpanEnd(editor.getText())==2);
    step("echo preserves editable and composition",()->{require(editor.getText()==identity[0],"Editable was replaced");require(status("Composition: 0..2"),"Rust composition status missing");byte[] echo=editor.snapshot(0);editor.update(echo);require(BaseInputConnection.getComposingSpanEnd(editor.getText())==2,"Echo cleared composition");connection[0].finishComposingText();connection[0].setSelection(0,2);});
    step("native formatting via Rust",()->click("Bold"));
    await("native bold spans",()->editor.getText().getSpans(0,2,StyleSpan.class).length>0);
    step("oversize insertion rejected before divergence",()->{String before=editor.getText().toString();char[] chars=new char[NativeEditor.LIMIT+1];java.util.Arrays.fill(chars,'x');connection[0].commitText(new String(chars),1);require(before.equals(editor.getText().toString()),"Oversized insertion changed text");});
    android.text.method.MovementMethod[] movement={null};int[] inputType={0};
    step("read-only",()->{movement[0]=editor.getMovementMethod();inputType[0]=editor.getInputType();click("Toggle read only");});
    step("read-only rejects actual replacement",()->{String before=editor.getText().toString();require(editor.getText()==identity[0]&&editor.getMovementMethod()==movement[0],"Read-only replaced editor buffer/movement");connection[0].commitText("q",1);require(before.equals(editor.getText().toString()),"Old InputConnection changed read-only text");editor.getText().replace(0,1,"q");require(before.equals(editor.getText().toString()),"Read-only changed text");editor.setSelection(0,1);});
    await("read-only selection reaches Rust",()->status("Selection: 0..1"));
    step("restore editing",()->click("Toggle read only"));
    step("restored native editing identity",()->{require(editor.getText()==identity[0]&&editor.getMovementMethod()==movement[0]&&editor.getInputType()==inputType[0],"Read-only transition changed buffer/movement/input type");connection[0].setSelection(0,2);});
    await("selection still reaches Rust after read-only",()->status("Selection: 0..2"));
    step("Undo retained after read-only transition",()->require(connection[0].performContextMenuAction(android.R.id.undo),"Native Undo unavailable after read-only transition"));
    step("external replacement",()->click("Replace document"));
    step("external edit ends composition",()->require(BaseInputConnection.getComposingSpanStart(editor.getText())<0,"External replacement retained composition"));
  }
  void pickers()throws Exception{
    NativePickers date=(NativePickers)find(host.root(),"Date"),time=(NativePickers)find(host.root(),"Time"),color=(NativePickers)find(host.root(),"Color");require(date!=null&&time!=null&&color!=null,"Native picker controls missing");
    step("date presentation",()->date.performClick());await("date dialog visible",()->dialog(date)!=null&&dialog(date).isShowing());
    step("date actual acceptance",()->{DatePickerDialog nativeDialog=(DatePickerDialog)dialog(date);nativeDialog.getDatePicker().updateDate(2026,11,6);nativeDialog.getButton(AlertDialog.BUTTON_POSITIVE).performClick();});
    await("date Rust result",()->status("Date: 2026-12-06"));await("owner focus returned",()->activity.hasWindowFocus());
    step("time presentation",()->time.performClick());await("time dialog visible",()->dialog(time)!=null&&dialog(time).isShowing());
    step("time cancellation",()->{TimePicker nativeTime=first(dialog(time).getWindow().getDecorView(),TimePicker.class);require(nativeTime!=null,"Native TimePicker absent");nativeTime.setHour(12);dialog(time).getButton(AlertDialog.BUTTON_NEGATIVE).performClick();});
    await("time cancel unchanged",()->dialog(time)==null&&status("Time: 09:30"));await("owner focus returned",()->activity.hasWindowFocus());
    step("RGB native controls",()->color.performClick());await("RGB dialog visible",()->dialog(color)!=null&&dialog(color).isShowing());
    step("RGB acceptance",()->{SeekBar red=labeled(dialog(color).getWindow().getDecorView(),SeekBar.class,"Red");require(red!=null,"Red native channel absent");red.setProgress(255);dialog(color).getButton(AlertDialog.BUTTON_POSITIVE).performClick();});await("RGB Rust result",()->status("Color: #FF69D9"));
    await("owner focus returned",()->activity.hasWindowFocus());step("picker dispose while presented",()->{color.performClick();color.setEnabled(false);});await("disabled picker releases presentation",()->dialog(color)==null);
  }
  boolean touch(NativeSplitDivider divider,long down,int action,float rawX,float rawY){
    int[] location=new int[2];divider.getLocationOnScreen(location);
    MotionEvent event=MotionEvent.obtain(down,android.os.SystemClock.uptimeMillis(),action,rawX,rawY,0);
    event.setSource(android.view.InputDevice.SOURCE_TOUCHSCREEN);
    event.offsetLocation(-location[0],-location[1]);
    try{return divider.dispatchTouchEvent(event);}finally{event.recycle();}
  }
  double ratio(NativeSplitDivider divider){android.view.accessibility.AccessibilityNodeInfo node=divider.createAccessibilityNodeInfo();try{return node.getRangeInfo().getCurrent();}finally{node.recycle();}}
  void split()throws Exception{
    NativeSplitDivider divider=first(host.root(),NativeSplitDivider.class);NativeEditor editor=first(host.root(),NativeEditor.class);require(divider!=null&&editor!=null,"Native split contents missing");String text=editor.getText().toString();
    step("divider native key",()->{require(divider.isFocusableInTouchMode()&&divider.requestFocus()&&divider.hasFocus(),"Divider touch-mode focus refused");require(divider.onKeyDown(KeyEvent.KEYCODE_DPAD_RIGHT,new KeyEvent(KeyEvent.ACTION_DOWN,KeyEvent.KEYCODE_DPAD_RIGHT)),"Divider key not handled");});await("divider updates real Rust ratio",()->status("Split: 45 percent"));
    step("collapse retains editor",()->click("Collapse first"));step("restore retains editor",()->click("Restore panes"));step("mounted editor identity",()->require(first(host.root(),NativeEditor.class)==editor&&editor.getText().toString().equals(text),"Collapse recreated document"));
    step("divider semantic accessibility",()->{android.view.accessibility.AccessibilityNodeInfo node=divider.createAccessibilityNodeInfo();require(node.getRangeInfo()!=null&&node.getRangeInfo().getMax()==1,"Divider semantic range missing");node.recycle();Bundle value=new Bundle();value.putFloat(android.view.accessibility.AccessibilityNodeInfo.ACTION_ARGUMENT_PROGRESS_VALUE,.6f);require(divider.performAccessibilityAction(android.view.accessibility.AccessibilityNodeInfo.AccessibilityAction.ACTION_SET_PROGRESS.getId(),value),"AX adjustment refused");});await("AX reaches Rust",()->status("Split: 60 percent"));
    final float[] raw=new float[2];final double[] geometry=new double[3];final int[] left=new int[1];long down=android.os.SystemClock.uptimeMillis();
    step("divider native touch down",()->{int[] location=new int[2];divider.getLocationOnScreen(location);raw[0]=location[0]+divider.getWidth()/2f;raw[1]=location[1]+divider.getHeight()/2f;float density=divider.getResources().getDisplayMetrics().density;View parent=(View)divider.getParent();geometry[0]=parent.getWidth()/density-8-80-120;require(geometry[0]>40,"Insufficient split drag extent");geometry[1]=(divider.getLeft()/density-80)/geometry[0];geometry[2]=geometry[0]*.05*density;left[0]=divider.getLeft();require(touch(divider,down,MotionEvent.ACTION_DOWN,raw[0],raw[1]),"Divider down refused");});
    step("divider first native move",()->require(touch(divider,down,MotionEvent.ACTION_MOVE,raw[0]+(float)geometry[2],raw[1]),"First move refused"));
    await("first drag layout and Rust ratio",()->divider.getLeft()>left[0]&&Math.abs(ratio(divider)-(geometry[1]+.05))<.002&&status("Split: "+Math.round((geometry[1]+.05)*100)+" percent"));
    step("record intermediate layout",()->left[0]=divider.getLeft());
    step("divider second native move",()->require(touch(divider,down,MotionEvent.ACTION_MOVE,raw[0]+(float)(geometry[2]*2),raw[1]),"Second move refused"));
    await("second layout preserves raw drag origin",()->divider.getLeft()>left[0]&&Math.abs(ratio(divider)-(geometry[1]+.10))<.002&&status("Split: "+Math.round((geometry[1]+.10)*100)+" percent"));
    double[] canceled={0};step("native capture cancellation",()->{canceled[0]=ratio(divider);require(touch(divider,down,MotionEvent.ACTION_CANCEL,raw[0]+(float)(geometry[2]*2),raw[1]),"Cancel refused");require(!divider.isPressed(),"Cancel retained pressed capture");touch(divider,down,MotionEvent.ACTION_MOVE,raw[0]+(float)(geometry[2]*3),raw[1]);});
    step("cancel prevents subsequent edit",()->require(Math.abs(ratio(divider)-canceled[0])<.0001,"Post-cancel move changed split"));

  }
  @Override public void onCreate(Bundle arguments){super.onCreate(arguments);start();}
  @Override public void onStart(){Bundle result=new Bundle();try{activity=startActivitySync(new Intent().setClassName(getTargetContext().getPackageName(),"dev.eidos.EidosHost").addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));waitForIdleSync();host=((EidosHost)activity).getViewHost();await("attached active owner",()->activity.hasWindowFocus()&&host.root().isAttachedToWindow());String id=getTargetContext().getPackageName();if(id.endsWith("editorlab"))editor();else if(id.endsWith("pickerlab"))pickers();else if(id.endsWith("splitlab"))split();else throw new AssertionError("Unexpected lab "+id);result.putString("stream","Eidos editing PASS "+id+"\n"+diagnostics);finish(Activity.RESULT_OK,result);}catch(Throwable failure){result.putString("stream","Eidos editing FAIL "+stage+"\n"+diagnostics+android.util.Log.getStackTraceString(failure));finish(Activity.RESULT_CANCELED,result);}finally{if(activity!=null)runOnMainSync(()->activity.finish());}}
}
