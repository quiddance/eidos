#define EIDOS_EXTERNAL_HOST
#include EIDOS_LINUX_MAIN
#include <assert.h>
static Node *file_find(EidosHost *h, uint32_t kind, const char *value) {
  GHashTableIter iterator; gpointer item;
  g_hash_table_iter_init(&iterator, h->nodes);
  while (g_hash_table_iter_next(&iterator, NULL, &item)) {
    Node *n = item;
    if (n->kind != kind) continue;
    const char *current = kind == EIDOS_UI_BUTTON ? gtk_button_get_label(GTK_BUTTON(n->widget)) :
                          kind == EIDOS_UI_TEXT ? gtk_label_get_text(GTK_LABEL(n->widget)) : "";
    if (current && strcmp(current, value) == 0) return n;
  }
  return NULL;
}
static void file_wait(EidosHost *h, const char *value) {
  gint64 end = g_get_monotonic_time() + 10000000;
  while (!file_find(h, EIDOS_UI_TEXT, value) && g_get_monotonic_time() < end) {
    g_main_context_iteration(NULL, FALSE); g_usleep(1000);
  }
  if (!file_find(h, EIDOS_UI_TEXT, value)) {
    GHashTableIter iterator; gpointer item; g_hash_table_iter_init(&iterator, h->nodes);
    while (g_hash_table_iter_next(&iterator, NULL, &item)) {
      Node *n = item;
      if (n->kind == EIDOS_UI_TEXT) g_printerr("TEXT %s\n", gtk_label_get_text(GTK_LABEL(n->widget)));
    }
    g_printerr("FAIL waiting for %s; active request=%d\n", value, h->services->file_request != NULL);
  }
  assert(file_find(h, EIDOS_UI_TEXT, value));
}
static void file_click(EidosHost *h, const char *value) {
  Node *n = file_find(h, EIDOS_UI_BUTTON, value); assert(n);
  g_signal_emit_by_name(n->widget, "clicked");
}
static EidosServiceRequest *file_picker(EidosHost *h) {
  gint64 end = g_get_monotonic_time() + 10000000;
  while ((!h->services->file_request || !h->services->file_request->dialog) && g_get_monotonic_time() < end) {
    g_main_context_iteration(NULL, FALSE); g_usleep(1000);
  }
  assert(h->services->file_request && h->services->file_request->dialog);
  return h->services->file_request;
}
static void dialog_finalized(gpointer data, GObject *object) {
  (void)object; *(gboolean *)data = TRUE;
}
static void wait_finalized(gboolean *value) {
  gint64 deadline = g_get_monotonic_time() + 2000000;
  while (!*value && g_get_monotonic_time() < deadline) {
    g_main_context_iteration(NULL, FALSE); g_usleep(1000);
  }
  assert(*value);
}
int main(void) {
  g_printerr("STAGE GTK cancellation/close only; portal selection remains unverified\n");
  gtk_init();
  GtkWidget *window = gtk_window_new();
  EidosHost *h = eidos_host_create_application(NULL);
  gtk_window_set_child(GTK_WINDOW(window), h->root);
  eidos_host_lifecycle(h, EIDOS_LAUNCH);
  file_click(h, "Open file");
  EidosServiceRequest *r = file_picker(h);
  gboolean finalized = FALSE;
  g_object_weak_ref(G_OBJECT(r->dialog), dialog_finalized, &finalized);
  // Inspect only this process's fallback chooser with this exact transient owner.
  GtkWidget *cancel = NULL;
  GListModel *windows = gtk_window_get_toplevels();
  gint64 deadline = g_get_monotonic_time() + 1000000;
  do {
    for (guint i = 0; i < g_list_model_get_n_items(windows); ++i) {
      GtkWindow *candidate = g_list_model_get_item(windows, i);
      if (GTK_IS_FILE_CHOOSER_DIALOG(candidate) && gtk_window_get_transient_for(candidate) == GTK_WINDOW(window)) {
        cancel = gtk_dialog_get_widget_for_response(GTK_DIALOG(candidate), GTK_RESPONSE_CANCEL);
        if (cancel) g_object_ref(cancel);
      }
      g_object_unref(candidate);
      if (cancel) break;
    }
    if (!cancel) { g_main_context_iteration(NULL, FALSE); g_usleep(1000); }
  } while (!cancel && g_get_monotonic_time() < deadline);
  if (cancel) {
    assert(gtk_widget_activate(cancel)); g_object_unref(cancel);
    file_wait(h, "Cancelled: File selection cancelled");
    g_printerr("PASS actual owned fallback Cancel control\n");
  } else {
    g_printerr("SKIP actual Cancel/selection: chooser is not an owned in-process fallback; portal accessibility unqualified\n");
    EidosCommand command = {0}; command.op = EIDOS_SERVICE_CANCEL; command.id = r->id;
    services_command(h->services, &command);
    assert(!h->services->file_request);
    g_printerr("PASS adapter cancellation command destroyed native request\n");
  }
  wait_finalized(&finalized);
  file_click(h, "Open file"); r = file_picker(h);
  finalized = FALSE;
  g_object_weak_ref(G_OBJECT(r->dialog), dialog_finalized, &finalized);
  EidosServices *state = services_ref(h->services);
  gtk_window_set_child(GTK_WINDOW(window), NULL);
  assert(eidos_host_destroy(h));
  assert(!state->app && !g_hash_table_size(state->requests));
  wait_finalized(&finalized);
  services_unref(state);
  gtk_window_destroy(GTK_WINDOW(window));
  while (g_main_context_iteration(NULL, FALSE)) {}
  g_print("PASS real Rust GTK host native-request cancellation/close; no file selection qualification\n");
  return 0;
}
