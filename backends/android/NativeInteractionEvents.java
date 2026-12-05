package dev.eidos;
import android.os.Handler;
import android.os.Looper;
import java.lang.ref.WeakReference;
import java.nio.*;
import java.util.*;
final class NativeInteractionEvents {
  static final class Event {
    final int channel, node, phase;
    final long contact;
    final byte[] bytes;
    final int length;
    final Runnable retired;
    Event(int c, int n, byte[] b, int length, Runnable retired) {
      this.retired = retired;
      this.length = length;
      channel = c;
      node = n;
      bytes = b;
      ByteBuffer data = ByteBuffer.wrap(b).order(ByteOrder.LITTLE_ENDIAN);
      phase = c == 0 ? data.getInt(8) : c == 1 ? data.getInt(20) : -1;
      contact = c == 0 ? data.getLong(16) : c == 1 ? Integer.toUnsignedLong(data.getInt(16)) : 0;
    }
    String key() {
      return channel + ":" + node + ":" + contact;
    }
    boolean stream() {
      return channel == 0 && phase <= 3 || channel == 1 && contact != 0;
    }
  }
  private final WeakReference<EidosViewHost> host;
  private final ArrayDeque<Event> pending = new ArrayDeque<>();
  private final HashSet<String> admitted = new HashSet<>();
  private final Handler handler = new Handler(Looper.getMainLooper());
  boolean scheduled, delivering;
  int inputCount;
  NativeInteractionEvents(EidosViewHost owner) {
    host = new WeakReference<>(owner);
  }
  void send(int channel, int node, byte[] bytes) {
    send(channel, node, bytes, bytes.length, null);
  }
  void send(int channel, int node, byte[] bytes, int length, Runnable retired) {
    EidosViewHost owner = host.get();
    if (owner == null || owner.application() == 0) {
      if (retired != null)
        retired.run();
      return;
    }
    Event event = new Event(channel, node, bytes, length, retired);
    if (channel < 2) {
      String key = event.key();
      if (event.stream()) {
        if (event.phase == 0) {
          if (admitted.contains(key) || inputCount + admitted.size() + 2 > 256)
            return;
          admitted.add(key);
        } else if (!admitted.contains(key))
          return;
        if (event.phase >= 2)
          admitted.remove(key);
      }
      boolean replace = event.phase == 1 || !event.stream();
      if (replace) {
        Iterator<Event> iterator = pending.iterator();
        while (iterator.hasNext()) {
          Event old = iterator.next();
          if (old.channel == channel && old.node == node && old.contact == event.contact
              && old.phase == event.phase) {
            iterator.remove();
            inputCount--;
            break;
          }
        }
      }
      if ((!event.stream() || event.phase == 1) && inputCount + admitted.size() >= 256)
        return;
      inputCount++;
    } else if (bytes.length >= 32) {
      ByteBuffer data = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
      int state = data.getInt(24);
      if (state >= 3)
        pending.removeIf(old
            -> old.channel == 2 && old.node == node
                && ByteBuffer.wrap(old.bytes).order(ByteOrder.LITTLE_ENDIAN).getInt(24) == state);
    }
    pending.add(event);
    resume();
  }
  void resume() {
    EidosViewHost owner = host.get();
    if (pending.isEmpty() || scheduled || delivering || owner == null || !owner.servicesReady())
      return;
    scheduled = true;
    handler.post(() -> {
      scheduled = false;
      EidosViewHost current = host.get();
      if (current == null || !current.servicesReady())
        return;
      delivering = true;
      try {
        while (!pending.isEmpty() && current.servicesReady()) {
          Event event = pending.remove();
          if (event.channel < 2)
            inputCount--;
          try {
            current.interactionEvent(event.channel, event.node, event.bytes, event.length);
          } finally {
            if (event.retired != null)
              event.retired.run();
          }
        }
      } finally {
        delivering = false;
        resume();
      }
    });
  }
  void removed(int id) {
    pending.removeIf(event -> {
      if (event.node != id)
        return false;
      if (event.channel < 2)
        inputCount--;
      if (event.retired != null)
        event.retired.run();
      return true;
    });
    admitted.removeIf(key -> key.split(":")[1].equals(Integer.toString(id)));
  }
  void close() {
    for (Event event : pending)
      if (event.retired != null)
        event.retired.run();
    pending.clear();
    admitted.clear();
    inputCount = 0;
    handler.removeCallbacksAndMessages(null);
    host.clear();
  }
}
