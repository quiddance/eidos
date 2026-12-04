#define main eidos_native_main
#include EIDOS_LINUX_MAIN
#undef main
static int snapshots;
static void counted_snapshot(GtkWidget *widget, GtkSnapshot *snapshot) {
  snapshots++;
  root_snapshot(widget, snapshot);
}
static void settle(double seconds) {
  gint64 deadline = g_get_monotonic_time() + (gint64)(seconds * G_TIME_SPAN_SECOND);
  while (g_get_monotonic_time() < deadline) {
    while (g_main_context_iteration(NULL, FALSE)) {}
    g_usleep(10000);
  }
}
static Node *find(EidosHost *host, uint32_t kind, const char *value) {
  GHashTableIter iter; gpointer item; Node *found = NULL;
  g_hash_table_iter_init(&iter, host->nodes);
  while (g_hash_table_iter_next(&iter, NULL, &item)) {
    Node *node = item;
    if (node->kind != kind) continue;
    const char *label = kind == EIDOS_UI_INPUT ? gtk_editable_get_text(GTK_EDITABLE(node->widget))
                       : kind == EIDOS_UI_BUTTON ? gtk_button_get_label(GTK_BUTTON(node->widget))
                       : kind == EIDOS_UI_TOGGLE ? gtk_check_button_get_label(GTK_CHECK_BUTTON(node->widget))
                       : kind == EIDOS_UI_TEXT ? gtk_label_get_text(GTK_LABEL(node->widget)) : "";
    if ((!value || g_str_equal(label, value)) && (!found || node->id < found->id)) found = node;
  }
  return found;
}
static void click(EidosHost *host, const char *label) {
  Node *node = find(host, EIDOS_UI_BUTTON, label); g_assert_nonnull(node);
  g_signal_emit_by_name(node->widget, "clicked");
}
int main(void) {
  gtk_init();
  EidosHost *host = g_new0(EidosHost, 1);
  host->app = eidos_app_create(); g_assert_nonnull(host->app);
  host->nodes = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, node_free);
  char *identifier = text(eidos_ui_identifier(host->app));
  GtkApplication *application = gtk_application_new(identifier, G_APPLICATION_NON_UNIQUE); g_free(identifier);
  g_assert(g_application_register(G_APPLICATION(application), NULL, NULL));
  activate(application, host);
  GtkWindow *window = gtk_application_get_windows(application)->data;
  settle(0.5);
  Node *first = find(host, EIDOS_UI_INPUT, "Plan the next release"); g_assert_nonnull(first);
  GtkWidget *retained = first->widget;
  click(host, "Reverse order");
  g_assert_true(find(host, EIDOS_UI_INPUT, "Plan the next release")->widget == retained);
  Node *done = find(host, EIDOS_UI_TOGGLE, "Done"); g_assert_nonnull(done);
  gtk_check_button_set_active(GTK_CHECK_BUTTON(done->widget), TRUE);
  g_assert_nonnull(find(host, EIDOS_UI_TEXT, "2 remaining"));
  click(host, "Clear completed");
  Node *draft = find(host, EIDOS_UI_INPUT, ""); g_assert_nonnull(draft);
  for (int i = 0; i < 30; i++) {
    char title[64]; g_snprintf(title, sizeof(title), "Native scroll task %d", i);
    gtk_editable_set_text(GTK_EDITABLE(draft->widget), title);
    click(host, "Add task");
  }
  g_assert_nonnull(find(host, EIDOS_UI_TEXT, "32 remaining"));
  settle(0.5);
  Node *scroll = find(host, EIDOS_UI_SCROLL, NULL); g_assert_nonnull(scroll);
  GtkAdjustment *adjustment = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scroll->widget));
  g_assert_cmpfloat(gtk_adjustment_get_upper(adjustment), >, gtk_adjustment_get_page_size(adjustment));
  gtk_adjustment_set_value(adjustment, gtk_adjustment_get_upper(adjustment));
  settle(0.2);
  g_assert_cmpfloat(gtk_adjustment_get_value(adjustment), >, 0.);
  gtk_window_set_focus(window, NULL);
  GTK_WIDGET_GET_CLASS(host->root)->snapshot = counted_snapshot;
  gtk_widget_queue_draw(host->root);
  settle(5.0);
  g_assert_cmpint(snapshots, >, 0);
  snapshots = 0;
  settle(3.0);
  g_assert_cmpint(snapshots, ==, 0);
  gtk_window_destroy(window);
  g_object_unref(application);
  return 0;
}
