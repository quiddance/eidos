package dev.eidos;

import android.app.Activity;
import android.content.Context;
import android.content.ContextWrapper;
import android.os.Handler;
import android.os.Looper;
import android.view.Menu;
import android.view.MenuItem;
import android.view.View;
import android.widget.PopupMenu;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.CodingErrorAction;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;

final class NativeMenus {
  static final class Entry {
    int kind, action, depth, flags; String label;
  }
  static final class Model {
    int id, parent, mode; long revision; ArrayList<Entry> entries = new ArrayList<>();
  }
  private EidosViewHost host;
  private final HashMap<Integer,Model> models = new HashMap<>();
  private final Handler handler = new Handler(Looper.getMainLooper());
  private final java.util.LinkedHashMap<String,Runnable> held = new java.util.LinkedHashMap<>();
  private boolean scheduled;
  private int queuedActions;
  private PopupMenu popup;
  private Model showing;
  private View anchor;
  private final HashMap<Integer,Long> presentationSerials = new HashMap<>();
  private long serial;
  private long dismissalBarrier;
  private int selected;
  private Runnable replacement;
  private long replacementSerial;
  private PresentationLease lease;
  NativeMenus(EidosViewHost host) { this.host = host; }
  static Model decode(int id,int parent,int mode,byte[] bytes) {
    if(id==0 || mode<0 || mode>1 || bytes.length<12 || bytes.length>65536)throw new IllegalArgumentException("Invalid menu descriptor");
    ByteBuffer data=ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
    Model model=new Model();model.id=id;model.parent=parent;model.mode=mode;model.revision=data.getLong();int count=data.getInt();
    if(model.revision==0 || count<0 || count>256)throw new IllegalArgumentException("Invalid menu count");
    HashSet<Integer> actions=new HashSet<>();int previousDepth=0,previousKind=2;
    for(int i=0;i<count;i++) {
      if(data.remaining()<20)throw new IllegalArgumentException("Truncated menu");
      Entry entry=new Entry();entry.kind=data.getInt();entry.action=data.getInt();entry.depth=data.getInt();entry.flags=data.getInt();int size=data.getInt();
      if(entry.kind<0||entry.kind>2||entry.depth<0||entry.depth>8||i==0&&entry.depth!=0||entry.depth>previousDepth+1||entry.depth==previousDepth+1&&previousKind!=2||size<0||size>256||size>data.remaining())throw new IllegalArgumentException("Invalid menu record");
      if(entry.kind==0) {if(entry.action<1||entry.action>256||!actions.add(entry.action)||(entry.flags&~7)!=0||(entry.flags&4)!=0&&(entry.flags&2)==0)throw new IllegalArgumentException("Invalid menu action");}
      else if(entry.action!=0||entry.flags!=(entry.kind==2?1:0))throw new IllegalArgumentException("Invalid menu container");
      if((entry.kind==1)!=(size==0)||mode==1&&entry.depth==0&&entry.kind!=2)throw new IllegalArgumentException("Invalid menu label");
      ByteBuffer field=data.slice();field.limit(size);
      try {entry.label=StandardCharsets.UTF_8.newDecoder().onMalformedInput(CodingErrorAction.REPORT).onUnmappableCharacter(CodingErrorAction.REPORT).decode(field).toString();}
      catch(java.nio.charset.CharacterCodingException error){throw new IllegalArgumentException("Invalid menu UTF-8",error);}
      if(entry.label.codePoints().anyMatch(c->c<32||c>=127&&c<=159||c==0x2028||c==0x2029))throw new IllegalArgumentException("Invalid menu label");
      data.position(data.position()+size);model.entries.add(entry);previousDepth=entry.depth;previousKind=entry.kind;
    }
    if(data.hasRemaining())throw new IllegalArgumentException("Trailing menu bytes");return model;
  }
  void command(int op,int id,int parent,int mode,int version,byte[] bytes) {
    if(id==0)throw new IllegalArgumentException("Invalid menu ID");
    if(op==17) {
      if(version!=1)throw new IllegalArgumentException("Invalid menu version");
      Model model=decode(id,parent,mode,bytes);
      if(!models.containsKey(id)&&models.size()>=64)throw new IllegalArgumentException("Too many menus");
      if(mode==1&&models.values().stream().anyMatch(value->value.mode==1&&value.id!=id))throw new IllegalArgumentException("Only one menu bar per host");
      models.put(id,model);defer("model:"+id,()->{dismiss(id);if(mode==1)event(model,0,0,2);});
    } else if(op==18) {
      if(version!=1||bytes.length!=16)throw new IllegalArgumentException("Invalid menu show");
      ByteBuffer data=ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);long revision=data.getLong(), sequence=data.getLong();
      if(sequence==0)throw new IllegalArgumentException("Invalid presentation serial");
      presentation(id,sequence,()->{Model model=models.get(id);if(model!=null&&model.revision==revision)show(model,parent,sequence);});
    } else if(op==19) {
      if(bytes.length!=8)throw new IllegalArgumentException("Invalid menu dismissal");
      long sequence=ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN).getLong();presentation(id,sequence,()->{if(showing!=null&&showing.id==id){if(replacement!=null&&Long.compareUnsigned(replacementSerial,sequence)<=0){replacement=null;replacementSerial=0;}if(Long.compareUnsigned(serial,sequence)<=0){if(Long.compareUnsigned(sequence,dismissalBarrier)>0)dismissalBarrier=sequence;selected=0;dismiss(id);}}else{Model model=models.get(id);if(model!=null)event(model,sequence,0,0);}});
    } else if(op==20) {if(bytes!=null&&bytes.length!=0)throw new IllegalArgumentException("Invalid menu removal");models.remove(id);presentationSerials.remove(id);
      held.entrySet().removeIf(entry->entry.getKey().equals("model:"+id)||entry.getKey().equals("show:"+id)||entry.getKey().equals("completion:"+id)||entry.getKey().equals("event:"+id+":0"));
      if(showing!=null&&showing.id==id)defer("model:"+id,()->dismiss(id));}
    else throw new IllegalArgumentException("Unknown menu operation");
  }
  private void presentation(int id,long sequence,Runnable work){
    Long previous=presentationSerials.get(id);
    if(!models.containsKey(id)||(previous!=null&&Long.compareUnsigned(sequence,previous)<0))return;
    presentationSerials.put(id,sequence);defer("show:"+id,work);
  }
  private void defer(String key,Runnable work) { if(host==null)return;held.put(key,work);resume(); }
  void resume(){if(held.isEmpty()||host==null||scheduled||!host.servicesReady())return;scheduled=true;handler.post(()->{
    scheduled=false;if(host==null||!host.servicesReady())return;
    ArrayList<Runnable> work=new ArrayList<>(held.values());held.clear();
    for(Runnable value:work){if(host==null)return;value.run();}resume();
  });}
  private Activity activity(){Context value=host;while(value instanceof ContextWrapper&&!(value instanceof Activity)){Context next=((ContextWrapper)value).getBaseContext();if(next==value)break;value=next;}return value instanceof Activity?(Activity)value:null;}
  private void show(Model model,int anchorId,long sequence) {
    if(model.mode==1){event(model,0,0,2);return;}
    if(models.get(model.id)!=model)return;
    if(showing!=null&&showing.id==model.id){replacementSerial=sequence;replacement=()->show(model,anchorId,sequence);dismiss(model.id);return;}
    View view=host.presentationView(anchorId);Activity owner=activity();
    if(view==null||!view.isAttachedToWindow()||!view.isShown()||!view.isEnabled()||!view.hasWindowFocus()||owner==null||owner.isFinishing()||owner.isDestroyed()){event(model,sequence,0,3);return;}
    if(popup!=null){event(model,sequence,0,4);return;}
    PresentationLease acquired=PresentationLease.acquire(owner);if(acquired==null){event(model,sequence,0,4);return;}
    lease=acquired;showing=model;serial=sequence;dismissalBarrier=0;anchor=view;selected=0;
    PopupMenu current=new PopupMenu(host,view);popup=current;
    ArrayList<Menu> stack=new ArrayList<>();stack.add(current.getMenu());int group=0;
    for(Entry entry:model.entries){while(stack.size()>entry.depth+1)stack.remove(stack.size()-1);Menu menu=stack.get(entry.depth);
      if(entry.kind==1){group++;continue;}
      if(entry.kind==2){stack.add(menu.addSubMenu(group,0,Menu.NONE,entry.label));continue;}
      MenuItem item=menu.add(group,entry.action,Menu.NONE,entry.label);item.setEnabled((entry.flags&1)!=0);item.setCheckable((entry.flags&2)!=0);item.setChecked((entry.flags&4)!=0);
    }
    if(android.os.Build.VERSION.SDK_INT>=28)current.getMenu().setGroupDividerEnabled(true);
    current.setOnMenuItemClickListener(item->{if(popup!=current||!item.isEnabled()||queuedActions>=256)return false;selected=item.getItemId();return true;});
    current.setOnDismissListener(menu->{if(popup!=current)return;int action=selected;long barrier=dismissalBarrier;dismissalBarrier=0;popup=null;showing=null;anchor=null;lease.release();lease=null;
      defer("completion:"+model.id,()->{if(models.get(model.id)!=model)return;if(barrier!=0)event(model,barrier,0,0);else if(action!=0)event(model,sequence,1,action);else event(model,sequence,0,0);});
      if(replacement!=null){Runnable next=replacement;long nextSerial=replacementSerial;replacement=null;replacementSerial=0;presentation(model.id,nextSerial,next);}
    });
    try{current.show();event(model,sequence,0,1);}catch(RuntimeException failure){current.dismiss();if(popup==current){popup=null;showing=null;anchor=null;lease.release();lease=null;}event(model,sequence,0,5);}
  }
  private void event(Model model,long sequence,int kind,int value){
    if(models.get(model.id)!=model)return;
    String key="event:"+model.id+":"+kind;
    if(kind==1){if(queuedActions>=256)return;queuedActions++;key+=":"+sequence;}
    defer(key,()->{if(kind==1)queuedActions--;if(models.get(model.id)!=model)return;host.menuEvent(ByteBuffer.allocate(32).order(ByteOrder.LITTLE_ENDIAN).putInt(1).putInt(model.id).putLong(model.revision).putLong(sequence).putInt(kind).putInt(value).array());});
  }
  private void dismiss(int id){if(showing!=null&&showing.id==id&&popup!=null)popup.dismiss();}
  void removed(int id){for(Model model:new ArrayList<>(models.values()))if(model.parent==id){dismiss(model.id);models.remove(model.id);presentationSerials.remove(model.id);}if(anchor==host.presentationView(id)&&showing!=null)dismiss(showing.id);}
  void detachOwner(){if(showing!=null)dismiss(showing.id);}
  void close(){if(popup!=null){popup.setOnDismissListener(null);popup.setOnMenuItemClickListener(null);popup.dismiss();}if(lease!=null)lease.release();lease=null;popup=null;showing=null;anchor=null;replacement=null;models.clear();presentationSerials.clear();held.clear();handler.removeCallbacksAndMessages(null);host=null;}
}
