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
int main(void) {
  gtk_init();
  GtkApplication *app = gtk_application_new(EIDOS_APP_IDENTIFIER, G_APPLICATION_NON_UNIQUE);
  g_assert(g_application_register(G_APPLICATION(app), NULL, NULL));
  activate(app, NULL);
  GtkWindow *window = gtk_application_get_windows(app)->data;
  EidosHost *host = g_object_get_data(G_OBJECT(window), "eidos");
  Node *toggle = NULL;
  for (int i = 0; i < host->count; i++)
    if (host->nodes[i].kind == EIDOS_TOGGLE) toggle = &host->nodes[i];
  g_assert(toggle != NULL);
  gtk_check_button_set_active(GTK_CHECK_BUTTON(toggle->widget), FALSE);
  g_assert_cmpstr(eidos_get(host->app, toggle->binding), ==, "false");
  g_assert_cmpstr(gtk_label_get_text(GTK_LABEL(host->nodes[9].widget)), ==, "Enabled: false");
  gtk_check_button_set_active(GTK_CHECK_BUTTON(toggle->widget), TRUE);
  g_assert_cmpstr(eidos_get(host->app, toggle->binding), ==, "true");
  gtk_window_set_focus(window, NULL);
  GTK_WIDGET_GET_CLASS(host->root)->snapshot = counted_snapshot;
  settle(2.0);
  g_assert_cmpint(snapshots, >, 0);
  snapshots = 0;
  settle(3.0);
  g_assert_cmpint(snapshots, ==, 0);
  gtk_window_destroy(window);
  g_object_unref(app);
  return 0;
}
