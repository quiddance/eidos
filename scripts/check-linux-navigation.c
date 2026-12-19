#define main eidos_native_main
#include EIDOS_LINUX_MAIN
#undef main

static void settle(EidosHost *host) {
  eidos_host_drain(host);
  for (unsigned i = 0; i < 200 && g_main_context_iteration(NULL, FALSE); i++)
    ;
}

static GtkWidget *visible_row(EidosHost *host) {
  GtkWidget *row = NULL;
  GHashTableIter it;
  gpointer item;
  g_hash_table_iter_init(&it, host->nodes);
  while (g_hash_table_iter_next(&it, NULL, &item)) {
    Node *n = item;
    if (gtk_widget_has_css_class(n->widget, "list-item") && gtk_widget_get_mapped(n->widget)) {
      g_assert_null(row);
      row = n->widget;
    }
  }
  g_assert_nonnull(row);
  return row;
}

int main(void) {
  gtk_init();
  EidosHost *host = eidos_host_create_application(eidos_native_registry_create());
  GtkWidget *window = gtk_window_new();
  gtk_window_set_default_size(GTK_WINDOW(window), 420, 520);
  gtk_window_set_child(GTK_WINDOW(window), host->root);
  gtk_window_present(GTK_WINDOW(window));
  settle(host);
  BuiltinControl *tabs = NULL, *toolbar = NULL;
  GtkLabel *badge = NULL;
  GHashTableIter it;
  gpointer item;
  g_hash_table_iter_init(&it, host->nodes);
  while (g_hash_table_iter_next(&it, NULL, &item)) {
    Node *n = item;
    if (n->kind == EIDOS_UI_BADGE) badge = GTK_LABEL(n->widget);
    if (n->extension.update != control_update) continue;
    BuiltinControl *control = n->extension.context;
    if (control->kind == CONTROL_TABS) tabs = control;
    if (control->kind == CONTROL_TOOLBAR) toolbar = control;
  }
  g_assert_nonnull(tabs);
  g_assert_nonnull(toolbar);
  g_assert_true(GTK_IS_ACTION_BAR(toolbar->view));
  g_assert_true(gtk_widget_has_css_class(tabs->strip, "linked"));
  gtk_test_accessible_assert_role(tabs->strip, GTK_ACCESSIBLE_ROLE_TAB_LIST);
  gtk_test_accessible_assert_role(toolbar->view, GTK_ACCESSIBLE_ROLE_TOOLBAR);
  GtkWidget *initial = visible_row(host);
  g_assert_false(gtk_widget_get_state_flags(initial) & GTK_STATE_FLAG_SELECTED);
  gtk_test_accessible_assert_state(initial, GTK_ACCESSIBLE_STATE_SELECTED, FALSE);
  GtkWidget *second = gtk_widget_get_last_child(tabs->strip);
  gtk_test_accessible_assert_role(second, GTK_ACCESSIBLE_ROLE_TAB);
  gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(second), TRUE);
  settle(host);
  gtk_test_accessible_assert_state(second, GTK_ACCESSIBLE_STATE_SELECTED, TRUE);
  toolbar_resize(toolbar, 400);
  GtkWidget *button = gtk_widget_get_first_child(toolbar->strip);
  g_assert_true(GTK_IS_SEPARATOR(gtk_widget_get_next_sibling(button)));
  g_signal_emit_by_name(button, "clicked");
  g_signal_emit_by_name(button, "clicked");
  settle(host);
  g_assert_cmpstr(gtk_label_get_text(badge), ==, "Two aa");
  toolbar_resize(toolbar, 60);
  g_assert_true(gtk_widget_get_visible(toolbar->overflow));
  g_assert_false(gtk_widget_get_visible(toolbar->strip));
  g_assert_true(gtk_widget_activate_action(toolbar->overflow, "toolbar.activate", "u", 2u));
  settle(host);
  g_assert_cmpstr(gtk_label_get_text(badge), ==, "Two aab");
  toolbar_resize(toolbar, 400);
  g_assert_true(gtk_widget_get_visible(toolbar->strip));
  GtkWidget *root = visible_row(host);
  g_assert_true(initial == root);
  g_assert_true(gtk_widget_has_css_class(root, "flat"));
  g_assert_true(gtk_widget_get_state_flags(root) & GTK_STATE_FLAG_SELECTED);
  gtk_test_accessible_assert_state(root, GTK_ACCESSIBLE_STATE_SELECTED, TRUE);
  g_assert_false(navigation_key(NULL, GDK_KEY_Left, 0, GDK_ALT_MASK, host->root));
  g_signal_emit_by_name(root, "clicked");
  settle(host);
  GtkWidget *next = visible_row(host);
  g_assert_false(gtk_widget_get_mapped(root));
  g_assert_true(next != root);
  g_signal_emit_by_name(next, "clicked");
  settle(host);
  g_assert_false(gtk_widget_get_mapped(next));
  g_assert_false(navigation_key(NULL, GDK_KEY_Left, 0, 0, host->root));
  g_assert_true(navigation_key(NULL, GDK_KEY_Left, 0, GDK_ALT_MASK, host->root));
  settle(host);
  g_assert_true(visible_row(host) == next);
  g_assert_true(navigation_key(NULL, GDK_KEY_Left, 0, GDK_ALT_MASK, host->root));
  settle(host);
  g_assert_true(visible_row(host) == root);
  g_assert_false(navigation_key(NULL, GDK_KEY_Left, 0, GDK_ALT_MASK, host->root));
  g_assert_true(eidos_host_destroy(host));
  gtk_window_destroy(GTK_WINDOW(window));
  g_print("PASS: GTK tabs, repeated toolbar actions, grouped overflow, list selection, retained pages and Alt+Left\n");
}
