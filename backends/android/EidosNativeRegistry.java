package dev.eidos;
import android.content.Context;
import android.view.View;
import java.util.HashMap;

public final class EidosNativeRegistry {
  public interface Emit {
    void send(byte[] payload);
  }
  public enum KeyboardState { UNKNOWN, NAVIGATION, TEXT_INPUT, COMPOSING }
  public interface Component {
    View view();
    default KeyboardState keyboardState() { return KeyboardState.UNKNOWN; }
    default boolean requestFocus() { return view().requestFocus(); }
    void update(byte[] properties);
    float[] measure(float width, float height);
    void dispose();
  }
  public interface Factory {
    Component create(Context context, String label, byte[] properties,
                     Emit emit, Runnable invalidate);
  }
  private final HashMap<String, HashMap<Integer, Factory>> factories =
      new HashMap<>();
  public void register(String name, int version, Factory factory) {
    HashMap<Integer, Factory> versions =
        factories.computeIfAbsent(name, key -> new HashMap<>());
    if (versions.putIfAbsent(version, factory) != null)
      throw new IllegalArgumentException("Duplicate native extension " + name);
  }
  Component create(String name, int version, Context context, String label,
                   byte[] properties, Emit emit, Runnable invalidate) {
    return create(name, version, context, label, properties, emit, invalidate, null);
  }
  Component create(String name, int version, Context context, String label,
                   byte[] properties, Emit emit, Runnable invalidate, Factory fallback) {
    HashMap<Integer, Factory> versions = factories.get(name);
    Factory factory = versions == null ? null : versions.get(version);
    if (factory == null) factory = fallback;
    if (factory == null) factory = NativeControls.factory(name, version);
    if (factory == null)
      throw new IllegalStateException("Unsupported native extension " + name +
                                      " version " + version);
    return factory.create(context, label, properties, emit, invalidate);
  }
}
