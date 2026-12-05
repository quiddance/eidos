package dev.eidos;

import android.app.Activity;
import android.content.Context;
import android.content.ContextWrapper;
import android.content.Intent;
import android.os.Handler;
import android.os.Looper;
import java.lang.ref.WeakReference;
import java.util.HashMap;

final class NativeWindows {
  static final String EXTRA_TOKEN="dev.eidos.window.token";
  static final String PROCESS=java.util.UUID.randomUUID().toString();
  static final String EXTRA_PROCESS="dev.eidos.window.process";
  private static final Handler handler=new Handler(Looper.getMainLooper());
  private static final java.util.WeakHashMap<EidosViewHost,Integer> pendingControls=new java.util.WeakHashMap<>();
  private static boolean scheduled;
  static void resume(){
    if(scheduled||pendingControls.keySet().stream().noneMatch(EidosViewHost::servicesReady))return;
    scheduled=true;handler.post(()->{
      scheduled=false;
      for(EidosViewHost value:new java.util.ArrayList<>(pendingControls.keySet())){
        if(!value.servicesReady())continue;int op=pendingControls.remove(value);Activity owner=owner(value);if(!(owner instanceof EidosHost))continue;
        if(op==23)owner.finish();else{
          android.app.ActivityManager manager=(android.app.ActivityManager)owner.getSystemService(Context.ACTIVITY_SERVICE);
          for(android.app.ActivityManager.AppTask task:manager.getAppTasks())if(task.getTaskInfo().taskId==owner.getTaskId()){task.moveToFront();break;}
        }
      }
      resume();
    });
  }
  private static final HashMap<Long,WeakReference<EidosHost>> windows=new HashMap<>();
  static native long claim(long token);
  static native long token(long app);
  static native void event(long token,int event);
  static native void capabilities(long app,int flags);
  static Activity owner(EidosViewHost host){Context value=host;while(value instanceof ContextWrapper&&!(value instanceof Activity)){Context next=((ContextWrapper)value).getBaseContext();if(next==value)break;value=next;}return value instanceof Activity?(Activity)value:null;}
  static void attached(EidosHost owner,EidosViewHost host){long token=token(host.application());if(token!=0){windows.put(token,new WeakReference<>(owner));event(token,1);}capabilities(host.application(),5);host.flush();}
  static void detached(EidosHost owner,long token,boolean terminal){if(token!=0){WeakReference<EidosHost> current=windows.get(token);if(current!=null&&current.get()==owner)windows.remove(token);if(terminal)event(token,2);}}
  static void command(EidosViewHost host,int op,long token){
    if(op==21){
      if(token==0)throw new IllegalArgumentException("Invalid window token");
      Activity owner=owner(host);Context context=host.getApplicationContext();
      boolean supported=owner instanceof EidosHost;
      // Accepted creation belongs to the application, not the opener's lifetime.
      handler.post(()->{if(!supported){event(token,3);return;}
        try{Intent intent=new Intent(context,EidosHost.class).putExtra(EXTRA_TOKEN,Long.toUnsignedString(token)).putExtra(EXTRA_PROCESS,PROCESS);
          intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK|Intent.FLAG_ACTIVITY_NEW_DOCUMENT|Intent.FLAG_ACTIVITY_MULTIPLE_TASK);context.startActivity(intent);
        }catch(RuntimeException failure){event(token,5);}
      });return;
    }
    if(token!=token(host.application()))throw new IllegalArgumentException("Window command belongs to another host");
    if(pendingControls.get(host)==null || pendingControls.get(host)!=23)pendingControls.put(host,op);
    resume();
  }
}
