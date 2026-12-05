package dev.eidos;
import android.content.*;
import android.database.*;
import android.net.Uri;
import android.os.*;
import android.provider.OpenableColumns;
import java.io.*;
import java.util.*;
import java.util.concurrent.*;

/** Grant-only immutable drag snapshots. No URI path is interpreted as a filesystem path. */
public final class EidosDragProvider extends ContentProvider {
  static final class Lease {
    final String owner, token;
    final NativeTransferData data;
    final List<Uri> uris;
    Lease(String owner, String authority, NativeTransferData data) {
      this.owner = owner;
      this.token = UUID.randomUUID().toString();
      this.data = data.retain();
      uris = new ArrayList<>();
      for (int i = 0; i < data.files.size(); i++)
        uris.add(new Uri.Builder()
                .scheme("content")
                .authority(authority)
                .appendPath(token)
                .appendPath(Integer.toString(i))
                .build());
    }
  }
  private static final HashMap<String, Lease> leases = new HashMap<>();
  private static final HashMap<String, Integer> readers = new HashMap<>();
  private static synchronized void readerRetired(String owner) {
    int count = readers.getOrDefault(owner, 0) - 1;
    if (count <= 0)
      readers.remove(owner);
    else
      readers.put(owner, count);
  }
  private static final Handler main = new Handler(Looper.getMainLooper());
  private static final ThreadPoolExecutor writers =
      new ThreadPoolExecutor(1, 1, 30, TimeUnit.SECONDS, new ArrayBlockingQueue<>(16), r -> {
        Thread t = new Thread(r, "Eidos drag provider");
        t.setDaemon(true);
        return t;
      }, new ThreadPoolExecutor.AbortPolicy());
  static synchronized Lease acquire(String owner, String authority, NativeTransferData data) {
    if (leases.size() >= 64)
      return null;
    Lease lease = new Lease(owner, authority, data);
    leases.put(lease.token, lease);
    return lease;
  }
  static synchronized void retire(Lease lease) {
    if (leases.remove(lease.token, lease))
      lease.data.release();
  }
  static void ended(Lease lease, boolean copied) {
    if (!copied)
      retire(lease);
    else {
      String token = lease.token;
      main.postDelayed(() -> expire(token), 300000);
    }
  }
  private static synchronized void expire(String token) {
    Lease lease = leases.get(token);
    if (lease != null)
      retire(lease);
  }
  static synchronized void closeOwner(String owner) {
    for (Lease lease : new ArrayList<>(leases.values()))
      if (lease.owner.equals(owner))
        retire(lease);
  }
  static synchronized Object[] resolve(Uri uri) throws FileNotFoundException {
    List<String> path = uri.getPathSegments();
    if (path.size() != 2)
      throw new FileNotFoundException();
    Lease lease = leases.get(path.get(0));
    int index;
    try {
      index = Integer.parseInt(path.get(1));
    } catch (NumberFormatException e) {
      throw new FileNotFoundException();
    }
    if (lease == null || index < 0 || index >= lease.data.files.size()
        || !lease.uris.get(index).equals(uri))
      throw new FileNotFoundException();
    return new Object[] {lease, index};
  }
  @Override
  public boolean onCreate() {
    return true;
  }
  @Override
  public String getType(Uri uri) {
    try {
      resolve(uri);
      return "application/octet-stream";
    } catch (FileNotFoundException e) {
      return null;
    }
  }
  @Override
  public Cursor query(
      Uri uri, String[] projection, String selection, String[] arguments, String sort) {
    try {
      Object[] found = resolve(uri);
      NativeTransferData.File file = ((Lease) found[0]).data.files.get((int) found[1]);
      String[] columns = projection == null
          ? new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE}
          : projection;
      MatrixCursor cursor = new MatrixCursor(columns);
      Object[] values = new Object[columns.length];
      for (int i = 0; i < columns.length; i++)
        values[i] = columns[i].equals(OpenableColumns.DISPLAY_NAME) ? file.name
            : columns[i].equals(OpenableColumns.SIZE)               ? file.length
                                                                    : null;
      cursor.addRow(values);
      return cursor;
    } catch (FileNotFoundException e) {
      return null;
    }
  }
  @Override
  public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
    return openFile(uri, mode, null);
  }
  @Override
  public ParcelFileDescriptor openFile(Uri uri, String mode, CancellationSignal signal)
      throws FileNotFoundException {
    if (!"r".equals(mode))
      throw new FileNotFoundException("Read-only drag snapshot");
    final NativeTransferData snapshot;
    final NativeTransferData.File file;
    final String owner;
    synchronized (EidosDragProvider.class) {
      Object[] found = resolve(uri);
      Lease lease = (Lease) found[0];
      owner = lease.owner;
      int count = readers.getOrDefault(owner, 0);
      if (count >= 16)
        throw new FileNotFoundException("Drag provider readers busy");
      readers.put(owner, count + 1);
      snapshot = lease.data.retain();
      file = snapshot.files.get((int) found[1]);
    }
    final ParcelFileDescriptor[] pipe;
    try {
      pipe = ParcelFileDescriptor.createReliablePipe();
    } catch (IOException error) {
      snapshot.release();
      readerRetired(owner);
      throw new FileNotFoundException("Drag provider unavailable");
    }
    if (signal != null)
      signal.setOnCancelListener(() -> {
        try {
          pipe[1].closeWithError("Cancelled");
        } catch (IOException ignored) {
        }
      });
    try {
      writers.execute(() -> {
        try (OutputStream output = new ParcelFileDescriptor.AutoCloseOutputStream(pipe[1])) {
          if (signal != null)
            signal.throwIfCanceled();
          output.write(file.bytes, file.offset, file.length);
        } catch (Exception ignored) {
        } finally {
          if (signal != null)
            signal.setOnCancelListener(null);
          snapshot.release();
          readerRetired(owner);
        }
      });
    } catch (RejectedExecutionException error) {
      if (signal != null)
        signal.setOnCancelListener(null);
      try {
        pipe[0].close();
      } catch (IOException ignored) {
      }
      try {
        pipe[1].close();
      } catch (IOException ignored) {
      }
      snapshot.release();
      readerRetired(owner);
      throw new FileNotFoundException("Drag provider busy");
    }
    return pipe[0];
  }
  @Override
  public Uri insert(Uri uri, ContentValues values) {
    throw new UnsupportedOperationException();
  }
  @Override
  public int delete(Uri uri, String selection, String[] args) {
    throw new UnsupportedOperationException();
  }
  @Override
  public int update(Uri uri, ContentValues values, String selection, String[] args) {
    throw new UnsupportedOperationException();
  }
}
