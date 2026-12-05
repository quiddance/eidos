package dev.eidos;
import android.app.Activity;
import android.app.Instrumentation;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.graphics.drawable.BitmapDrawable;
import android.media.ExifInterface;
import android.os.Bundle;
import android.view.View;
import android.view.ViewGroup;
import android.widget.CompoundButton;
import android.widget.TextView;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.concurrent.atomic.AtomicReference;

public final class ImagesInstrumentation extends Instrumentation {
  Activity activity;
  EidosViewHost host;
  int stage;
  static void require(boolean value) { if (!value) throw new AssertionError("Image contract"); }
  void step(Runnable work) {
    stage++; AtomicReference<Throwable> error = new AtomicReference<>();
    runOnMainSync(() -> { try { work.run(); } catch (Throwable failure) { error.set(failure); } });
    waitForIdleSync(); if (error.get() != null) throw new AssertionError(error.get());
  }
  View find(View view, String text) {
    if (view instanceof TextView && text.contentEquals(((TextView)view).getText())) return view;
    if (view instanceof ViewGroup) for (int i = 0; i < ((ViewGroup)view).getChildCount(); i++) {
      View result = find(((ViewGroup)view).getChildAt(i), text); if (result != null) return result;
    }
    return null;
  }
  int count(View view, String text) {
    int result = view instanceof TextView && text.contentEquals(((TextView)view).getText()) ? 1 : 0;
    if (view instanceof ViewGroup) for (int i = 0; i < ((ViewGroup)view).getChildCount(); i++) result += count(((ViewGroup)view).getChildAt(i), text);
    return result;
  }
  void click(String label) {
    View view = find(host.root(), label); require(view != null);
    if (view instanceof CompoundButton) { CompoundButton toggle = (CompoundButton)view; boolean old = toggle.isChecked(); toggle.performClick(); require(old != toggle.isChecked()); }
    else require(view.performClick());
  }
  NativeImages pool() {
    try { java.lang.reflect.Field field = EidosViewHost.class.getDeclaredField("imagePool"); field.setAccessible(true); return (NativeImages)field.get(host); }
    catch (Exception error) { throw new AssertionError(error); }
  }
  void await(java.util.function.BooleanSupplier condition) throws Exception {
    for (int i = 0; i < 200; i++) {
      boolean[] ready = {false}; runOnMainSync(() -> ready[0] = condition.getAsBoolean()); if (ready[0]) return;
      Thread.sleep(10);
    }
    throw new AssertionError("Image completion timed out at stage " + stage);
  }
  byte[] encoded(int width, int height, int orientation, boolean jpeg) throws Exception {
    Bitmap bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
    int[] colors = {Color.rgb(240,20,20), Color.rgb(20,240,20), Color.rgb(20,20,240), Color.rgb(240,240,20)};
    for (int y = 0; y < height; y++) for (int x = 0; x < width; x++) bitmap.setPixel(x,y,colors[(y >= height/2 ? 2:0)+(x >= width/2 ? 1:0)]);
    ByteArrayOutputStream output = new ByteArrayOutputStream(); require(bitmap.compress(jpeg ? Bitmap.CompressFormat.JPEG : Bitmap.CompressFormat.PNG,100,output)); bitmap.recycle();
    if (!jpeg) return output.toByteArray();
    File file = File.createTempFile("eidos-image-check-", ".jpg", activity.getCacheDir());
    try {
      Files.write(file.toPath(), output.toByteArray()); ExifInterface exif = new ExifInterface(file.getPath());
      exif.setAttribute(ExifInterface.TAG_ORIENTATION, Integer.toString(orientation)); exif.saveAttributes();
      return Files.readAllBytes(file.toPath());
    } finally { file.delete(); }
  }
  int[] corners(Bitmap bitmap) {
    int[] result = new int[4]; int[][] points = {{bitmap.getWidth()/4,bitmap.getHeight()/4},{bitmap.getWidth()*3/4,bitmap.getHeight()/4},{bitmap.getWidth()/4,bitmap.getHeight()*3/4},{bitmap.getWidth()*3/4,bitmap.getHeight()*3/4}};
    for (int i=0;i<4;i++) { int pixel=bitmap.getPixel(points[i][0],points[i][1]);int r=Color.red(pixel),g=Color.green(pixel),b=Color.blue(pixel);result[i]=r>150&&g>150?3:r>g&&r>b?0:g>b?1:2; }
    return result;
  }
  @Override public void onCreate(Bundle args) { super.onCreate(args); start(); }
  @Override public void onStart() {
    Bundle output = new Bundle();
    try {
      activity = startActivitySync(new Intent().setClassName(getTargetContext().getPackageName(),"dev.eidos.EidosHost").addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)); waitForIdleSync();host=((EidosHost)activity).getViewHost();
      await(() -> count(host.root(),"Ready: 96 × 64 pixels")==2);
      step(() -> {
        require(pool().resources.size()==1); NativeImages.Resource shared=pool().resources.values().iterator().next();Bitmap bitmap=shared.bitmap;
        require(shared.bindings.size()==2 && shared.width==96 && shared.height==64);
        for(NativeImages.Binding binding:shared.bindings) { require(((BitmapDrawable)binding.view.getDrawable()).getBitmap()==bitmap);require(binding.view.getImportantForAccessibility()==View.IMPORTANT_FOR_ACCESSIBILITY_YES);require(binding.view.getContentDescription().toString().startsWith("Original color study")); }
        click("Cover");click("Stretch");require(shared.bitmap==bitmap);
        click("Decorative images");for(NativeImages.Binding binding:shared.bindings)require(binding.view.getImportantForAccessibility()==View.IMPORTANT_FOR_ACCESSIBILITY_NO);
        click("Use JPEG");click("Use PNG");click("Mount images");require(pool().resources.isEmpty());click("Mount images");
      });
      await(() -> count(host.root(),"Ready: 96 × 64 pixels")==2);
      step(() -> click("Use corrupt PNG"));
      await(() -> !pool().resources.isEmpty() && pool().resources.values().iterator().next().state==2);
      step(() -> require(pool().resources.values().iterator().next().error==1));
      int[][] expected={{0,1,2,3},{1,0,3,2},{3,2,1,0},{2,3,0,1},{0,2,1,3},{2,0,3,1},{3,1,2,0},{1,3,0,2}};
      for(int orientation=1;orientation<=8;orientation++) {
        NativeImages.Resource resource=new NativeImages.Resource(orientation,2);resource.encoded=encoded(32,16,orientation,true);
        NativeImages.Work work=new NativeImages.Work(resource);NativeImages.Plan plan=NativeImages.probe(work);Bitmap bitmap=NativeImages.decode(work,plan);
        require(bitmap.getWidth()==(orientation>=5?16:32)&&bitmap.getHeight()==(orientation>=5?32:16));
        if(!Arrays.equals(corners(bitmap),expected[orientation-1]))throw new AssertionError("JPEG orientation "+orientation+" actual "+Arrays.toString(corners(bitmap)));
        bitmap.recycle();
      }
      NativeImages.Resource oversize=new NativeImages.Resource(1,1);oversize.encoded=encoded(8193,1,1,false);
      try { NativeImages.probe(new NativeImages.Work(oversize));throw new AssertionError("Oversize metadata accepted"); } catch(NativeImages.Failure error){require(error.code==3);}
      final byte[] png=encoded(32,16,1,false);final NativeImages[] owned={null};final boolean[] closedActive={false};
      step(() -> {
        owned[0]=new NativeImages(host);
        for(int id=1;id<=65;id++) { boolean accepted=owned[0].prepare(id,1,1,png.length);if(accepted)owned[0].register(id,png); }
        require(owned[0].accepted==64&&owned[0].resources.get(65).error==4&&owned[0].decodedBytes==0);
        for(int id=1;id<=65;id++)owned[0].release(id);
        require(owned[0].encodedBytes==0&&owned[0].accepted==0);
        for(int id=66;id<=69;id++)require(owned[0].prepare(id,1,1,NativeImages.SOURCE_LIMIT));
        require(!owned[0].prepare(70,1,1,1)&&owned[0].resources.get(70).error==4);
        for(int id=66;id<=70;id++)owned[0].release(id);
        require(owned[0].prepare(100,1,1,png.length));owned[0].register(100,png);owned[0].release(100);
        require(owned[0].encodedBytes==0&&owned[0].decodedBytes==0);
        require(owned[0].prepare(101,1,1,png.length));owned[0].register(101,png);
        owned[0].onReady(() -> {closedActive[0]=owned[0].resources.get(101).work!=null;owned[0].close();});
      });
      await(() -> owned[0].closed&&owned[0].encodedBytes==0&&owned[0].decodedBytes==0);
      step(() -> {require(closedActive[0]&&owned[0].resources.isEmpty());require(host.close()==null);});
      output.putString("result","Eidos images PASS: real Rust callbacks, shared resources, source replacement, JPEG EXIF1–8, metadata/encoded/queue bounds and active close");finish(-1,output);
    } catch(Throwable failure) {output.putString("error","stage "+stage+"\n"+android.util.Log.getStackTraceString(failure));finish(0,output);}
    finally {if(activity!=null)runOnMainSync(()->activity.finish());}
  }
}
