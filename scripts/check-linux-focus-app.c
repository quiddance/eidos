#define main eidos_native_main
#include EIDOS_LINUX_MAIN
#undef main
#include <assert.h>
#include <stdio.h>
static void settle(EidosHost *host) {
  for (unsigned i = 0; i < 100 && g_main_context_pending(NULL); ++i)
    g_main_context_iteration(NULL, FALSE);
  eidos_host_drain(host);
}
static GtkWidget *named(EidosHost *host, const char *label) {
  GHashTableIter iter; gpointer item;
  g_hash_table_iter_init(&iter, host->nodes);
  while (g_hash_table_iter_next(&iter, NULL, &item)) {
    GtkWidget *widget = ((Node *)item)->widget;
    const char *text = GTK_IS_BUTTON(widget) ? gtk_button_get_label(GTK_BUTTON(widget)) :
                       GTK_IS_LABEL(widget) ? gtk_label_get_text(GTK_LABEL(widget)) :
                       GTK_IS_CHECK_BUTTON(widget) ? gtk_check_button_get_label(GTK_CHECK_BUTTON(widget)) : NULL;
    if (text && !strcmp(text, label)) return widget;
  }
  return NULL;
}
static void click(EidosHost *host, const char *label) {
  GtkWidget *widget = named(host, label); assert(widget);
  g_signal_emit_by_name(widget, "clicked"); settle(host);
}
static void composite_update(void *context, EidosBytes bytes) { (void)context; (void)bytes; }
static EidosUiSize composite_measure(void *context, float width, float height) {
  (void)context; (void)width; (void)height; return (EidosUiSize){200, 30};
}
static void composite_dispose(void *context) { (void)context; }
static EidosHost *close_on_focus;
static gboolean composite_focus(void *context) {
  if (close_on_focus) {
    EidosHost *host = close_on_focus; close_on_focus = NULL;
    assert(eidos_host_destroy(host)); return FALSE;
  }
  return gtk_widget_grab_focus(context);
}
static EidosNativeComponent composite(const char *label, EidosBytes props, EidosNativeEmit emit,
                                      EidosNativeInvalidate invalidation, void *context) {
  (void)label; (void)props; (void)emit; (void)invalidation; (void)context;
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0), *editor = gtk_entry_new();
  gtk_box_append(GTK_BOX(box), editor);
  return (EidosNativeComponent){box, editor, composite_update, composite_measure, composite_dispose, composite_focus, NULL};
}
static void finalized(gpointer context, GObject *object) {
  (void)object; *(gboolean *)context = TRUE;
}
int main(void) {
  gtk_init();
  EidosNativeRegistry *registry = eidos_native_registry_create();
  eidos_native_registry_register(registry, "dev.eidos.slider", 1, composite);
  EidosHost *host = eidos_host_create(eidos_app_create(), registry);
  assert(host && host->focus);
  GtkWidget *window = gtk_window_new();
  gtk_window_set_default_size(GTK_WINDOW(window), 560, 1000);
  gtk_window_set_child(GTK_WINDOW(window), host->root);
  gtk_widget_realize(window); settle(host);
  click(host, "Focus name"); assert(named(host, "Name focused: false"));
  gtk_window_present(GTK_WINDOW(window));
  gint64 deadline = g_get_monotonic_time() + 2000000;
  while (!gtk_window_is_active(GTK_WINDOW(window)) && g_get_monotonic_time() < deadline) {
    settle(host); g_usleep(1000);
  }
  if (!gtk_window_is_active(GTK_WINDOW(window))) {
    eidos_host_destroy(host); gtk_window_destroy(GTK_WINDOW(window));
    puts("BLOCKED: owned window activation refused"); return 2;
  }
  click(host, "Focus name"); assert(named(host, "Name focused: true"));
  assert(gtk_widget_child_focus(window, GTK_DIR_TAB_FORWARD)); settle(host);
  assert(named(host, "Name focused: false"));
  click(host, "Focus notes"); assert(named(host, "Notes focused: true"));
  assert(named(host, "Name focused: false"));
  gtk_check_button_set_active(GTK_CHECK_BUTTON(named(host, "Enable name field")), FALSE);
  settle(host); click(host, "Focus name"); assert(named(host, "Name focused: false"));
  click(host, "Focus level"); assert(named(host, "Level focused: true"));
  assert(GTK_IS_TEXT(gtk_window_get_focus(GTK_WINDOW(window))) || GTK_IS_ENTRY(gtk_window_get_focus(GTK_WINDOW(window))));
  click(host, "Focus conditional"); assert(named(host, "Conditional focused: true"));
  click(host, "Remove conditional target"); assert(!named(host, "Conditional focused: true"));
  focus_mark(host->focus);
  close_on_focus = host;
  g_signal_emit_by_name(named(host, "Focus level"), "clicked");
  while (g_main_context_iteration(NULL, FALSE)) {}
  assert(!close_on_focus);
  gtk_window_destroy(GTK_WINDOW(window));
  while (g_main_context_iteration(NULL, FALSE)) {}
  EidosHost *owned = eidos_host_create(eidos_app_create(), eidos_native_registry_create());
  GtkWidget *owned_window = gtk_window_new();
  gboolean window_gone = FALSE, root_gone = FALSE;
  g_object_weak_ref(G_OBJECT(owned_window), finalized, &window_gone);
  g_object_weak_ref(G_OBJECT(owned->root), finalized, &root_gone);
  gtk_window_set_child(GTK_WINDOW(owned_window), owned->root);
  g_object_set_data_full(G_OBJECT(owned_window), "eidos", owned, dispose);
  gtk_widget_realize(owned_window); settle(owned);
  assert(owned->focus->window == GTK_WINDOW(owned_window));
  focus_mark(owned->focus);
  gtk_window_destroy(GTK_WINDOW(owned_window));
  while (g_main_context_iteration(NULL, FALSE)) {}
  assert(window_gone && root_gone);
  puts("PASS GTK Focus Lab: native requests, disabled target, composite editor, removal, callback close, window-first teardown");
  return 0;
}
