package dev.eidos;
import java.nio.*;
import java.nio.charset.*;
import java.util.*;
final class NativeTransferData {
  static final int LIMIT = 16 * 1024 * 1024, TEXT_LIMIT = 1024 * 1024;
  static final class Budget {
    int retained, loads;
    synchronized boolean reserve(int bytes) {
      if (bytes < 0 || retained > 2 * LIMIT - bytes)
        return false;
      retained += bytes;
      return true;
    }
    synchronized void release(int bytes) {
      retained -= bytes;
    }
  }
  static final class File {
    final String name;
    final byte[] bytes;
    final int offset, length;
    File(String n, byte[] b, int offset, int length) {
      name = n;
      bytes = b;
      this.offset = offset;
      this.length = length;
    }
  }
  final int kind, size;
  final String text;
  final List<File> files;
  final Budget budget;
  private int references = 1;
  NativeTransferData(int kind, String text, List<File> files, int size, Budget budget) {
    this.kind = kind;
    this.text = text;
    this.files = files;
    this.size = size;
    this.budget = budget;
  }
  synchronized NativeTransferData retain() {
    if (references == 0)
      throw new IllegalStateException();
    references++;
    return this;
  }
  synchronized void release() {
    if (--references == 0)
      budget.release(size);
  }
  static String utf8(byte[] bytes) throws CharacterCodingException {
    return StandardCharsets.UTF_8.newDecoder()
        .onMalformedInput(CodingErrorAction.REPORT)
        .onUnmappableCharacter(CodingErrorAction.REPORT)
        .decode(ByteBuffer.wrap(bytes))
        .toString();
  }
  static boolean name(String value, boolean exported) {
    if (value.length() < 1 || value.length() > 255)
      return false;
    byte[] bytes = value.getBytes(StandardCharsets.UTF_8);
    if (bytes.length < 1 || bytes.length > 255 || value.equals(".") || value.equals(".."))
      return false;
    for (int i = 0; i < value.length(); i++) {
      char c = value.charAt(i);
      if (c == '/' || c == '\\' || c < 32 || (c >= 127 && c <= 159) || c == 0x2028 || c == 0x2029)
        return false;
    }
    return !exported || FileDialogs.nameValid(value, true);
  }
  static NativeTransferData parse(byte[] encoded, int offset, Budget budget) throws Exception {
    ByteBuffer data = ByteBuffer.wrap(encoded).order(ByteOrder.LITTLE_ENDIAN);
    data.position(offset);
    int kind = data.getInt(), count = data.getInt(), size = 0;
    String text = null;
    List<File> files = new ArrayList<>();
    if (kind == 1) {
      if (count != 1)
        throw new IllegalArgumentException();
      int length = data.getInt();
      if (length < 0 || length > TEXT_LIMIT || length != data.remaining())
        throw new IllegalArgumentException();
      size = length;
      if (!budget.reserve(size))
        throw new IllegalStateException("Busy");
      try {
        byte[] bytes = new byte[length];
        data.get(bytes);
        text = utf8(bytes);
        if (text.indexOf(0) >= 0)
          throw new IllegalArgumentException();
        return new NativeTransferData(kind, text, files, size, budget);
      } catch (Exception error) {
        budget.release(size);
        throw error;
      }
    }
    if (kind != 2 || count < 1 || count > 16)
      throw new IllegalArgumentException();
    // Validate every bound before allocating file contents.
    int checkpoint = data.position();
    for (int i = 0; i < count; i++) {
      int n = data.getInt();
      long length = data.getLong();
      if (n < 1 || n > 255 || length < 0 || length > LIMIT - size || n + length > data.remaining())
        throw new IllegalArgumentException();
      byte[] name = new byte[n];
      data.get(name);
      if (!name(utf8(name), true))
        throw new IllegalArgumentException();
      data.position(data.position() + (int) length);
      size += (int) length;
    }
    if (data.hasRemaining())
      throw new IllegalArgumentException();
    if (!budget.reserve(size))
      throw new IllegalStateException("Busy");
    try {
      data.position(checkpoint);
      for (int i = 0; i < count; i++) {
        int n = data.getInt(), length = (int) data.getLong();
        byte[] name = new byte[n];
        data.get(name);
        files.add(new File(utf8(name), encoded, data.position(), length));
        data.position(data.position() + length);
      }
      return new NativeTransferData(kind, null, files, size, budget);
    } catch (Exception error) {
      budget.release(size);
      throw error;
    }
  }
}
