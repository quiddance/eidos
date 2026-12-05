package dev.eidos;

import android.content.Context;
import android.graphics.Typeface;
import android.os.Handler;
import android.os.Looper;
import android.text.*;
import android.text.style.*;
import android.view.View;
import android.view.inputmethod.BaseInputConnection;
import android.widget.EditText;
import java.nio.*;
import java.nio.charset.*;
import java.util.*;

final class NativeEditor extends EditText implements EidosNativeRegistry.Component {
  static final int LIMIT=1024*1024,MAX_RUNS=4096;
  static final class Run {
    final int start,end,flags,color;
    Run(int start,int end,int flags,int color){this.start=start;this.end=end;this.flags=flags;this.color=color;}
  }
  static final class State {
    long revision,serial;boolean readOnly;String text;int start,end,compositionStart,compositionEnd;List<Run> runs;
    State(byte[] bytes){
      require(bytes.length>=44&&bytes.length<=LIMIT);ByteBuffer in=ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
      revision=in.getLong();serial=in.getLong();int flags=in.getInt();require(revision!=0&&serial==0&&(flags&~1)==0);readOnly=flags!=0;
      start=in.getInt();end=in.getInt();compositionStart=in.getInt();compositionEnd=in.getInt();int size=in.getInt(),count=in.getInt();require(size>=0&&count>=0&&count<=MAX_RUNS&&44L+size+16L*count==bytes.length);
      byte[] encoded=new byte[size];in.get(encoded);try{text=StandardCharsets.UTF_8.newDecoder().onMalformedInput(CodingErrorAction.REPORT).onUnmappableCharacter(CodingErrorAction.REPORT).decode(ByteBuffer.wrap(encoded)).toString();}catch(CharacterCodingException error){throw new IllegalArgumentException("Invalid editor UTF-8",error);}require(text.indexOf(0)<0&&text.indexOf('\r')<0);range(text,start,end,true);require(compositionStart==-1&&compositionEnd==-1||compositionStart>=0&&compositionEnd>=compositionStart);if(compositionStart>=0)range(text,compositionStart,compositionEnd,true);
      runs=new ArrayList<>();int previous=0;for(int i=0;i<count;i++){int a=in.getInt(),b=in.getInt(),f=in.getInt(),c=in.getInt();range(text,a,b,false);require(a>=previous&&(f&~31)==0&&((f&16)!=0||c==0));runs.add(new Run(a,b,f,c));previous=b;}
    }
  }
  static void require(boolean value){if(!value)throw new IllegalArgumentException("Invalid native editor state");}
  static boolean boundary(CharSequence text,int offset){return offset>=0&&offset<=text.length()&&(offset==0||offset==text.length()||!Character.isHighSurrogate(text.charAt(offset-1))||!Character.isLowSurrogate(text.charAt(offset)));}
  static void range(CharSequence text,int start,int end,boolean empty){require(start>=0&&end>=start&&(empty||end>start)&&boundary(text,start)&&boundary(text,end));}
  static int utf8Size(CharSequence text){int size=0;for(int i=0;i<text.length();i++){char c=text.charAt(i);if(c==0)return -1;if(Character.isHighSurrogate(c)){if(i+1>=text.length()||!Character.isLowSurrogate(text.charAt(++i)))return -1;size+=4;}else if(Character.isLowSurrogate(c))return -1;else size+=c<128?1:c<2048?2:3;if(size>LIMIT)return -1;}return size;}
  static List<Run> runs(Spanned text){
    TreeMap<Integer,List<int[]>> edges=new TreeMap<>();Object[] spans=text.getSpans(0,text.length(),Object.class);
    for(int index=0;index<spans.length;index++){Object span=spans[index];if(!supported(span)||(text.getSpanFlags(span)&Spanned.SPAN_COMPOSING)!=0)continue;int a=text.getSpanStart(span),b=text.getSpanEnd(span);if(a>=b)continue;range(text,a,b,false);int flags=0,color=0;if(span instanceof StyleSpan)flags=((StyleSpan)span).getStyle()&3;else if(span instanceof UnderlineSpan)flags=4;else if(span instanceof StrikethroughSpan)flags=8;else{flags=16;int argb=((ForegroundColorSpan)span).getForegroundColor();color=(argb<<8)|(argb>>>24);}edges.computeIfAbsent(a,key->new ArrayList<>()).add(new int[]{1,flags,color,index});edges.computeIfAbsent(b,key->new ArrayList<>()).add(new int[]{-1,flags,color,index});}
    ArrayList<Run> result=new ArrayList<>();int[] counts=new int[4];TreeMap<Integer,Integer> colors=new TreeMap<>();int previous=0;
    for(Map.Entry<Integer,List<int[]>> edge:edges.entrySet()){int point=edge.getKey(),flags=0,color=0;for(int bit=0;bit<4;bit++)if(counts[bit]>0)flags|=1<<bit;if(!colors.isEmpty()){flags|=16;color=colors.lastEntry().getValue();}
      if(previous<point&&flags!=0){if(!result.isEmpty()){Run last=result.get(result.size()-1);if(last.end==previous&&last.flags==flags&&last.color==color)result.set(result.size()-1,new Run(last.start,point,flags,color));else result.add(new Run(previous,point,flags,color));}else result.add(new Run(previous,point,flags,color));if(result.size()>MAX_RUNS)throw new IllegalArgumentException("Too many editor runs");}
      for(int[] change:edge.getValue()){for(int bit=0;bit<4;bit++)if((change[1]&(1<<bit))!=0)counts[bit]+=change[0];if((change[1]&16)!=0){if(change[0]>0)colors.put(change[3],change[2]);else colors.remove(change[3]);}}
      previous=point;
    }return result;
  }
  static boolean supported(Object span){return span instanceof StyleSpan||span instanceof UnderlineSpan||span instanceof StrikethroughSpan||span instanceof ForegroundColorSpan;}
  private EidosNativeRegistry.Emit emit;private Runnable invalidate;
  private final Handler handler=new Handler(Looper.getMainLooper());
  private boolean applying,disposed,scheduled,readOnly;
  private long revision,serial;private byte[] last;private int nativeBatch;
  private android.text.method.KeyListener nativeKeys;
  private int nativeInputType;
  private List<Run> applicationRuns=Collections.emptyList();
  private final Watch watcher=new Watch();
  private final class Watch implements TextWatcher,SpanWatcher,NoCopySpan {
    public void beforeTextChanged(CharSequence text,int start,int count,int after){}
    public void onTextChanged(CharSequence text,int start,int before,int count){changed();}
    public void afterTextChanged(Editable text){observe(text);changed();}
    public void onSpanAdded(Spannable text,Object what,int start,int end){if(what!=this)changed();}
    public void onSpanRemoved(Spannable text,Object what,int start,int end){if(what!=this)changed();}
    public void onSpanChanged(Spannable text,Object what,int oldStart,int oldEnd,int newStart,int newEnd){if(what!=this)changed();}
  }
  NativeEditor(Context context,String label,byte[] properties,EidosNativeRegistry.Emit emit,Runnable invalidate){
    super(context);this.emit=emit;this.invalidate=invalidate;setHint(label);setContentDescription(label);setSingleLine(false);setMinLines(4);setGravity(android.view.Gravity.TOP|android.view.Gravity.START);nativeKeys=getKeyListener();nativeInputType=getInputType();
    setFilters(new InputFilter[]{(source,start,end,dest,dstart,dend)->{
      if(applying)return null;if(readOnly)return new SpannedString(dest.subSequence(dstart,dend));
      if(end-start>LIMIT||dest.length()-(dend-dstart)+(end-start)>LIMIT)return new SpannedString(dest.subSequence(dstart,dend));
      CharSequence insertion=source.subSequence(start,end);SpannableStringBuilder normalized=null;
      for(int i=0;i<insertion.length();i++)if(insertion.charAt(i)=='\r'){normalized=new SpannableStringBuilder(insertion);break;}
      if(normalized!=null){for(int i=normalized.length()-1;i>=0;i--)if(normalized.charAt(i)=='\r'){if(i+1<normalized.length()&&normalized.charAt(i+1)=='\n')normalized.delete(i,i+1);else normalized.replace(i,i+1,"\n");}insertion=normalized;}
      SpannableStringBuilder proposed=new SpannableStringBuilder(dest);proposed.replace(dstart,dend,insertion);
      try{int size=utf8Size(proposed);if(size<0||44L+size+16L*runs(proposed).size()>LIMIT)return new SpannedString(dest.subSequence(dstart,dend));}catch(IllegalArgumentException invalid){return new SpannedString(dest.subSequence(dstart,dend));}return normalized;
    }});
    addTextChangedListener(watcher);update(properties);observe(getText());
  }
  private void observe(Editable text){if(text.getSpanStart(watcher)<0)text.setSpan(watcher,0,text.length(),Spanned.SPAN_INCLUSIVE_INCLUSIVE);}
  @Override protected void onSelectionChanged(int start,int end){super.onSelectionChanged(start,end);if(handler!=null)changed();}
  @Override public android.view.inputmethod.InputConnection onCreateInputConnection(android.view.inputmethod.EditorInfo info){android.view.inputmethod.InputConnection connection=super.onCreateInputConnection(info);if(connection==null)return null;return new android.view.inputmethod.InputConnectionWrapper(connection,false){@Override public boolean beginBatchEdit(){boolean accepted=super.beginBatchEdit();if(accepted)nativeBatch++;return accepted;}@Override public boolean endBatchEdit(){try{return super.endBatchEdit();}finally{if(nativeBatch>0)nativeBatch--;if(nativeBatch==0)changed();}}@Override public void closeConnection(){try{super.closeConnection();}finally{nativeBatch=0;changed();}}};}
  private void changed(){if(applying||disposed||revision==0||scheduled||nativeBatch>0)return;scheduled=true;handler.post(()->{
    scheduled=false;if(disposed||applying||nativeBatch>0)return;
    final byte[] state;
    try { state=snapshot(0); } catch(IllegalArgumentException invalid) {
      // A span-only native edit bypasses InputFilter. Restore the last accepted document.
      byte[] accepted=last;long acceptedSerial=serial;
      if(accepted!=null){State restored=new State(accepted);revision=0;update(accepted);serial=acceptedSerial;applying=true;try{if(restored.compositionStart>=0)getText().setSpan(new Object(),restored.compositionStart,restored.compositionEnd,Spanned.SPAN_EXCLUSIVE_EXCLUSIVE|Spanned.SPAN_COMPOSING);last=accepted;}finally{applying=false;}}
      setError("The edit exceeds the document limits or contains an invalid range.");
      announceForAccessibility("Edit rejected. The previous document was restored.");return;
    }
    if(Arrays.equals(last,state))return;last=state.clone();ByteBuffer.wrap(state).order(ByteOrder.LITTLE_ENDIAN).putLong(8,++serial);EidosNativeRegistry.Emit callback=emit;if(callback!=null)callback.send(state);if(!disposed&&invalidate!=null)invalidate.run();
  });}
  byte[] snapshot(long sequence){Editable text=getText();int size=utf8Size(text);require(size>=0&&text.toString().indexOf('\r')<0);List<Run> runs=readOnly?applicationRuns:runs(text);require(44L+size+16L*runs.size()<=LIMIT);byte[] encoded=text.toString().getBytes(StandardCharsets.UTF_8);int a=Math.max(0,getSelectionStart()),b=Math.max(0,getSelectionEnd());range(text,Math.min(a,b),Math.max(a,b),true);int cs=BaseInputConnection.getComposingSpanStart(text),ce=BaseInputConnection.getComposingSpanEnd(text);if(cs<0||ce<0){cs=-1;ce=-1;}else range(text,cs,ce,true);ByteBuffer out=ByteBuffer.allocate(44+encoded.length+16*runs.size()).order(ByteOrder.LITTLE_ENDIAN).putLong(revision).putLong(sequence).putInt(readOnly?1:0).putInt(Math.min(a,b)).putInt(Math.max(a,b)).putInt(cs).putInt(ce).putInt(encoded.length).putInt(runs.size()).put(encoded);for(Run run:runs)out.putInt(run.start).putInt(run.end).putInt(run.flags).putInt(run.color);return out.array();}
  private static void installRuns(Spannable text,List<Run> runs){
    for(Run run:runs){if((run.flags&3)!=0)text.setSpan(new StyleSpan(run.flags&3),run.start,run.end,Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);if((run.flags&4)!=0)text.setSpan(new UnderlineSpan(),run.start,run.end,Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);if((run.flags&8)!=0)text.setSpan(new StrikethroughSpan(),run.start,run.end,Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);if((run.flags&16)!=0)text.setSpan(new ForegroundColorSpan((run.color>>>8)|(run.color<<24)),run.start,run.end,Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);}
  }
  private static boolean sameRuns(List<Run> a,List<Run> b){if(a.size()!=b.size())return false;for(int i=0;i<a.size();i++){Run x=a.get(i),y=b.get(i);if(x.start!=y.start||x.end!=y.end||x.flags!=y.flags||x.color!=y.color)return false;}return true;}
  public void update(byte[] bytes){require(bytes.length>=8);if(ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN).getLong()==revision)return;State state=new State(bytes);applying=true;try{
      boolean editableChanged=readOnly!=state.readOnly;BaseInputConnection.removeComposingSpans(getText());revision=state.revision;serial=0;readOnly=state.readOnly;applicationRuns=Collections.unmodifiableList(new ArrayList<>(state.runs));
      if(!getText().toString().equals(state.text)){beginBatchEdit();try{getText().replace(0,getText().length(),state.text);}finally{endBatchEdit();}}
      Editable text=getText();SpannableString desired=new SpannableString(state.text);installRuns(desired,state.runs);
      boolean same;try{same=sameRuns(runs(text),runs(desired));}catch(IllegalArgumentException invalid){same=false;}
      if(!same){for(Object span:text.getSpans(0,text.length(),Object.class))if(supported(span))text.removeSpan(span);installRuns(text,state.runs);}
      if(editableChanged){boolean focusable=isFocusable(),touchFocusable=isFocusableInTouchMode(),clickable=isClickable(),longClickable=isLongClickable();setKeyListener(readOnly?null:nativeKeys);if(!readOnly)setRawInputType(nativeInputType);setFocusable(focusable);setFocusableInTouchMode(touchFocusable);setClickable(clickable);setLongClickable(longClickable);}
      setSelection(state.start,state.end);observe(getText());last=snapshot(0);
    }finally{applying=false;}}
  public View view(){return this;}
  public float[] measure(float width,float height){float density=getResources().getDisplayMetrics().density;measure(View.MeasureSpec.makeMeasureSpec(width<0?0:(int)(width*density),width<0?View.MeasureSpec.UNSPECIFIED:View.MeasureSpec.AT_MOST),View.MeasureSpec.makeMeasureSpec(height<0?0:(int)(height*density),height<0?View.MeasureSpec.UNSPECIFIED:View.MeasureSpec.AT_MOST));return new float[]{getMeasuredWidth()/density,getMeasuredHeight()/density};}
  public EidosNativeRegistry.KeyboardState keyboardState(){return BaseInputConnection.getComposingSpanStart(getText())>=0?EidosNativeRegistry.KeyboardState.COMPOSING:EidosNativeRegistry.KeyboardState.TEXT_INPUT;}
  public void dispose(){disposed=true;handler.removeCallbacksAndMessages(null);removeTextChangedListener(watcher);getText().removeSpan(watcher);emit=null;invalidate=null;}
}
