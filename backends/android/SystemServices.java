package dev.eidos;

import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.CharacterCodingException;
import java.nio.charset.CodingErrorAction;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

final class SystemServices {
  interface Reply { void send(int id, int status, byte[] payload); }
  private volatile Context context;
  private EidosViewHost host;
  private Reply reply;
  private FileDialogs fileDialogs;
  private NativeDialogs dialogs;
  private final String namespace;
  private final java.util.ArrayList<Runnable> held = new java.util.ArrayList<>();
  private final Handler handler = new Handler(Looper.getMainLooper());
  private final ConcurrentHashMap<Integer, Boolean> pending = new ConcurrentHashMap<>();
  private final ExecutorService preferenceQueue = Executors.newSingleThreadExecutor();

  SystemServices(Context context, EidosViewHost host, String namespace, Reply reply) {
    this.context = context;
    this.host = host;
    this.reply = reply;
    this.namespace = namespace;
  }

  void cancelledOwnerRequests(int[] requests) {
    for(int id:requests){pending.put(id,true);result(id,2,new byte[0]);}
  }
  int[] detachOwner() {
    int[] requests = pending.keySet().stream().mapToInt(Integer::intValue).toArray();
    close(); return requests;
  }
  void close() {
    handler.removeCallbacksAndMessages(null);
    pending.clear();
    if (dialogs != null) { dialogs.close(); dialogs = null; }
    if (fileDialogs != null) { fileDialogs.close(); fileDialogs = null; }
    held.clear();
    preferenceQueue.shutdownNow();
    context = null;
    host = null;
    reply = null;
  }

  void command(int op, int id, int kind, byte[] primary, byte[] secondary) {
    pending.remove(id);
    if (op == 10) { if (dialogs != null) dialogs.cancel(id); if (fileDialogs != null) fileDialogs.cancel(id); return; }
    if (context == null) return;
    final byte[] first = primary == null ? new byte[0] : primary.clone();
    final byte[] second = secondary == null ? new byte[0] : secondary.clone();
    pending.put(id, true);
    onReady(() -> {
      if (!pending.containsKey(id) || context == null) return;
      Runnable work = () -> {
        if (pending.containsKey(id) && context != null) execute(id, kind, first, second);
      };
      if (kind >= 4 && kind <= 6) preferenceQueue.execute(work);
      else work.run();
    });
  }

  private void onReady(Runnable work) {
    handler.post(() -> {
      if (context == null) return;
      if (host != null && !host.servicesReady()) held.add(work);
      else work.run();
    });
  }
  void resume() {
    if (held.isEmpty() || context == null || (host != null && !host.servicesReady())) return;
    java.util.ArrayList<Runnable> ready = new java.util.ArrayList<>(held);
    held.clear();
    for (Runnable work : ready) onReady(work);
  }
  private void result(int id, int status, byte[] value) {
    onReady(() -> {
      if (pending.remove(id) != null && reply != null) reply.send(id, status, value);
    });
  }
  private void result(int id, int status, String value) {
    result(id, status, value.getBytes(StandardCharsets.UTF_8));
  }
  static boolean validKey(String key) {
    return key.matches("[A-Za-z0-9._-]{1,128}");
  }
  static boolean validURL(String text) {
    if (text.isEmpty() || text.getBytes(StandardCharsets.UTF_8).length > 8192) return false;
    for (int i = 0; i < text.length(); i++)
      if (Character.isISOControl(text.charAt(i)) || Character.isWhitespace(text.charAt(i))) return false;
    try {
      java.net.URI parsed = new java.net.URI(text);
      String scheme = Uri.parse(text).getScheme();
      return parsed.isAbsolute() && scheme != null && scheme.matches("[A-Za-z][A-Za-z0-9+.-]*");
    } catch (java.net.URISyntaxException error) {
      return false;
    }
  }
  private static String decode(byte[] value) throws CharacterCodingException {
    return StandardCharsets.UTF_8.newDecoder().onMalformedInput(CodingErrorAction.REPORT)
        .onUnmappableCharacter(CodingErrorAction.REPORT).decode(ByteBuffer.wrap(value)).toString();
  }
  private void execute(int id, int kind, byte[] primary, byte[] secondary) {
    Context current = context;
    if (current == null) return;
    try {
      if (kind == 9 || kind == 10) {
        if (dialogs == null) dialogs = new NativeDialogs(current, this::result);
        dialogs.start(id, kind, primary); return;
      }
      if (kind == 7 || kind == 8) {
        if (fileDialogs == null) fileDialogs = new FileDialogs(current, this::result);
        fileDialogs.start(id, kind, primary);
        return;
      }
      if ((kind == 2 && primary.length > 1048576)
          || (kind == 3 && primary.length > 8192)
          || (kind >= 4 && kind <= 6 && (primary.length > 128 || secondary.length > 65536))) {
        result(id, 6, "Service input exceeds size limit"); return;
      }
      String text = decode(primary), value = decode(secondary);
      if ((kind == 2 && text.indexOf(0) >= 0) || (kind == 5 && value.indexOf(0) >= 0)) {
        result(id, 6, "Service text contains NUL"); return;
      }
      ClipboardManager clipboard = kind <= 2
          ? (ClipboardManager)current.getSystemService(Context.CLIPBOARD_SERVICE) : null;
      if (kind == 0) {
        long mask = (1L << 3) | (1L << 4) | (1L << 5) | (1L << 6);
        if (clipboard != null) mask |= (1L << 1) | (1L << 2);
        if (fileDialogs == null) fileDialogs = new FileDialogs(current, this::result);
        if (fileDialogs.available()) mask |= (1L << 7) | (1L << 8);
        if (dialogs == null) dialogs = new NativeDialogs(current, this::result);
        if (dialogs.available()) mask |= (1L << 9) | (1L << 10);
        result(id, 0, ByteBuffer.allocate(8).order(ByteOrder.LITTLE_ENDIAN).putLong(mask).array());
      } else if (kind == 1 || kind == 2) {
        if (clipboard == null) { result(id, 5, "Clipboard unavailable"); return; }
        if (kind == 2) {
          if (primary.length > 1048576) { result(id, 6, "Clipboard text exceeds 1 MiB"); return; }
          clipboard.setPrimaryClip(ClipData.newPlainText("", text));
          result(id, 0, "");
        } else {
          if (!host.root().hasWindowFocus()) {
            result(id, 5, "Clipboard read requires a focused application"); return;
          }
          ClipData clip = clipboard.getPrimaryClip();
          CharSequence content = clip == null || clip.getItemCount() == 0 ? null : clip.getItemAt(0).getText();
          if (content == null) { result(id, 1, ""); return; }
          byte[] payload = content.toString().getBytes(StandardCharsets.UTF_8);
          if (payload.length > 1048576 || content.toString().indexOf(0) >= 0) { result(id, 7, "Clipboard text exceeds 1 MiB or contains NUL"); return; }
          result(id, 0, payload);
        }
      } else if (kind == 3) {
        if (!validURL(text)) { result(id, 6, "Invalid URL"); return; }
        Intent intent = new Intent(Intent.ACTION_VIEW, Uri.parse(text));
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        current.startActivity(intent);
        result(id, 0, "");
      } else if (kind >= 4 && kind <= 6) {
        if (!validKey(text) || secondary.length > 65536) {
          result(id, 6, "Invalid preference key or value size"); return;
        }
        SharedPreferences preferences = current.getSharedPreferences(namespace, Context.MODE_PRIVATE);
        if (kind == 4) {
          String stored = preferences.getString(text, null);
          if (stored == null) { result(id, 1, ""); return; }
          if (stored.getBytes(StandardCharsets.UTF_8).length > 65536 || stored.indexOf(0) >= 0) {
            result(id, 7, "Stored preference exceeds 64 KiB or contains NUL"); return;
          }
          result(id, 0, stored);
        } else {
          SharedPreferences.Editor editor = preferences.edit();
          if (kind == 5) editor.putString(text, value); else editor.remove(text);
          if (editor.commit()) result(id, 0, "");
          else result(id, 7, "Preference persistence failed");
        }
      } else result(id, 3, "Unsupported system service");
    } catch (SecurityException error) {
      result(id, 4, "System service access denied");
    } catch (android.content.ActivityNotFoundException error) {
      result(id, 5, "No application accepted the URL");
    } catch (CharacterCodingException error) {
      result(id, 6, "Service inputs must be UTF-8");
    } catch (RuntimeException error) {
      result(id, 7, "System service failed: " + error.getClass().getSimpleName());
    }
  }
}
