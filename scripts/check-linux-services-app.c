#define EIDOS_EXTERNAL_HOST
#include EIDOS_LINUX_MAIN
#include <assert.h>

static Node *service_find(EidosHost *host, uint32_t kind, const char *value) {
  GHashTableIter iterator;
  gpointer item;
  g_hash_table_iter_init(&iterator, host->nodes);
  while (g_hash_table_iter_next(&iterator, NULL, &item)) {
    Node *node = item;
    if (node->kind != kind) continue;
    const char *current = kind == EIDOS_UI_BUTTON ? gtk_button_get_label(GTK_BUTTON(node->widget)) :
                          kind == EIDOS_UI_INPUT ? gtk_editable_get_text(GTK_EDITABLE(node->widget)) :
                          kind == EIDOS_UI_TEXT ? gtk_label_get_text(GTK_LABEL(node->widget)) : "";
    if (current && strcmp(current, value) == 0) return node;
  }
  return NULL;
}
static void service_wait(EidosHost *host, const char *value) {
  gint64 end = g_get_monotonic_time() + 5000000;
  while (!service_find(host, EIDOS_UI_TEXT, value) && g_get_monotonic_time() < end) {
    g_main_context_iteration(NULL, FALSE); g_usleep(1000);
  }
  assert(service_find(host, EIDOS_UI_TEXT, value));
}
static void service_click(EidosHost *host, const char *title) {
  Node *button = service_find(host, EIDOS_UI_BUTTON, title);
  assert(button);
  g_signal_emit_by_name(button->widget, "clicked");
}
static EidosHost *service_host(void) {
  EidosHost *host = eidos_host_create_application(NULL);
  eidos_host_lifecycle(host, EIDOS_LAUNCH);
  return host;
}
int main(void) {
  GError *error = NULL;
  char *directory = g_dir_make_tmp("eidos-service-app-XXXXXX", &error);
  assert(directory && !error);
  g_setenv("XDG_CONFIG_HOME", directory, TRUE);
  gtk_init();
  EidosHost *host = service_host();
  service_click(host, "Check capabilities");
  service_wait(host, "ReadClipboardText: true; WriteClipboardText: true; OpenUrl: true; ReadPreference: true; WritePreference: true; RemovePreference: true");
  Node *key = service_find(host, EIDOS_UI_INPUT, "greeting");
  Node *value = service_find(host, EIDOS_UI_INPUT, "Saved by Eidos");
  assert(key && value);
  gtk_editable_set_text(GTK_EDITABLE(key->widget), "native-fixture");
  gtk_editable_set_text(GTK_EDITABLE(value->widget), "persisted UTF-8: \xc3\xa9");
  service_click(host, "Save preference");
  service_wait(host, "Preference saved. Close and reopen the app, then load it.");
  assert(eidos_host_destroy(host));
  host = service_host();
  key = service_find(host, EIDOS_UI_INPUT, "greeting");
  assert(key);
  gtk_editable_set_text(GTK_EDITABLE(key->widget), "native-fixture");
  service_click(host, "Load preference");
  service_wait(host, "Preference loaded.");
  assert(service_find(host, EIDOS_UI_INPUT, "persisted UTF-8: \xc3\xa9"));
  service_click(host, "Remove preference");
  service_wait(host, "Preference removed.");
  service_click(host, "Load preference");
  service_wait(host, "Preference is absent.");
  service_click(host, "Read then unmount demo");
  service_wait(host, "Demo unmounted; its queued read and callback were cancelled.");
  assert(!g_hash_table_size(host->services->requests));
  service_click(host, "Check capabilities");
  assert(eidos_host_destroy(host));
  while (g_main_context_iteration(NULL, FALSE)) {}
  char *app_directory = g_build_filename(directory, "dev.eidos.systemservices", NULL);
  char *path = g_build_filename(app_directory, "preferences.ini", NULL);
  char *lock_path = g_build_filename(app_directory, "preferences.lock", NULL);
  assert(g_remove(path) == 0 && g_remove(lock_path) == 0);
  assert(g_rmdir(app_directory) == 0 && g_rmdir(directory) == 0);
  g_free(path); g_free(lock_path); g_free(app_directory); g_free(directory);
  g_print("PASS real Rust GTK services: capabilities, persistence/reopen/remove, scope cancellation, queued close\n");
  return 0;
}
