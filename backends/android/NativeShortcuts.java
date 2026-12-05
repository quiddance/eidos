package dev.eidos;
import android.os.Handler;
import android.os.Looper;
import android.text.Editable;
import android.view.KeyEvent;
import android.view.KeyCharacterMap;
import android.view.View;
import android.view.inputmethod.BaseInputConnection;
import android.widget.TextView;
import java.lang.ref.WeakReference;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.charset.CodingErrorAction;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.Arrays;

final class NativeShortcuts {
  static final class Registration {
    final int id,parent,kind,key,mods; final long revision; final boolean enabled,editing;
    Registration(int id,int parent,long revision,int kind,int key,int mods,boolean enabled,boolean editing) {
      this.id=id;this.parent=parent;this.revision=revision;this.kind=kind;this.key=key;this.mods=mods;this.enabled=enabled;this.editing=editing;
    }
    int chord() { return key | (kind<<8) | (mods<<16); }
  }
  static final class Context {
    final View view; final int owner,state; final int[] path;
    Context(View view,int owner,int state,int[] path) {this.view=view;this.owner=owner;this.state=state;this.path=path;}
  }
  static final class Invocation {
    final Registration registration; final WeakReference<View> view; final int owner;
    Invocation(Registration item,Context context) {registration=item;view=new WeakReference<>(context.view);owner=context.owner;}
  }
  private final WeakReference<EidosViewHost> host;
  private final Handler handler=new Handler(Looper.getMainLooper());
  private final HashMap<Integer,Registration> registrations=new HashMap<>();
  private final HashMap<Integer,ArrayList<Integer>> chords=new HashMap<>();
  private final ArrayList<Invocation> pending=new ArrayList<>();
  private boolean scheduled,closed,delivering;
  private int inFlight;
  NativeShortcuts(EidosViewHost host) {this.host=new WeakReference<>(host);}
  void command(int op,int id,int parent,int version,byte[] bytes,byte[] label) {
    if(op==16) {
      if(id==0 || bytes!=null&&bytes.length!=0 || label!=null&&label.length!=0)throw new IllegalArgumentException("Invalid shortcut removal");
      remove(id);return;
    }
    if(id==0 || parent<0 || version!=1 || bytes==null || bytes.length!=28 || label==null || label.length==0 || label.length>256)throw new IllegalArgumentException("Invalid shortcut command envelope");
    ByteBuffer buffer=ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
    long revision=buffer.getLong();int kind=buffer.getInt(),key=buffer.getInt(),mods=buffer.getInt(),enabled=buffer.getInt(),editing=buffer.getInt();
    if(revision==0 || enabled<0 || enabled>1 || editing<0 || editing>1 ||
      !(kind==1 && key==0 && mods==0 || kind==0 && (key>=32&&key<=126 && !(key>=65&&key<=90)) && (mods==1||mods==2)) ||
      !registrations.containsKey(id)&&registrations.size()>=1024)throw new IllegalArgumentException("Invalid shortcut registration");
    try {
      String text=StandardCharsets.UTF_8.newDecoder().onMalformedInput(CodingErrorAction.REPORT).onUnmappableCharacter(CodingErrorAction.REPORT).decode(ByteBuffer.wrap(label)).toString();
      if(text.codePoints().anyMatch(code -> Character.isISOControl(code) || code==0x2028 || code==0x2029))throw new IllegalArgumentException("Invalid shortcut label");
    } catch(java.nio.charset.CharacterCodingException invalid) {throw new IllegalArgumentException("Invalid shortcut UTF-8",invalid);}
    remove(id);Registration item=new Registration(id,parent,revision,kind,key,mods,enabled==1,editing==1);registrations.put(id,item);
    ArrayList<Integer> list=chords.computeIfAbsent(item.chord(),unused->new ArrayList<>());list.add(id);list.sort(Integer::compareUnsigned);
  }
  private void remove(int id) {
    Registration item=registrations.remove(id);
    if(item!=null) {ArrayList<Integer> list=chords.get(item.chord());list.remove(Integer.valueOf(id));if(list.isEmpty())chords.remove(item.chord());}
    pending.removeIf(call->call.registration.id==id);
  }
  void removedNode(int id) {
    for(Registration item:new ArrayList<>(registrations.values()))if(item.parent==id)remove(item.id);
  }
  private Context context() {
    EidosViewHost owner=host.get();
    if(closed || owner==null || !owner.servicesReady() || !owner.root().isAttachedToWindow() || !owner.root().hasWindowFocus())return null;
    View view=owner.root().findFocus();if(view==null)return null;
    int[] path=owner.shortcutPath(view);if(path==null || path.length==0)return null;
    int state=0;
    if(view instanceof TextView && view.onCheckIsTextEditor()) {
      Editable text=((TextView)view).getEditableText();
      if(text!=null)state=BaseInputConnection.getComposingSpanStart(text)>=0 || BaseInputConnection.getComposingSpanEnd(text)>=0 ? 3:2;
    }
    if(state==0)state=owner.shortcutKeyboardState(view,path[0]);
    if(closed || host.get()!=owner || !owner.servicesReady() || state!=1&&state!=2)return null;
    // The custom query may mutate native focus or scope as well as close the host.
    if(owner.root().findFocus()!=view || !Arrays.equals(path,owner.shortcutPath(view)))return null;
    return new Context(view,path[0],state,path);
  }
  private Registration winner(int chord,Context context) {
    ArrayList<Integer> list=chords.get(chord);if(list==null)return null;
    for(int parent:context.path)for(int id:list) {
      Registration item=registrations.get(id);
      if(item!=null&&item.parent==parent&&item.enabled&&(item.editing||context.state!=2))return item;
    }
    return null;
  }
  boolean handle(KeyEvent event,boolean escape) {
    if(closed || event.getAction()!=KeyEvent.ACTION_DOWN || pending.size()+inFlight>=64)return false;
    int modifiers=KeyEvent.normalizeMetaState(event.getMetaState()) & ~(KeyEvent.META_CAPS_LOCK_ON|KeyEvent.META_NUM_LOCK_ON|KeyEvent.META_SCROLL_LOCK_ON);
    int allowed=KeyEvent.META_CTRL_MASK|KeyEvent.META_SHIFT_MASK;
    if((modifiers&~allowed)!=0)return false;
    int key,kind,mods;
    if(escape) {
      if(event.getKeyCode()!=KeyEvent.KEYCODE_ESCAPE || modifiers!=0)return false;
      kind=1;key=0;mods=0;
    } else {
      if(!event.isCtrlPressed())return false;
      key=event.getUnicodeChar(0);
      if((key&KeyCharacterMap.COMBINING_ACCENT)!=0)return false;
      if(key>=65&&key<=90)key+=32;
      if(!(key>=32&&key<=126))return false;
      kind=0;mods=event.isShiftPressed()?2:1;
    }
    Context context=context();if(context==null)return false;
    Registration item=winner(key|(kind<<8)|(mods<<16),context);if(item==null)return false;
    pending.add(new Invocation(item,context));resume();return true;
  }
  void resume() {
    EidosViewHost owner=host.get();if(closed||scheduled||delivering||pending.isEmpty()||owner==null||!owner.servicesReady())return;
    scheduled=true;handler.post(this::deliver);
  }
  private void deliver() {
    scheduled=false;EidosViewHost owner=host.get();if(closed||owner==null||!owner.servicesReady())return;
    delivering=true;
    try {
    ArrayList<Invocation> batch=new ArrayList<>(pending);pending.clear();inFlight=batch.size();
    for(Invocation call:batch) {
      inFlight--;
      if(closed||!owner.servicesReady())return;
      Context context=context();if(context==null||context.view!=call.view.get()||context.owner!=call.owner)continue;
      Registration item=winner(call.registration.chord(),context);
      if(item==null||item.id!=call.registration.id||item.revision!=call.registration.revision||closed||!owner.servicesReady())continue;
      owner.shortcutInvoked(ByteBuffer.allocate(16).order(ByteOrder.LITTLE_ENDIAN).putInt(1).putInt(item.id).putLong(item.revision).array());
    }
    } finally {delivering=false;resume();}
  }
  void close() {closed=true;handler.removeCallbacksAndMessages(null);registrations.clear();chords.clear();pending.clear();inFlight=0;host.clear();}
}
