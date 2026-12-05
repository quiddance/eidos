#pragma once
#include <gio/gio.h>
#include <glib/gstdio.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

/* Requests own their operands and keep only a cancellable reference to the host. */
typedef struct EidosServiceRequest EidosServiceRequest;
typedef struct {
  gint references;
  EidosUi *app;
  GdkDisplay *display;
  GMainContext *context;
  GHashTable *requests;
  GQueue preferences;
  gboolean preference_active;
  EidosServiceRequest *file_request;
  GtkWindow *(*window)(void *);
  char *identifier;
  void (*notify)(void *);
  gboolean (*ready)(void *);
  void *notify_context;
} EidosServices;
struct EidosServiceRequest {
  EidosServices *services;
  uint32_t id, kind;
  char *text, *value;
  gboolean valid;
  GCancellable *cancel;
  guint source_id;
  gboolean working, reply_pending;
  uint32_t status;
  GBytes *result, *operand;
  GtkNativeDialog *dialog;
  GtkWindow *prompt;
  GtkWindow *presentation_owner;
  char *prompt_text[4];
  GFile *file;
  uint32_t maximum;
};
static EidosServices *services_ref(EidosServices *s) {
  g_atomic_int_inc(&s->references);
  return s;
}
static void services_unref(EidosServices *s) {
  if (g_atomic_int_dec_and_test(&s->references)) {
    g_hash_table_unref(s->requests);
    g_clear_object(&s->display);
    g_main_context_unref(s->context);
    g_free(s->identifier);
    g_free(s);
  }
}
static void service_presentation_release(EidosServiceRequest *r);
static void service_prompt_cancel(EidosServiceRequest *r);
static void service_request_free(gpointer pointer) {
  EidosServiceRequest *r = pointer;
  if (r->reply_pending) return;
  if (r->services->file_request == r) r->services->file_request = NULL;
  g_hash_table_remove(r->services->requests, GUINT_TO_POINTER(r->id));
  g_object_unref(r->cancel);
  g_clear_pointer(&r->result, g_bytes_unref);
  g_clear_pointer(&r->operand, g_bytes_unref);
  g_clear_object(&r->file);
  g_clear_object(&r->dialog);
  service_presentation_release(r);
  for (unsigned i = 0; i < 4; ++i) g_free(r->prompt_text[i]);
  g_free(r->text);
  g_free(r->value);
  services_unref(r->services);
  g_free(r);
}
static gboolean service_deliver(gpointer pointer) {
  EidosServiceRequest *r = pointer;
  EidosServices *s = r->services;
  if (s->app && !s->ready(s->notify_context)) return G_SOURCE_CONTINUE;
  r->source_id = 0;
  r->reply_pending = FALSE;
  if (s->app && !g_cancellable_is_cancelled(r->cancel)) {
    gsize length;
    const void *bytes = g_bytes_get_data(r->result, &length);
    EidosBytes result = {(const uint8_t *)bytes, length};
    if (!eidos_ui_service_result(s->app, r->id, r->status, result))
      g_warning("Eidos system service result rejected");
    if (s->app) s->notify(s->notify_context);
  }
  service_request_free(r);
  return G_SOURCE_REMOVE;
}
static void service_reply_schedule(EidosServiceRequest *r) {
  if (r->working || !r->services->app || g_cancellable_is_cancelled(r->cancel)) return;
  r->reply_pending = TRUE;
  GSource *source = g_idle_source_new();
  g_source_set_callback(source, service_deliver, r, NULL);
  r->source_id = g_source_attach(source, r->services->context);
  g_source_unref(source);
}
static void service_result(EidosServiceRequest *r, uint32_t status,
                           const void *bytes, size_t length) {
  GBytes *result = g_bytes_new(bytes, length);
  g_clear_pointer(&r->result, g_bytes_unref);
  r->result = result;
  r->status = status;
  service_reply_schedule(r);
}
static void service_error(EidosServiceRequest *r, GError *error) {
  uint32_t status = 7;
  if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) status = 2;
  else if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED) ||
           g_error_matches(error, G_FILE_ERROR, G_FILE_ERROR_ACCES)) status = 4;
  else if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED)) status = 3;
  const char *message = error ? error->message : "Native operation failed";
  service_result(r, status, message, strlen(message));
  g_clear_error(&error);
}
static gboolean service_key(const char *key) {
  size_t size = strlen(key);
  if (!size || size > 128) return FALSE;
  for (size_t i = 0; i < size; i++)
    if (!(g_ascii_isalnum(key[i]) || key[i] == '.' || key[i] == '_' || key[i] == '-'))
      return FALSE;
  return TRUE;
}
static void service_clipboard_done(GObject *object, GAsyncResult *result, gpointer pointer) {
  EidosServiceRequest *r = pointer;
  GError *error = NULL;
  char *value = gdk_clipboard_read_text_finish(GDK_CLIPBOARD(object), result, &error);
  if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED)) {
    g_clear_error(&error);
    service_result(r, EIDOS_SERVICE_ABSENT, NULL, 0);
  } else if (error) service_error(r, error);
  else if (!value) service_result(r, EIDOS_SERVICE_ABSENT, NULL, 0);
  else if (strlen(value) > 1048576 || !g_utf8_validate(value, -1, NULL))
    service_result(r, EIDOS_SERVICE_FAILED, "Invalid clipboard text", 22);
  else service_result(r, EIDOS_SERVICE_OK, value, strlen(value));
  g_free(value);
  service_request_free(r);
}
static void service_url_done(GObject *object, GAsyncResult *result, gpointer pointer) {
  (void)object;
  EidosServiceRequest *r = pointer;
  GError *error = NULL;
  if (g_app_info_launch_default_for_uri_finish(result, &error))
    service_result(r, EIDOS_SERVICE_OK, NULL, 0);
  else service_error(r, error);
  service_request_free(r);
}
static void service_preference(EidosServiceRequest *r) {
  GError *error = NULL;
  char *directory = g_build_filename(g_get_user_config_dir(), r->services->identifier, NULL);
  char *path = g_build_filename(directory, "preferences.ini", NULL);
  GKeyFile *file = g_key_file_new();
  char *lock_path = g_build_filename(directory, "preferences.lock", NULL);
  int lock_fd = -1;
  if (g_mkdir_with_parents(directory, 0700) != 0 ||
      (lock_fd = g_open(lock_path, O_CREAT | O_RDWR, 0600)) < 0 ||
      fcntl(lock_fd, F_SETFD, FD_CLOEXEC) != 0 ||
      flock(lock_fd, LOCK_EX) != 0) {
    g_set_error(&error, G_FILE_ERROR, g_file_error_from_errno(errno),
                "Cannot lock application preferences");
    goto done;
  }
  if (g_cancellable_is_cancelled(r->cancel)) goto done;
  gboolean exists = g_key_file_load_from_file(file, path, G_KEY_FILE_KEEP_COMMENTS, &error);
  if (!exists && !g_error_matches(error, G_FILE_ERROR, G_FILE_ERROR_NOENT)) goto done;
  g_clear_error(&error);
  if (r->kind == EIDOS_SERVICE_READ_PREFERENCE) {
    char *value = g_key_file_get_string(file, "preferences", r->text, &error);
    if (g_error_matches(error, G_KEY_FILE_ERROR, G_KEY_FILE_ERROR_KEY_NOT_FOUND) ||
        g_error_matches(error, G_KEY_FILE_ERROR, G_KEY_FILE_ERROR_GROUP_NOT_FOUND)) {
      g_clear_error(&error);
      service_result(r, EIDOS_SERVICE_ABSENT, NULL, 0);
    } else if (value) {
      if (strlen(value) > 65536 || !g_utf8_validate(value, -1, NULL))
        service_result(r, EIDOS_SERVICE_FAILED, "Invalid preference value", 24);
      else service_result(r, EIDOS_SERVICE_OK, value, strlen(value));
    }
    g_free(value);
  } else {
    if (r->kind == EIDOS_SERVICE_WRITE_PREFERENCE) g_key_file_set_string(file, "preferences", r->text, r->value);
    else if (!g_key_file_has_key(file, "preferences", r->text, NULL)) {
      service_result(r, EIDOS_SERVICE_OK, NULL, 0);
      goto done;
    } else g_key_file_remove_key(file, "preferences", r->text, NULL);
    if (g_mkdir_with_parents(directory, 0700) != 0) {
      g_set_error(&error, G_FILE_ERROR, g_file_error_from_errno(errno),
                  "Cannot create application preferences directory");
      goto done;
    }
    gsize size = 0;
    char *data = g_key_file_to_data(file, &size, &error);
    if (data && g_file_set_contents_full(path, data, size,
        G_FILE_SET_CONTENTS_CONSISTENT | G_FILE_SET_CONTENTS_DURABLE, 0600, &error))
      service_result(r, EIDOS_SERVICE_OK, NULL, 0);
    g_free(data);
  }
done:
  if (lock_fd >= 0) close(lock_fd);
  g_free(lock_path);
  if (error) service_error(r, error);
  g_key_file_unref(file);
  g_free(path);
  g_free(directory);
}
static void service_preference_next(EidosServices *s);
static void service_preference_worker(GTask *task, gpointer source,
                                      gpointer task_data, GCancellable *cancel) {
  (void)source;
  EidosServiceRequest *r = task_data;
  if (!g_cancellable_is_cancelled(cancel)) service_preference(r);
  g_task_return_boolean(task, TRUE);
}
static void service_preference_done(GObject *object, GAsyncResult *result, gpointer pointer) {
  (void)object;
  (void)result;
  EidosServiceRequest *r = pointer;
  EidosServices *s = services_ref(r->services);
  r->working = FALSE;
  if (r->result) {
    gsize length;
    const void *bytes = g_bytes_get_data(r->result, &length);
    service_result(r, r->status, bytes, length);
  }
  s->preference_active = FALSE;
  service_request_free(r);
  service_preference_next(s);
  services_unref(s);
}
static void service_preference_next(EidosServices *s) {
  if (!s->app || s->preference_active) return;
  EidosServiceRequest *r;
  while ((r = g_queue_pop_head(&s->preferences))) {
    if (g_cancellable_is_cancelled(r->cancel)) { service_request_free(r); continue; }
    s->preference_active = TRUE;
    r->working = TRUE;
    g_main_context_push_thread_default(s->context);
    GTask *task = g_task_new(NULL, r->cancel, service_preference_done, r);
    g_task_set_task_data(task, r, NULL);
    g_task_set_return_on_cancel(task, FALSE);
    g_task_run_in_thread(task, service_preference_worker);
    g_object_unref(task);
    g_main_context_pop_thread_default(s->context);
    return;
  }
}
#include "dialogs.h"
#include "file_dialogs.h"
static gboolean service_execute(gpointer pointer) {
  EidosServiceRequest *r = pointer;
  EidosServices *s = r->services;
  if (s->app && !s->ready(s->notify_context)) return G_SOURCE_CONTINUE;
  r->source_id = 0;
  if (!s->app || g_cancellable_is_cancelled(r->cancel)) goto done;
  if (!r->valid || (r->kind >= EIDOS_SERVICE_READ_PREFERENCE && r->kind <= EIDOS_SERVICE_REMOVE_PREFERENCE && !service_key(r->text))) {
    service_result(r, EIDOS_SERVICE_INVALID_INPUT, "Invalid service input", 21);
    goto done;
  }
  if (r->kind == EIDOS_SERVICE_CAPABILITIES) {
    uint8_t caps[8] = {0};
    caps[0] = (1u << 3) | (1u << 4) | (1u << 5) | (1u << 6);
    if (s->display) caps[0] |= (1u << 1) | (1u << 2);
    if (s->display) { caps[0] |= (1u << 7); caps[1] |= 7; }
    service_result(r, EIDOS_SERVICE_OK, caps, sizeof(caps));
  } else if (r->kind == EIDOS_SERVICE_READ_CLIPBOARD_TEXT || r->kind == EIDOS_SERVICE_WRITE_CLIPBOARD_TEXT) {
    if (!s->display) service_result(r, EIDOS_SERVICE_UNAVAILABLE, "Clipboard unavailable", 21);
    else if (r->kind == EIDOS_SERVICE_READ_CLIPBOARD_TEXT) {
      g_main_context_push_thread_default(s->context);
      gdk_clipboard_read_text_async(gdk_display_get_clipboard(s->display), r->cancel,
                                    service_clipboard_done, r);
      g_main_context_pop_thread_default(s->context);
      return G_SOURCE_REMOVE;
    } else {
      gdk_clipboard_set_text(gdk_display_get_clipboard(s->display), r->text);
      service_result(r, EIDOS_SERVICE_OK, NULL, 0);
    }
  } else if (r->kind == EIDOS_SERVICE_OPEN_URL) {
    GError *error = NULL;
    GUri *uri = g_uri_parse(r->text, G_URI_FLAGS_NONE, &error);
    gboolean valid = uri && g_uri_get_scheme(uri);
    for (const char *p = r->text; valid && *p; p = g_utf8_next_char(p)) {
      gunichar character = g_utf8_get_char(p);
      if (g_unichar_iscntrl(character) || g_unichar_isspace(character)) valid = FALSE;
    }
    if (uri) g_uri_unref(uri);
    g_clear_error(&error);
    if (!valid) service_result(r, EIDOS_SERVICE_INVALID_INPUT, "Invalid absolute URL", 20);
    else {
      GAppLaunchContext *context = s->display ?
          G_APP_LAUNCH_CONTEXT(gdk_display_get_app_launch_context(s->display)) :
          g_app_launch_context_new();
      g_main_context_push_thread_default(s->context);
      g_app_info_launch_default_for_uri_async(r->text, context, r->cancel,
                                              service_url_done, r);
      g_main_context_pop_thread_default(s->context);
      g_object_unref(context);
      return G_SOURCE_REMOVE;
    }
  } else if (r->kind == 9 || r->kind == 10) {
    if (service_prompt_begin(r)) return G_SOURCE_REMOVE;
  } else if (r->kind == EIDOS_SERVICE_OPEN_FILE || r->kind == EIDOS_SERVICE_EXPORT_FILE) {
    if (service_file_begin(r)) return G_SOURCE_REMOVE;
  } else if (r->kind <= EIDOS_SERVICE_REMOVE_PREFERENCE) {
    g_queue_push_tail(&s->preferences, r);
    service_preference_next(s);
    return G_SOURCE_REMOVE;
  }
  else service_result(r, EIDOS_SERVICE_UNSUPPORTED, "Unsupported service", 19);
done:
  service_request_free(r);
  return G_SOURCE_REMOVE;
}
static gboolean service_string(EidosBytes bytes, size_t limit) {
  return bytes.len <= limit && (!bytes.len || (bytes.data &&
      !memchr(bytes.data, 0, bytes.len) &&
      g_utf8_validate((const char *)bytes.data, bytes.len, NULL)));
}
static void services_command(EidosServices *s, const EidosCommand *c) {
  EidosServiceRequest *previous = g_hash_table_lookup(s->requests, GUINT_TO_POINTER(c->id));
  if (c->op == EIDOS_SERVICE_CANCEL) {
    if (previous) {
      g_cancellable_cancel(previous->cancel);
      if (previous->prompt) service_prompt_cancel(previous);
      else service_file_cancel(previous);
    }
    return;
  }
  if (previous) return;
  EidosServiceRequest *r = g_new0(EidosServiceRequest, 1);
  r->services = services_ref(s);
  r->id = c->id;
  r->kind = c->kind;
  r->cancel = g_cancellable_new();
  if (c->kind == 9 || c->kind == 10) {
    r->valid = service_prompt_decode(r, c->text) && c->label.len == 0;
  } else if (c->kind == EIDOS_SERVICE_OPEN_FILE || c->kind == EIDOS_SERVICE_EXPORT_FILE) {
    r->valid = service_file_decode(r, c->text) && c->label.len == 0;
  } else {
  size_t limit = c->kind == EIDOS_SERVICE_WRITE_CLIPBOARD_TEXT ? 1048576 : c->kind == EIDOS_SERVICE_OPEN_URL ? 8192 : 128;
  r->valid = service_string(c->text, limit) && service_string(c->label, 65536);
  r->text = r->valid ? g_strndup((const char *)c->text.data, c->text.len) : g_strdup("");
  r->value = r->valid ? g_strndup((const char *)c->label.data, c->label.len) : g_strdup("");
  }
  if (!r->text) r->text = g_strdup("");
  if (!r->value) r->value = g_strdup("");
  g_hash_table_insert(s->requests, GUINT_TO_POINTER(r->id), r);
  GSource *source = g_idle_source_new();
  g_source_set_callback(source, service_execute, r, NULL);
  r->source_id = g_source_attach(source, s->context);
  g_source_unref(source);
}
static EidosServices *services_create(EidosUi *app, GdkDisplay *display,
                                      GMainContext *context, void (*notify)(void *),
                                      gboolean (*ready)(void *), GtkWindow *(*window)(void *), void *owner) {
  EidosServices *s = g_new0(EidosServices, 1);
  s->references = 1;
  s->app = app;
  s->display = display ? g_object_ref(display) : NULL;
  s->context = g_main_context_ref(context);
  s->requests = g_hash_table_new(g_direct_hash, g_direct_equal);
  EidosBytes id = eidos_ui_identifier(app);
  s->identifier = g_strndup((const char *)id.data, id.len);
  s->notify = notify;
  s->ready = ready;
  s->window = window;
  s->notify_context = owner;
  return s;
}
static void services_close(EidosServices *s) {
  if (!s) return;
  s->app = NULL;
  GList *requests = g_hash_table_get_values(s->requests);
  for (GList *item = requests; item; item = item->next) {
    EidosServiceRequest *r = item->data;
    g_cancellable_cancel(r->cancel);
    if (r->prompt) { service_prompt_cancel(r); continue; }
    if (r->dialog) { service_file_cancel(r); continue; }
    if (r->source_id) {
      GSource *source = g_main_context_find_source_by_id(s->context, r->source_id);
      if (source) g_source_destroy(source);
      r->reply_pending = FALSE;
      service_request_free(r);
    }
  }
  g_list_free(requests);
  EidosServiceRequest *queued;
  while ((queued = g_queue_pop_head(&s->preferences))) service_request_free(queued);
  services_unref(s);
}
