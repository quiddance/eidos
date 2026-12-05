#pragma once
#define EIDOS_FILE_LIMIT (16u * 1024u * 1024u)
static void file_result(EidosServiceRequest *r, uint32_t status, const char *message) {
  service_result(r, status, message, strlen(message));
}
static uint32_t file_u32(const uint8_t *bytes) {
  return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 |
         (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}
static gboolean file_selected_name(const char *name) {
  size_t size = strlen(name);
  return size && size <= 255 && g_utf8_validate(name, size, NULL) &&
         strcmp(name, ".") && strcmp(name, "..") && !strchr(name, '/') && !strchr(name, '\\');
}
static gboolean file_export_name(const char *name) {
  if (!file_selected_name(name)) return FALSE;
  size_t length = strlen(name);
  if (name[length - 1] == '.' || name[length - 1] == ' ') return FALSE;
  for (const char *p = name; *p; p = g_utf8_next_char(p)) {
    gunichar c = g_utf8_get_char(p);
    if (g_unichar_iscntrl(c) || (c < 128 && strchr(":*?\"<>|", (char)c))) return FALSE;
  }
  char *upper = g_utf8_strup(name, -1);
  char *dot = strchr(upper, '.');
  if (dot) *dot = 0;
  gboolean reserved = !strcmp(upper, "CON") || !strcmp(upper, "PRN") ||
      !strcmp(upper, "AUX") || !strcmp(upper, "NUL") ||
      !strcmp(upper, "CONIN$") || !strcmp(upper, "CONOUT$");
  if (g_str_has_prefix(upper, "COM") || g_str_has_prefix(upper, "LPT")) {
    const char *suffix = upper + 3;
    reserved |= (strlen(suffix) == 1 && *suffix >= '1' && *suffix <= '9') ||
        !strcmp(suffix, "¹") || !strcmp(suffix, "²") || !strcmp(suffix, "³");
  }
  g_free(upper);
  return !reserved;
}
static gboolean service_file_decode(EidosServiceRequest *r, EidosBytes input) {
  if (!input.data || input.len < 4 || input.len > EIDOS_FILE_LIMIT + 259u) return FALSE;
  uint32_t length = file_u32(input.data);
  if (r->kind == EIDOS_SERVICE_OPEN_FILE) {
    r->maximum = length;
    return input.len == 4 && length && length <= EIDOS_FILE_LIMIT;
  }
  if (!length || length > 255 || input.len < 4u + length ||
      input.len - 4u - length > EIDOS_FILE_LIMIT ||
      memchr(input.data + 4, 0, length) ||
      !g_utf8_validate((const char *)input.data + 4, length, NULL)) return FALSE;
  r->text = g_strndup((const char *)input.data + 4, length);
  if (!file_export_name(r->text)) return FALSE;
  r->operand = g_bytes_new(input.data + 4 + length, input.len - 4 - length);
  return TRUE;
}
static void service_file_worker(GTask *task, gpointer source, gpointer data, GCancellable *cancel) {
  (void)source;
  EidosServiceRequest *r = data;
  GError *error = NULL;
  if (r->kind == EIDOS_SERVICE_EXPORT_FILE) {
    gsize size;
    const void *bytes = g_bytes_get_data(r->operand, &size);
    if (g_file_replace_contents(r->file, bytes, size, NULL, FALSE,
                               G_FILE_CREATE_PRIVATE, NULL, cancel, &error)) {
      r->status = EIDOS_SERVICE_OK;
      r->result = g_bytes_new(NULL, 0);
    }
  } else {
    char *name = g_file_get_basename(r->file);
    GFileInputStream *stream = NULL;
    GByteArray *bytes = NULL;
    if (!name || !file_selected_name(name)) {
      file_result(r, EIDOS_SERVICE_FAILED, "Invalid selected filename");
      goto read_done;
    }
    stream = g_file_read(r->file, cancel, &error);
    if (!stream) goto read_done;
    GFileInfo *info = g_file_input_stream_query_info(stream,
        G_FILE_ATTRIBUTE_STANDARD_SIZE "," G_FILE_ATTRIBUTE_STANDARD_TYPE, cancel, &error);
    if (!info) goto read_done;
    gboolean oversized = g_file_info_get_size(info) > r->maximum;
    gboolean directory = g_file_info_get_file_type(info) == G_FILE_TYPE_DIRECTORY;
    g_object_unref(info);
    if (oversized || directory) {
      file_result(r, EIDOS_SERVICE_FAILED, "Selected file exceeds its limit or is a directory");
      goto read_done;
    }
    bytes = g_byte_array_new();
    uint32_t name_size = (uint32_t)strlen(name);
    uint8_t header[4] = {(uint8_t)name_size, (uint8_t)(name_size >> 8),
                         (uint8_t)(name_size >> 16), (uint8_t)(name_size >> 24)};
    g_byte_array_append(bytes, header, 4);
    g_byte_array_append(bytes, (const uint8_t *)name, name_size);
    size_t total = 0;
    for (;;) {
      uint8_t chunk[65536];
      gssize count = g_input_stream_read(G_INPUT_STREAM(stream), chunk,
          MIN(sizeof(chunk), (size_t)r->maximum - total + 1), cancel, &error);
      if (count < 0) break;
      if (!count) {
        r->status = EIDOS_SERVICE_OK;
        r->result = g_byte_array_free_to_bytes(bytes);
        bytes = NULL;
        break;
      }
      if ((size_t)count > r->maximum - total) {
        file_result(r, EIDOS_SERVICE_FAILED, "Selected file exceeds its byte limit");
        break;
      }
      g_byte_array_append(bytes, chunk, (guint)count);
      total += (size_t)count;
    }
read_done:
    if (stream) {
      GError *close_error = NULL;
      if (!g_input_stream_close(G_INPUT_STREAM(stream), NULL, &close_error) && !error)
        error = close_error;
      else g_clear_error(&close_error);
      g_object_unref(stream);
    }
    if (bytes) g_byte_array_unref(bytes);
    g_free(name);
  }
  if (error) service_error(r, error);
  g_task_return_boolean(task, TRUE);
}
static void service_file_done(GObject *source, GAsyncResult *result, gpointer data) {
  (void)source; (void)result;
  EidosServiceRequest *r = data;
  r->working = FALSE;
  if (r->result) service_reply_schedule(r);
  service_request_free(r);
}
static void service_file_response(GtkNativeDialog *dialog, int response, gpointer data) {
  EidosServiceRequest *r = data;
  GFile *file = response == GTK_RESPONSE_ACCEPT ? gtk_file_chooser_get_file(GTK_FILE_CHOOSER(dialog)) : NULL;
  g_signal_handlers_disconnect_by_data(dialog, r);
  gtk_native_dialog_destroy(dialog);
  g_clear_object(&r->dialog);
  service_presentation_release(r);
  if (!r->services->app || g_cancellable_is_cancelled(r->cancel)) {
    g_clear_object(&file);
    service_request_free(r);
    return;
  }
  if (response != GTK_RESPONSE_ACCEPT) {
    file_result(r, EIDOS_SERVICE_CANCELLED, "File selection cancelled");
    service_request_free(r);
    return;
  }
  if (!file) {
    file_result(r, EIDOS_SERVICE_FAILED, "No file was selected");
    service_request_free(r);
    return;
  }
  r->file = file;
  r->working = TRUE;
  g_main_context_push_thread_default(r->services->context);
  GTask *task = g_task_new(NULL, r->cancel, service_file_done, r);
  g_task_set_task_data(task, r, NULL);
  g_task_set_return_on_cancel(task, FALSE);
  g_task_run_in_thread(task, service_file_worker);
  g_object_unref(task);
  g_main_context_pop_thread_default(r->services->context);
}
static gboolean service_file_begin(EidosServiceRequest *r) {
  EidosServices *s = r->services;
  if (s->file_request) {
    file_result(r, EIDOS_SERVICE_BUSY, "A file request is already active");
    return FALSE;
  }
  GtkWindow *parent = s->window ? s->window(s->notify_context) : NULL;
  if (!parent) {
    file_result(r, EIDOS_SERVICE_UNAVAILABLE, "A live window is required for file selection");
    return FALSE;
  }
  if (!service_presentation_acquire(r, parent)) {
    file_result(r, EIDOS_SERVICE_BUSY, "Window already has a presentation");
    return FALSE;
  }
  gboolean exporting = r->kind == EIDOS_SERVICE_EXPORT_FILE;
  r->dialog = GTK_NATIVE_DIALOG(gtk_file_chooser_native_new(
      exporting ? "Export file" : "Open file", parent,
      exporting ? GTK_FILE_CHOOSER_ACTION_SAVE : GTK_FILE_CHOOSER_ACTION_OPEN,
      exporting ? "Export" : "Open", "Cancel"));
  s->file_request = r;
  if (exporting) gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(r->dialog), r->text);
  g_signal_connect(r->dialog, "response", G_CALLBACK(service_file_response), r);
  gtk_native_dialog_show(r->dialog);
  return TRUE;
}
static void service_file_cancel(EidosServiceRequest *r) {
  if (!r->dialog) return;
  g_signal_handlers_disconnect_by_data(r->dialog, r);
  gtk_native_dialog_destroy(r->dialog);
  g_clear_object(&r->dialog);
  service_presentation_release(r);
  service_request_free(r);
}
