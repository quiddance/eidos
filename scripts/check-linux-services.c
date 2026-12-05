/* Native adapter peer: isolated preferences, no user clipboard writes or URI launches. */
#include <gtk/gtk.h>
#include "eidos_ui.h"
#include <string.h>
#include <assert.h>
static uint32_t received_id, received_status;
static GBytes *received;
static const char *identifier = "dev.eidos.servicecheck";
EidosBytes eidos_ui_identifier(EidosUi *app) {
  (void)app;
  return (EidosBytes){(const uint8_t *)identifier, strlen(identifier)};
}
int32_t eidos_ui_service_result(EidosUi *app, uint32_t id, uint32_t status, EidosBytes result) {
  (void)app;
  received_id = id;
  received_status = status;
  g_clear_pointer(&received, g_bytes_unref);
  received = g_bytes_new(result.data, result.len);
  return 1;
}
#include "system_services.h"
static void notify(void *unused) { (void)unused; }
static gboolean ready(void *unused) { (void)unused; return TRUE; }
static EidosBytes bytes(const char *text) {
  return (EidosBytes){(const uint8_t *)text, strlen(text)};
}
static void submit(EidosServices *s, uint32_t id, uint32_t kind, const char *text, const char *value) {
  EidosCommand command = {0};
  command.op = EIDOS_SERVICE_REQUEST;
  command.id = id;
  command.kind = kind;
  command.text = bytes(text);
  command.label = bytes(value);
  services_command(s, &command);
}
static void expect(uint32_t id, uint32_t status, const char *value) {
  gint64 end = g_get_monotonic_time() + 5000000;
  while (received_id != id && g_get_monotonic_time() < end) {
    g_main_context_iteration(NULL, FALSE);
    g_usleep(1000);
  }
  assert(received_id == id && received_status == status);
  if (value) {
    gsize size;
    const void *data = g_bytes_get_data(received, &size);
    assert(size == strlen(value) && !memcmp(data, value, size));
  }
}
int main(void) {
  GError *error = NULL;
  char *directory = g_dir_make_tmp("eidos-service-check-XXXXXX", &error);
  assert(directory && !error);
  g_setenv("XDG_CONFIG_HOME", directory, TRUE);
  gtk_init();
  EidosServices *s = services_create((EidosUi *)1, gdk_display_get_default(),
                                    g_main_context_default(), notify, ready, NULL, NULL);
  submit(s, 1, 0, "", ""); expect(1, 0, NULL);
  gsize count;
  const uint8_t *caps = g_bytes_get_data(received, &count);
  assert(count == 8 && caps[0] == 254 && caps[1] == 7);
  submit(s, 2, 4, "Case", ""); expect(2, 1, "");
  submit(s, 3, 5, "Case", "UTF-8: \xc3\xa9"); expect(3, 0, "");
  submit(s, 4, 4, "Case", ""); expect(4, 0, "UTF-8: \xc3\xa9");
  submit(s, 5, 4, "case", ""); expect(5, 1, "");
  submit(s, 6, 5, "../invalid", "x"); expect(6, 6, NULL);
  submit(s, 7, 3, "relative/path", ""); expect(7, 6, NULL);
  submit(s, 8, 5, "cancelled", "must not persist");
  EidosCommand cancel = {0}; cancel.op = EIDOS_SERVICE_CANCEL; cancel.id = 8;
  services_command(s, &cancel);
  submit(s, 9, 4, "cancelled", ""); expect(9, 1, "");
  submit(s, 10, 6, "Case", ""); expect(10, 0, "");
  submit(s, 11, 6, "Case", ""); expect(11, 0, "");
  EidosServices *second = services_create((EidosUi *)2, gdk_display_get_default(),
                                         g_main_context_default(), notify, ready, NULL, NULL);
  submit(s, 12, 5, "first-host", "one");
  submit(second, 13, 5, "second-host", "two");
  gint64 end = g_get_monotonic_time() + 5000000;
  while ((g_hash_table_size(s->requests) || g_hash_table_size(second->requests)) &&
         g_get_monotonic_time() < end) {
    g_main_context_iteration(NULL, FALSE); g_usleep(1000);
  }
  assert(!g_hash_table_size(s->requests) && !g_hash_table_size(second->requests));
  submit(s, 14, 4, "first-host", ""); expect(14, 0, "one");
  submit(s, 15, 4, "second-host", ""); expect(15, 0, "two");
  services_close(second);
  char *app_directory = g_build_filename(directory, identifier, NULL);
  char *path = g_build_filename(app_directory, "preferences.ini", NULL);
  assert(g_file_set_contents(path, "not a key file", -1, &error));
  submit(s, 16, 5, "corrupt", "must not overwrite"); expect(16, 7, NULL);
  char *preserved = NULL;
  assert(g_file_get_contents(path, &preserved, NULL, &error));
  assert(!strcmp(preserved, "not a key file")); g_free(preserved);
  submit(s, 17, 5, "closed", "must not persist");
  services_close(s);
  while (g_main_context_iteration(NULL, FALSE)) {}
  assert(received_id == 16);
  g_clear_pointer(&received, g_bytes_unref);
  assert(g_remove(path) == 0);
  char *lock_path = g_build_filename(app_directory, "preferences.lock", NULL);
  assert(g_remove(lock_path) == 0);
  g_free(lock_path);
  assert(g_rmdir(app_directory) == 0 && g_rmdir(directory) == 0);
  g_free(path); g_free(app_directory); g_free(directory);
  g_print("PASS native Linux services: capabilities, preferences, validation, cancellation, close\n");
  return 0;
}
