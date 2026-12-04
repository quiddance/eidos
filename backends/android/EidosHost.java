package dev.eidos;
import android.app.Activity;
import android.os.Bundle;
import android.view.View;
import android.view.ViewGroup;
import android.widget.*;
import android.text.*;
import java.util.LinkedHashMap;
import java.nio.charset.StandardCharsets;

public final class EidosHost extends Activity {
    static { System.loadLibrary("eidos_app"); }
    private long app;
    private FrameLayout root;
    private boolean applying;
    private final LinkedHashMap<Integer,View> views = new LinkedHashMap<>();
    private final LinkedHashMap<Integer,Integer> kinds = new LinkedHashMap<>();
    private native long create();
    private native void destroy(long app);
    private native void setBytes(long app,byte[] state,byte[] value);
    private void set(long app,String state,String value){setBytes(app,state.getBytes(StandardCharsets.UTF_8),value.getBytes(StandardCharsets.UTF_8));}
    private native void actionBytes(long app,int kind,byte[] state,byte[] argument);
    private void action(long app,int kind,String state,String argument){actionBytes(app,kind,state.getBytes(StandardCharsets.UTF_8),argument.getBytes(StandardCharsets.UTF_8));}
    private native int dirty(long app);
    private native byte[] textBytes(long app,int id);
    private String text(long app,int id){return new String(textBytes(app,id),StandardCharsets.UTF_8);}
    private native void layout(long app,float width,float height);
    private native float[] rect(long app,int id);
    @Override public void onCreate(Bundle state) {
        super.onCreate(state); app=create(); root=new FrameLayout(this); setContentView(root);
        GeneratedApp.buildUI(this); flush();
        root.addOnLayoutChangeListener((v,l,t,r,b,ol,ot,or,ob)->{if(r-l!=or-ol||b-t!=ob-ot)arrange();});
    }
    @Override public void onDestroy() { if(app!=0){destroy(app);app=0;}super.onDestroy(); }
    public void node(int id,int parent,int kind,String text,String binding,int actionKind,String actionState,String actionArg) {
        View view;
        switch(kind) {
        case 2: TextView label=new TextView(this);label.setText(text);view=label;break;
        case 3: Button button=new Button(this);button.setText(text);view=button;break;
        case 4: EditText input=new EditText(this);input.setSingleLine(true);input.setHint(text.isEmpty()?binding:text);input.setText(text);view=input;break;
        case 5: Switch toggle=new Switch(this);toggle.setText(text);view=toggle;break;
        default:view=new FrameLayout(this);
        }
        view.setTag("eidos-"+id);view.setId(id+1);views.put(id,view);kinds.put(id,kind);
        ((ViewGroup)(parent<0?root:views.get(parent))).addView(view,new FrameLayout.LayoutParams(0,0));
        if(kind==3)view.setOnClickListener(v->{if(actionKind>=0){action(app,actionKind,actionState,actionArg);flush();}});
        if(kind==4)((EditText)view).addTextChangedListener(new TextWatcher(){public void beforeTextChanged(CharSequence s,int start,int count,int after){}public void onTextChanged(CharSequence s,int start,int before,int count){if(!applying&&!binding.isEmpty()){set(app,binding,s.toString());flush();}}public void afterTextChanged(Editable e){}});
        if(kind==5)((Switch)view).setOnCheckedChangeListener((v,checked)->{if(!applying){if(!binding.isEmpty())set(app,binding,checked?"true":"false");else if(actionKind>=0)action(app,actionKind,actionState,actionArg);flush();}});
    }
    private void flush() {
        applying=true;
        try {int id;while((id=dirty(app))>=0){View view=views.get(id);String value=text(app,id);if(view instanceof Switch)((Switch)view).setChecked(value.equals("true"));else if(view instanceof TextView){TextView field=(TextView)view;if(!field.getText().toString().equals(value))field.setText(value);}}}finally{applying=false;}
        arrange();
    }
    // Called synchronously by Rust on this activity's UI thread.
    public float[] measure(int id,float width,float height) {
        View view=views.get(id);float density=getResources().getDisplayMetrics().density;
        view.measure(View.MeasureSpec.makeMeasureSpec(width<0?0:(int)(width*density),width<0?View.MeasureSpec.UNSPECIFIED:View.MeasureSpec.AT_MOST),View.MeasureSpec.makeMeasureSpec(height<0?0:(int)(height*density),height<0?View.MeasureSpec.UNSPECIFIED:View.MeasureSpec.AT_MOST));
        return new float[]{view.getMeasuredWidth()/density,view.getMeasuredHeight()/density};
    }
    private void arrange() {
        if(app==0||root.getWidth()==0)return;float density=getResources().getDisplayMetrics().density;
        layout(app,root.getWidth()/density,root.getHeight()/density);
        for(Integer id:views.keySet()) {
            float[] r=rect(app,id);
            View view=views.get(id);
            int width=Math.round(r[2]*density), height=Math.round(r[3]*density);
            int left=Math.round(r[0]*density), top=Math.round(r[1]*density);
            FrameLayout.LayoutParams p=(FrameLayout.LayoutParams)view.getLayoutParams();
            if(p.width==width && p.height==height && p.leftMargin==left && p.topMargin==top) continue;
            p.width=width; p.height=height; p.leftMargin=left; p.topMargin=top;
            view.setLayoutParams(p);
        }
    }
}
