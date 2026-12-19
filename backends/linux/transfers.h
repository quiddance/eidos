#pragma once
#include <errno.h>
#include <fcntl.h>
#include <glib/gstdio.h>
#include <sys/stat.h>
#include <unistd.h>
#define TRANSFER_LIMIT (16u * 1024u * 1024u)
#define TRANSFER_BUDGET (32u * 1024u * 1024u)
typedef struct TransferHub TransferHub;
typedef struct TransferSource TransferSource;
typedef struct TransferTarget TransferTarget;
typedef struct TransferLoad TransferLoad;
struct TransferHub {
  EidosHost *host;
  guint refs, loads;
  size_t retained;
  uint64_t serial;
  GHashTable *sources, *targets;
  GPtrArray *leases;
  GQueue events;
  GSource *delivery;
};
struct TransferSource {
  TransferHub *hub;
  guint refs;
  uint32_t id, kind;
  uint64_t revision;
  GBytes *body;
  size_t charge;
  GtkWidget *widget;
  GtkDragSource *controller;
  GdkContentProvider *provider;
  GCancellable *cancel;
  char *directory;
  gboolean retired, dragging, successful, leased;
  GdkDrag *drag;
  GSource *expiry;
};
struct TransferTarget {
  TransferHub *hub;
  guint refs;
  uint32_t id, kinds, max_files;
  uint64_t revision, max_bytes;
  GtkWidget *widget;
  GtkDropTargetAsync *controller;
  TransferLoad *load;
  gboolean retired;
};
struct TransferLoad {
  TransferTarget *target;
  GdkDrop *drop;
  GInputStream *stream;
  GCancellable *cancel;
  uint64_t serial;
  size_t charge;
  uint32_t kind, error;
  GByteArray *result;
};
typedef struct {
  uint32_t id, state;
  uint64_t revision;
  GBytes *bytes;
  TransferHub *hub;
  size_t reservation;
} TransferEvent;
static void transfers_schedule(TransferHub *h);
static TransferHub *transfer_hub_ref(TransferHub *h) {
  ++h->refs;
  return h;
}
static void transfer_hub_unref(TransferHub *h) {
  if (!--h->refs)
    g_free(h);
}
static void transfer_append(GByteArray *b, uint64_t value, unsigned n) {
  uint8_t bytes[8];
  interaction_put(bytes, value, n);
  g_byte_array_append(b, bytes, n);
}
static gboolean transfer_name(const uint8_t *data, size_t size,
                              gboolean portable) {
  if (!size || size > 255 || !g_utf8_validate((const char *)data, size, NULL) ||
      memchr(data, 0, size))
    return FALSE;
  if ((size == 1 && data[0] == '.') ||
      (size == 2 && data[0] == '.' && data[1] == '.'))
    return FALSE;
  for (const char *p = (const char *)data; p < (const char *)data + size;
       p = g_utf8_next_char(p)) {
    gunichar ch = g_utf8_get_char(p);
    if (ch < 32 || (ch >= 127 && ch <= 159) || ch == 0x2028 || ch == 0x2029 ||
        ch == '/' || ch == '\\')
      return FALSE;
    if (portable && ch < 128 && strchr(":*?\"<>|", (int)ch))
      return FALSE;
  }
  if (portable) {
    if (data[size - 1] == ' ' || data[size - 1] == '.')
      return FALSE;
    char *name = g_ascii_strup((const char *)data, (gssize)size);
    char *dot = strchr(name, '.');
    if (dot)
      *dot = 0;
    gboolean reserved = !strcmp(name, "CON") || !strcmp(name, "PRN") ||
                        !strcmp(name, "AUX") || !strcmp(name, "NUL") ||
                        (strlen(name) == 4 &&
                         (!memcmp(name, "COM", 3) || !memcmp(name, "LPT", 3)) &&
                         name[3] >= '1' && name[3] <= '9');
    g_free(name);
    if (reserved)
      return FALSE;
  }
  return TRUE;
}
static gboolean transfer_body(const uint8_t *p, size_t size, uint32_t *kind) {
  if (!p || size < 8)
    return FALSE;
  *kind = (uint32_t)interaction_get(p, 4);
  uint32_t count = (uint32_t)interaction_get(p + 4, 4);
  size_t offset = 8, total = 0;
  if (*kind == 1) {
    if (count != 1 || size < 12)
      return FALSE;
    size_t n = (size_t)interaction_get(p + 8, 4);
    return n <= 1024u * 1024u && n == size - 12 && !memchr(p + 12, 0, n) &&
           g_utf8_validate((const char *)p + 12, n, NULL);
  }
  if (*kind != 2 || !count || count > 16)
    return FALSE;
  for (uint32_t i = 0; i < count; i++) {
    if (size - offset < 12)
      return FALSE;
    size_t name = (size_t)interaction_get(p + offset, 4);
    uint64_t bytes = interaction_get(p + offset + 4, 8);
    offset += 12;
    if (bytes > TRANSFER_LIMIT - total || name > size - offset ||
        !transfer_name(p + offset, name, TRUE))
      return FALSE;
    offset += name;
    if (bytes > size - offset)
      return FALSE;
    offset += (size_t)bytes;
    total += (size_t)bytes;
  }
  return offset == size;
}
static void transfer_event_free(gpointer data) {
  TransferEvent *e = data;
  g_bytes_unref(e->bytes);
  if (e->reservation)
    e->hub->retained -= e->reservation;
  if (e->hub)
    transfer_hub_unref(e->hub);
  g_free(e);
}
static void transfer_emit(TransferHub *hub, uint32_t id, uint64_t revision,
                          uint64_t session, uint32_t state, uint32_t error,
                          GByteArray *body) {
  if (!hub->host) {
    if (body)
      g_byte_array_unref(body);
    return;
  }
  uint8_t header[32] = {0};
  interaction_put(header, 1, 4);
  interaction_put(header + 4, id, 4);
  interaction_put(header + 8, revision, 8);
  interaction_put(header + 16, session, 8);
  interaction_put(header + 24, state, 4);
  interaction_put(header + 28, error, 4);
  GByteArray *bytes = body ? body : g_byte_array_new();
  g_byte_array_prepend(bytes, header, 32);
  TransferEvent *e = g_new0(TransferEvent, 1);
  e->id = id;
  e->revision = revision;
  e->state = state;
  e->hub = transfer_hub_ref(hub);
  e->bytes = g_byte_array_free_to_bytes(bytes);
  for (GList *link = hub->events.head; link;) {
    GList *next = link->next;
    TransferEvent *old = link->data;
    if (old->id == id &&
        ((old->state >= 3 ? old->state : 0) == (state >= 3 ? state : 0))) {
      g_queue_delete_link(&hub->events, link);
      transfer_event_free(old);
    }
    link = next;
  }
  g_queue_push_tail(&hub->events, e);
  transfers_schedule(hub);
}
static gboolean transfer_attached(TransferHub *h, GtkWidget *widget) {
  return h->host && !h->host->closed && gtk_widget_get_root(widget) &&
         gtk_widget_get_mapped(widget) && gtk_widget_is_sensitive(widget) &&
         (widget == h->host->root ||
          gtk_widget_is_ancestor(widget, h->host->root));
}
static TransferSource *transfer_source_ref(TransferSource *s) {
  ++s->refs;
  return s;
}
static void transfer_source_files_clear(TransferSource *s) {
  if (s->directory) {
    for (unsigned i = 0; i < 16; i++) {
      char *directory = g_strdup_printf("%s/%u", s->directory, i);
      GDir *dir = g_dir_open(directory, 0, NULL);
      const char *name;
      while (dir && (name = g_dir_read_name(dir))) {
        char *path = g_build_filename(directory, name, NULL);
        g_unlink(path);
        g_free(path);
      }
      if (dir)
        g_dir_close(dir);
      g_rmdir(directory);
      g_free(directory);
    }
    g_rmdir(s->directory);
    g_free(s->directory);
    s->directory = NULL;
  }
}
static void transfer_source_unref(gpointer context) {
  TransferSource *s = context;
  if (--s->refs)
    return;
  transfer_source_files_clear(s);
  s->hub->retained -= s->charge;
  g_bytes_unref(s->body);
  g_clear_object(&s->provider);
  g_clear_object(&s->cancel);
  g_clear_object(&s->widget);
  transfer_hub_unref(s->hub);
  g_free(s);
}
static void transfer_source_retire(gpointer context) {
  TransferSource *s = context;
  s->retired = TRUE;
  g_cancellable_cancel(s->cancel);
  if (s->controller) {
    g_signal_handlers_disconnect_by_data(s->controller, s);
    /* Detach only after GdkDrag terminal: removing GtkDragSource while dragging
     * may cancel the native session even though its immutable data is retained.
     */
    if (!s->dragging) {
      gtk_widget_remove_controller(s->widget,
                                   GTK_EVENT_CONTROLLER(s->controller));
      s->controller = NULL;
    }
  }
  g_clear_object(&s->provider);
  if (!s->dragging)
    g_clear_object(&s->widget);
  transfer_source_unref(s);
}
static void transfer_source_restage(TransferSource *s);
static gboolean transfer_lease_expire(gpointer context) {
  TransferSource *s = context;
  GSource *timer = s->expiry;
  s->expiry = NULL;
  g_source_unref(timer);
  g_clear_object(&s->provider);
  transfer_source_files_clear(s);
  transfer_source_restage(s);
  s->leased = FALSE;
  g_ptr_array_remove(s->hub->leases, s);
  return G_SOURCE_REMOVE;
}
static GdkContentProvider *transfer_prepare(GtkDragSource *controller, double x,
                                            double y, gpointer context) {
  (void)controller;
  (void)x;
  (void)y;
  TransferSource *s = context;
  if (s->retired || !s->provider || !transfer_attached(s->hub, s->widget))
    return NULL;
  return g_object_ref(s->provider);
}
static void transfer_native_end(TransferSource *s, gboolean successful) {
  TransferSource *hold = transfer_source_ref(s);
  if (s->drag) {
    g_signal_handlers_disconnect_by_data(s->drag, s);
    g_clear_object(&s->drag);
  }
  s->dragging = FALSE;
  s->successful = successful;
  if (s->retired) {
    if (s->controller) {
      gtk_widget_remove_controller(s->widget,
                                   GTK_EVENT_CONTROLLER(s->controller));
      s->controller = NULL;
    }
    g_clear_object(&s->widget);
  }
  if (s->kind == 2 && successful && s->hub->host) {
    s->expiry = g_timeout_source_new_seconds(300);
    g_source_set_callback(s->expiry, transfer_lease_expire,
                          transfer_source_ref(s), transfer_source_unref);
    g_source_attach(s->expiry, s->hub->host->wake->context);
  } else if (s->leased) {
    if (s->kind == 2) {
      g_clear_object(&s->provider);
      transfer_source_files_clear(s);
      transfer_source_restage(s);
    }
    s->leased = FALSE;
    g_ptr_array_remove(s->hub->leases, s);
  }
  transfer_source_unref(hold);
}
static void transfer_native_finished(GdkDrag *drag, gpointer context) {
  transfer_native_end(context,
                      gdk_drag_get_selected_action(drag) == GDK_ACTION_COPY);
}
static void transfer_native_cancelled(GdkDrag *drag, GdkDragCancelReason reason,
                                      gpointer context) {
  (void)drag;
  (void)reason;
  transfer_native_end(context, FALSE);
}
static void transfer_drag_begin(GtkDragSource *controller, GdkDrag *drag,
                                gpointer context) {
  (void)controller;
  TransferSource *s = context;
  if (s->expiry) {
    GSource *timer = s->expiry;
    s->expiry = NULL;
    g_source_destroy(timer);
    g_source_unref(timer);
  }
  if (!s->leased) {
    s->leased = TRUE;
    g_ptr_array_add(s->hub->leases, transfer_source_ref(s));
  }
  s->dragging = TRUE;
  s->drag = g_object_ref(drag);
  g_signal_connect(drag, "dnd-finished", G_CALLBACK(transfer_native_finished),
                   s);
  g_signal_connect(drag, "cancel", G_CALLBACK(transfer_native_cancelled), s);
}
static void transfer_stage_worker(GTask *task, gpointer source, gpointer data,
                                  GCancellable *cancel) {
  (void)source;
  TransferSource *s = data;
  GError *error = NULL;
  char *dir = g_dir_make_tmp("eidos-transfer-XXXXXX", &error);
  if (!dir) {
    g_task_return_error(task, error);
    return;
  }
  size_t size;
  const uint8_t *body = g_bytes_get_data(s->body, &size);
  (void)size;
  uint32_t count = (uint32_t)interaction_get(body + 4, 4);
  size_t offset = 8;
  GString *uris = g_string_new(NULL);
  for (uint32_t i = 0; i < count && !error; i++) {
    size_t name_size = (size_t)interaction_get(body + offset, 4),
           bytes = (size_t)interaction_get(body + offset + 4, 8);
    offset += 12;
    char *name = g_strndup((const char *)body + offset, name_size);
    offset += name_size;
    char *directory = g_strdup_printf("%s/%u", dir, i);
    if (g_mkdir(directory, 0700) != 0) {
      g_set_error(&error, G_IO_ERROR, g_io_error_from_errno(errno),
                  "Cannot stage transfer");
      g_free(name);
      g_free(directory);
      break;
    }
    char *path = g_build_filename(directory, name, NULL);
    g_free(name);
    g_free(directory);
    GFile *file = g_file_new_for_path(path);
    GFileOutputStream *out =
        g_file_create(file, G_FILE_CREATE_PRIVATE, cancel, &error);
    if (out) {
      g_output_stream_write_all(G_OUTPUT_STREAM(out), body + offset, bytes,
                                NULL, cancel, &error);
      if (!error)
        g_output_stream_close(G_OUTPUT_STREAM(out), cancel, &error);
      g_object_unref(out);
    }
    if (!error) {
      char *uri = g_file_get_uri(file);
      g_string_append(uris, uri);
      g_string_append(uris, "\r\n");
      g_free(uri);
    }
    g_object_unref(file);
    g_free(path);
    offset += bytes;
  }
  s->directory = dir;
  if (error) {
    g_string_free(uris, TRUE);
    g_task_return_error(task, error);
  } else
    g_task_return_pointer(task, g_string_free(uris, FALSE), g_free);
}
static void transfer_stage_done(GObject *object, GAsyncResult *result,
                                gpointer context) {
  (void)object;
  TransferSource *s = context;
  GError *error = NULL;
  char *uris = g_task_propagate_pointer(G_TASK(result), &error);
  if (!s->retired && s->hub->host) {
    if (uris) {
      GBytes *bytes = g_bytes_new_take(uris, strlen(uris));
      uris = NULL;
      s->provider = gdk_content_provider_new_for_bytes("text/uri-list", bytes);
      g_bytes_unref(bytes);
      g_object_set_data_full(G_OBJECT(s->provider), "eidos-transfer-snapshot",
                             transfer_source_ref(s), transfer_source_unref);
    }
    transfer_emit(s->hub, s->id, s->revision, 0, 3, error ? 6 : 0, NULL);
  }
  g_free(uris);
  g_clear_error(&error);
  transfer_source_unref(s);
}
static void transfer_source_restage(TransferSource *s) {
  if (s->retired || !s->hub->host)
    return;
  GTask *task =
      g_task_new(NULL, s->cancel, transfer_stage_done, transfer_source_ref(s));
  g_task_set_task_data(task, s, NULL);
  g_task_set_return_on_cancel(task, FALSE);
  g_task_run_in_thread(task, transfer_stage_worker);
  g_object_unref(task);
}
static TransferTarget *transfer_target_ref(TransferTarget *t) {
  ++t->refs;
  return t;
}
static void transfer_target_unref(TransferTarget *t) {
  if (!--t->refs) {
    g_clear_object(&t->widget);
    transfer_hub_unref(t->hub);
    g_free(t);
  }
}
static void transfer_target_retire(gpointer context) {
  TransferTarget *t = context;
  t->retired = TRUE;
  if (t->load)
    g_cancellable_cancel(t->load->cancel);
  g_signal_handlers_disconnect_by_data(t->controller, t);
  gtk_widget_remove_controller(t->widget, GTK_EVENT_CONTROLLER(t->controller));
  g_clear_object(&t->widget);
  transfer_target_unref(t);
}
static void transfer_load_finish(TransferLoad *load) {
  TransferTarget *t = load->target;
  TransferHub *hub = t->hub;
  gboolean current = !t->retired && hub->host && t->load == load;
  gboolean queued = FALSE;
  if (current) {
    GByteArray *body = load->error ? NULL : load->result;
    if (body)
      load->result = NULL;
    transfer_emit(hub, t->id, t->revision, load->serial, load->error ? 2 : 1,
                  load->error, body);
    TransferEvent *event = g_queue_peek_tail(&hub->events);
    if (event) {
      event->reservation = load->charge;
      queued = TRUE;
    }
  }
  gdk_drop_finish(load->drop, current && !load->error ? GDK_ACTION_COPY : 0);
  if (t->load == load)
    t->load = NULL;
  hub->loads--;
  if (!queued)
    hub->retained -= load->charge;
  g_clear_object(&load->stream);
  g_clear_object(&load->drop);
  g_clear_object(&load->cancel);
  if (load->result)
    g_byte_array_unref(load->result);
  transfer_target_unref(t);
  g_free(load);
}
static gboolean transfer_read_stream(GInputStream *stream, GByteArray *out,
                                     size_t maximum, GCancellable *cancel,
                                     uint32_t *error) {
  uint8_t bytes[16384];
  GError *native = NULL;
  for (;;) {
    if (g_cancellable_is_cancelled(cancel)) {
      *error = 5;
      return FALSE;
    }
    gssize count = g_input_stream_read(
        stream, bytes, MIN(sizeof(bytes), maximum - out->len + 1), cancel,
        &native);
    if (count < 0) {
      *error =
          g_error_matches(native, G_IO_ERROR, G_IO_ERROR_CANCELLED) ? 5 : 6;
      g_clear_error(&native);
      return FALSE;
    }
    if (!count)
      return TRUE;
    if ((size_t)count > maximum - out->len) {
      *error = 4;
      return FALSE;
    }
    g_byte_array_append(out, bytes, (guint)count);
  }
}
static void transfer_load_worker(GTask *task, gpointer source, gpointer context,
                                 GCancellable *cancel) {
  (void)source;
  TransferLoad *load = context;
  TransferTarget *t = load->target;
  GByteArray *input = g_byte_array_sized_new(
      (guint)(load->kind == 1 ? MIN(t->max_bytes, 1024u * 1024u) + 44 : 65537));
  size_t limit =
      load->kind == 1 ? MIN((size_t)t->max_bytes, 1024u * 1024u) : 65536;
  if (!transfer_read_stream(load->stream, input, limit, cancel, &load->error))
    goto done;
  load->result = load->kind == 2
                     ? g_byte_array_sized_new((guint)t->max_bytes + 32 + 8 +
                                              16 * (12 + 255))
                     : g_byte_array_new();
  transfer_append(load->result, load->kind, 4);
  if (load->kind == 1) {
    if (memchr(input->data, 0, input->len) ||
        !g_utf8_validate((char *)input->data, input->len, NULL)) {
      load->error = 3;
      goto done;
    }
    g_byte_array_unref(load->result);
    load->result = input;
    input = g_byte_array_new();
    uint8_t header[12];
    interaction_put(header, 1, 4);
    interaction_put(header + 4, 1, 4);
    interaction_put(header + 8, load->result->len, 4);
    g_byte_array_prepend(load->result, header, 12);
  } else {
    if (memchr(input->data, 0, input->len) ||
        !g_utf8_validate((char *)input->data, input->len, NULL)) {
      load->error = 3;
      goto done;
    }
    g_byte_array_append(input, (const uint8_t *)"", 1);
    char **uris = g_uri_list_extract_uris((char *)input->data);
    guint count = g_strv_length(uris);
    size_t total = 0;
    if (!count || count > t->max_files) {
      load->error = 4;
      g_strfreev(uris);
      goto done;
    }
    transfer_append(load->result, count, 4);
    for (guint i = 0; i < count && !load->error; i++) {
      GFile *file = g_file_new_for_uri(uris[i]);
      if (!g_file_is_native(file)) {
        load->error = 1;
        g_object_unref(file);
        break;
      }
      char *name = g_file_get_basename(file);
      size_t name_size = name ? strlen(name) : 0;
      if (!transfer_name((const uint8_t *)name, name_size, FALSE)) {
        load->error = 3;
        g_free(name);
        g_object_unref(file);
        break;
      }
      char *path = g_file_get_path(file);
      g_object_unref(file);
      int descriptor =
          path ? open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK)
               : -1;
      g_free(path);
      struct stat info;
      if (descriptor < 0) {
        load->error = errno == ELOOP ? 1 : 6;
        g_free(name);
        break;
      }
      if (fstat(descriptor, &info) != 0 || !S_ISREG(info.st_mode)) {
        close(descriptor);
        load->error = 1;
        g_free(name);
        break;
      }
      transfer_append(load->result, name_size, 4);
      size_t length_offset = load->result->len;
      transfer_append(load->result, 0, 8);
      g_byte_array_append(load->result, (uint8_t *)name, name_size);
      size_t start = load->result->len;
      uint8_t chunk[16384];
      for (;;) {
        if (g_cancellable_is_cancelled(cancel)) {
          load->error = 5;
          break;
        }
        size_t remaining =
            (size_t)t->max_bytes - total - (load->result->len - start);
        ssize_t count =
            read(descriptor, chunk, MIN(sizeof(chunk), remaining + 1));
        if (count < 0) {
          if (errno == EINTR)
            continue;
          load->error = 6;
          break;
        }
        if (!count)
          break;
        if ((size_t)count > remaining) {
          load->error = 4;
          break;
        }
        g_byte_array_append(load->result, chunk, (guint)count);
      }
      close(descriptor);
      if (!load->error) {
        size_t bytes = load->result->len - start;
        interaction_put(load->result->data + length_offset, bytes, 8);
        total += bytes;
      }
      g_free(name);
    }
    g_strfreev(uris);
  }
done:
  g_byte_array_unref(input);
  g_task_return_boolean(task, TRUE);
}
static void transfer_load_done(GObject *source, GAsyncResult *result,
                               gpointer data) {
  (void)source;
  (void)result;
  transfer_load_finish(data);
}
static void transfer_stream_ready(GObject *object, GAsyncResult *result,
                                  gpointer data) {
  TransferLoad *load = data;
  GError *error = NULL;
  const char *mime = NULL;
  load->stream = gdk_drop_read_finish(GDK_DROP(object), result, &mime, &error);
  if (!load->stream) {
    load->error =
        g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED) ? 5 : 6;
    g_clear_error(&error);
    transfer_load_finish(load);
    return;
  }
  GTask *task = g_task_new(NULL, load->cancel, transfer_load_done, load);
  g_task_set_task_data(task, load, NULL);
  g_task_set_return_on_cancel(task, FALSE);
  g_task_run_in_thread(task, transfer_load_worker);
  g_object_unref(task);
}
static gboolean transfer_accept(GtkDropTargetAsync *controller, GdkDrop *drop,
                                gpointer data) {
  (void)controller;
  TransferTarget *t = data;
  GdkContentFormats *formats = gdk_drop_get_formats(drop);
  return !t->retired && transfer_attached(t->hub, t->widget) &&
         (gdk_drop_get_actions(drop) & GDK_ACTION_COPY) &&
         (((t->kinds & 2) &&
           gdk_content_formats_contain_mime_type(formats, "text/uri-list")) ||
          ((t->kinds & 1) &&
           (gdk_content_formats_contain_mime_type(formats,
                                                  "text/plain;charset=utf-8") ||
            gdk_content_formats_contain_mime_type(formats, "text/plain"))));
}
static GdkDragAction transfer_motion(GtkDropTargetAsync *controller,
                                     GdkDrop *drop, double x, double y,
                                     gpointer data) {
  (void)x;
  (void)y;
  return transfer_accept(controller, drop, data) ? GDK_ACTION_COPY : 0;
}
static gboolean transfer_drop(GtkDropTargetAsync *controller, GdkDrop *drop,
                              double x, double y, gpointer data) {
  (void)x;
  (void)y;
  TransferTarget *t = data;
  TransferHub *hub = t->hub;
  if (!transfer_accept(controller, drop, data))
    return FALSE;
  uint64_t serial = ++hub->serial;
  if (!serial)
    return FALSE;
  if (t->load) {
    g_cancellable_cancel(t->load->cancel);
    t->load = NULL;
  }
  size_t charge = (size_t)t->max_bytes + 70000;
  if (hub->loads >= 16 || charge > TRANSFER_BUDGET - hub->retained) {
    transfer_emit(hub, t->id, t->revision, serial, 2, 7, NULL);
    return FALSE;
  }
  TransferLoad *load = g_new0(TransferLoad, 1);
  load->target = transfer_target_ref(t);
  load->serial = serial;
  load->drop = g_object_ref(drop);
  load->cancel = g_cancellable_new();
  load->kind =
      (t->kinds & 2) && gdk_content_formats_contain_mime_type(
                            gdk_drop_get_formats(drop), "text/uri-list")
          ? 2
          : 1;
  t->load = load;
  load->charge = charge;
  hub->loads++;
  hub->retained += charge;
  transfer_emit(hub, t->id, t->revision, serial, 0, 0, NULL);
  static const char *files[] = {"text/uri-list", NULL};
  static const char *text[] = {"text/plain;charset=utf-8", "text/plain", NULL};
  gdk_drop_read_async(drop, load->kind == 2 ? files : text, G_PRIORITY_DEFAULT,
                      load->cancel, transfer_stream_ready, load);
  return TRUE;
}
static gboolean transfers_deliver(gpointer data) {
  TransferHub *hub = data;
  GSource *source = hub->delivery;
  hub->delivery = NULL;
  g_source_unref(source);
  if (!hub->host || hub->host->applying || hub->host->settling)
    return G_SOURCE_REMOVE;
  while (hub->host && !g_queue_is_empty(&hub->events)) {
    TransferEvent *e = g_queue_pop_head(&hub->events);
    uint64_t revision = 0;
    if (e->state == 3) {
      TransferSource *s =
          g_hash_table_lookup(hub->sources, GUINT_TO_POINTER(e->id));
      if (s)
        revision = s->revision;
    } else {
      TransferTarget *t =
          g_hash_table_lookup(hub->targets, GUINT_TO_POINTER(e->id));
      if (t)
        revision = t->revision;
    }
    if (e->state >= 3 || revision == e->revision) {
      size_t size;
      const uint8_t *bytes = g_bytes_get_data(e->bytes, &size);
      int result = eidos_ui_transfer(hub->host->app, (EidosBytes){bytes, size});
      if (hub->host) {
        check(hub->host, result);
        if (hub->host)
          schedule(hub->host);
      }
    }
    transfer_event_free(e);
  }
  return G_SOURCE_REMOVE;
}
static void transfers_unref_callback(gpointer data) {
  transfer_hub_unref(data);
}
static void transfers_schedule(TransferHub *hub) {
  if (!hub || !hub->host || hub->delivery || g_queue_is_empty(&hub->events) ||
      hub->host->applying || hub->host->settling)
    return;
  hub->delivery = g_idle_source_new();
  g_source_set_callback(hub->delivery, transfers_deliver, transfer_hub_ref(hub),
                        transfers_unref_callback);
  g_source_attach(hub->delivery, hub->host->wake->context);
}
static TransferHub *transfers_create(EidosHost *host) {
  TransferHub *hub = g_new0(TransferHub, 1);
  hub->host = host;
  hub->refs = 1;
  hub->sources = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL,
                                       transfer_source_retire);
  hub->targets = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL,
                                       transfer_target_retire);
  hub->leases = g_ptr_array_new_with_free_func(transfer_source_unref);
  return hub;
}
static void transfers_command(TransferHub *hub, const EidosCommand *c) {
  if (c->op == 28 || c->op == 29) {
    if (c->text.len)
      g_error("Invalid transfer removal");
    g_hash_table_remove(c->op == 28 ? hub->sources : hub->targets,
                        GUINT_TO_POINTER(c->id));
    return;
  }
  Node *n = g_hash_table_lookup(hub->host->nodes, GUINT_TO_POINTER(c->id));
  if (!n || c->index != 1 || !c->text.data || c->text.len < 8)
    g_error("Invalid transfer registration");
  uint64_t revision = interaction_get(c->text.data, 8);
  if (!revision)
    g_error("Invalid transfer revision");
  if (n->kind == EIDOS_UI_INPUT || n->kind == EIDOS_UI_SEARCH_FIELD || n->kind == EIDOS_UI_NUMBER_FIELD || n->kind == EIDOS_UI_SECURE_INPUT ||
      n->kind == EIDOS_UI_OTP_INPUT || n->kind == EIDOS_UI_OTP_DISPLAY) {
    transfer_emit(hub, c->id, revision, 0, c->op == 26 ? 3 : 4, 1, NULL);
    return;
  }
  if (c->op == 26) {
    uint32_t kind = 0;
    if (c->text.len > TRANSFER_LIMIT + 4300 ||
        !transfer_body(c->text.data + 8, c->text.len - 8, &kind))
      g_error("Invalid transfer source");
    TransferSource *previous =
        g_hash_table_lookup(hub->sources, GUINT_TO_POINTER(c->id));
    if (previous && previous->revision >= revision)
      g_error("Stale transfer source");
    g_hash_table_remove(hub->sources, GUINT_TO_POINTER(c->id));
    size_t charge = c->text.len - 8 + (kind == 1 ? c->text.len : 65536);
    if (charge > TRANSFER_BUDGET - hub->retained) {
      transfer_emit(hub, c->id, revision, 0, 3, 7, NULL);
      return;
    }
    TransferSource *s = g_new0(TransferSource, 1);
    s->hub = transfer_hub_ref(hub);
    s->refs = 1;
    s->id = c->id;
    s->revision = revision;
    s->kind = kind;
    s->widget = g_object_ref(n->widget);
    s->body = g_bytes_new(c->text.data + 8, c->text.len - 8);
    s->cancel = g_cancellable_new();
    s->charge = charge;
    hub->retained += charge;
    s->controller = gtk_drag_source_new();
    gtk_drag_source_set_actions(s->controller, GDK_ACTION_COPY);
    g_signal_connect(s->controller, "prepare", G_CALLBACK(transfer_prepare), s);
    g_signal_connect(s->controller, "drag-begin",
                     G_CALLBACK(transfer_drag_begin), s);
    gtk_widget_add_controller(n->widget, GTK_EVENT_CONTROLLER(s->controller));
    g_hash_table_insert(hub->sources, GUINT_TO_POINTER(s->id), s);
    if (kind == 1) {
      GValue value = G_VALUE_INIT;
      g_value_init(&value, G_TYPE_STRING);
      g_value_take_string(
          &value, g_strndup((const char *)c->text.data + 20, c->text.len - 20));
      s->provider = gdk_content_provider_new_for_value(&value);
      g_value_unset(&value);
      g_object_set_data_full(G_OBJECT(s->provider), "eidos-transfer-snapshot",
                             transfer_source_ref(s), transfer_source_unref);
      transfer_emit(hub, s->id, revision, 0, 3, 0, NULL);
    } else {
      GTask *task = g_task_new(NULL, s->cancel, transfer_stage_done,
                               transfer_source_ref(s));
      g_task_set_task_data(task, s, NULL);
      g_task_set_return_on_cancel(task, FALSE);
      g_task_run_in_thread(task, transfer_stage_worker);
      g_object_unref(task);
    }
  } else {
    if (c->text.len != 24)
      g_error("Invalid transfer target");
    uint32_t kinds = (uint32_t)interaction_get(c->text.data + 8, 4),
             files = (uint32_t)interaction_get(c->text.data + 12, 4);
    uint64_t maximum = interaction_get(c->text.data + 16, 8);
    if (!kinds || (kinds & ~3u) || !files || files > 16 || !maximum ||
        maximum > TRANSFER_LIMIT)
      g_error("Invalid transfer target options");
    TransferTarget *old =
        g_hash_table_lookup(hub->targets, GUINT_TO_POINTER(c->id));
    if (old && old->revision >= revision)
      g_error("Stale transfer target");
    g_hash_table_remove(hub->targets, GUINT_TO_POINTER(c->id));
    TransferTarget *t = g_new0(TransferTarget, 1);
    t->hub = transfer_hub_ref(hub);
    t->refs = 1;
    t->id = c->id;
    t->revision = revision;
    t->kinds = kinds;
    t->max_files = files;
    t->max_bytes = maximum;
    t->widget = g_object_ref(n->widget);
    GdkContentFormatsBuilder *builder = gdk_content_formats_builder_new();
    if (kinds & 1) {
      gdk_content_formats_builder_add_mime_type(builder,
                                                "text/plain;charset=utf-8");
      gdk_content_formats_builder_add_mime_type(builder, "text/plain");
    }
    if (kinds & 2)
      gdk_content_formats_builder_add_mime_type(builder, "text/uri-list");
    GdkContentFormats *formats =
        gdk_content_formats_builder_free_to_formats(builder);
    t->controller = gtk_drop_target_async_new(formats, GDK_ACTION_COPY);
    g_signal_connect(t->controller, "accept", G_CALLBACK(transfer_accept), t);
    g_signal_connect(t->controller, "drag-enter", G_CALLBACK(transfer_motion),
                     t);
    g_signal_connect(t->controller, "drag-motion", G_CALLBACK(transfer_motion),
                     t);
    g_signal_connect(t->controller, "drop", G_CALLBACK(transfer_drop), t);
    gtk_widget_add_controller(n->widget, GTK_EVENT_CONTROLLER(t->controller));
    g_hash_table_insert(hub->targets, GUINT_TO_POINTER(t->id), t);
    transfer_emit(hub, t->id, revision, 0, 4, 0, NULL);
  }
}
static void transfers_remove(TransferHub *hub, uint32_t id) {
  if (hub) {
    g_hash_table_remove(hub->sources, GUINT_TO_POINTER(id));
    g_hash_table_remove(hub->targets, GUINT_TO_POINTER(id));
  }
}
static void transfers_close(TransferHub *hub) {
  if (!hub)
    return;
  hub->host = NULL;
  if (hub->delivery) {
    g_source_destroy(hub->delivery);
    g_source_unref(hub->delivery);
    hub->delivery = NULL;
  }
  g_hash_table_unref(hub->targets);
  g_hash_table_unref(hub->sources);
  for (guint i = 0; i < hub->leases->len; i++) {
    TransferSource *s = g_ptr_array_index(hub->leases, i);
    if (s->drag) {
      g_signal_handlers_disconnect_by_data(s->drag, s);
      gdk_drag_drop_done(s->drag, FALSE);
      g_clear_object(&s->drag);
    }
    if (s->controller) {
      gtk_widget_remove_controller(s->widget,
                                   GTK_EVENT_CONTROLLER(s->controller));
      s->controller = NULL;
    }
    g_clear_object(&s->widget);
    if (s->expiry) {
      GSource *timer = s->expiry;
      s->expiry = NULL;
      g_source_destroy(timer);
      g_source_unref(timer);
    }
  }
  g_ptr_array_unref(hub->leases);
  g_queue_clear_full(&hub->events, transfer_event_free);
  transfer_hub_unref(hub);
}
