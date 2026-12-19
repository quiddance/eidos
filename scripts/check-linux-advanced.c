#define main eidos_native_main
#include EIDOS_LINUX_MAIN
#undef main
static void settle(EidosHost *h, int duration) {
  eidos_host_drain(h);
  gint64 until = g_get_monotonic_time() + duration * 1000;
  do {
    while (g_main_context_iteration(NULL, FALSE)) {
    }
    g_usleep(1000);
  } while (g_get_monotonic_time() < until);
}
static Node *button(EidosHost *h, const char *name) {
  GHashTableIter it;
  gpointer v;
  g_hash_table_iter_init(&it, h->nodes);
  while (g_hash_table_iter_next(&it, NULL, &v)) {
    Node *n = v;
    if (GTK_IS_BUTTON(n->widget) &&
        g_strcmp0(n->caption ? gtk_label_get_text(GTK_LABEL(n->caption))
                             : gtk_button_get_label(GTK_BUTTON(n->widget)),
                  name) == 0)
      return n;
  }
  g_error("Missing button %s", name);
}
static Node *find_node(EidosHost *h, guint kind, const char *text) {
  GHashTableIter it;
  gpointer v;
  g_hash_table_iter_init(&it, h->nodes);
  while (g_hash_table_iter_next(&it, NULL, &v)) {
    Node *n = v;
    if (n->kind == kind &&
        (!text || !g_strcmp0(gtk_label_get_text(GTK_LABEL(n->widget)), text)))
      return n;
  }
  g_error("Missing node %u %s", kind, text ? text : "");
}
static GtkWidget *open_search(EidosHost *h, const char *name) {
  g_signal_emit_by_name(button(h, name)->widget, "clicked");
  settle(h, 80);
  g_assert_nonnull(h->modal);
  Node *n = find_node(h, EIDOS_UI_SEARCH_FIELD, NULL);
  g_assert_true(gtk_widget_grab_focus(n->widget));
  settle(h, 40);
  return n->widget;
}
static gboolean arrow(EidosHost *h, guint key, GdkModifierType mods) {
  gboolean handled =
      shortcuts_key(GTK_EVENT_CONTROLLER_KEY(h->shortcuts->controller), key, 0,
                    mods, h->shortcuts);
  settle(h, 45);
  return handled;
}
static GtkWidget *row(EidosHost *h, const char *label) {
  Node *n = find_node(h, EIDOS_UI_TEXT, label);
  while (n->kind != EIDOS_UI_CONTENT_BUTTON)
    n = lookup(h, n->parent);
  return n->widget;
}
int main(void) {
  gtk_init();
  EidosHost *h = eidos_host_create_application(eidos_native_registry_create());
  GtkWidget *window = gtk_window_new();
  gtk_window_set_default_size(GTK_WINDOW(window), 480, 620);
  gtk_window_set_child(GTK_WINDOW(window), h->root);
  gtk_window_present(GTK_WINDOW(window));
  settle(h, 100);
  GtkWidget *input = open_search(h, "City");
  GtkWidget *editor = gtk_root_get_focus(GTK_ROOT(window));
  ShortcutEditor *observer = g_hash_table_lookup(h->shortcuts->editors, editor);
  g_assert_nonnull(observer);
  shortcuts_preedit_start(observer->im, observer);
  g_assert_false(arrow(h, GDK_KEY_Down, 0));
  shortcuts_preedit_end(observer->im, observer);
  g_assert_false(arrow(h, GDK_KEY_Left, 0));
  g_assert_false(arrow(h, GDK_KEY_Down, GDK_SHIFT_MASK));
  g_assert_true(arrow(h, GDK_KEY_Down, 0));
  g_signal_emit_by_name(input, "activate");
  settle(h, 80);
  g_assert_null(h->modal);
  button(h, "City · Beta");
  input = open_search(h, "Tags");
  gtk_editable_set_text(GTK_EDITABLE(input), "alp");
  settle(h, 80);
  g_signal_emit_by_name(input, "activate");
  settle(h, 80);
  g_assert_nonnull(h->modal);
  g_signal_emit_by_name(button(h, "Done")->widget, "clicked");
  settle(h, 80);
  button(h, "Tags · Alpha");
  GtkWidget *trigger = button(h, "Palette")->widget;
  g_assert_true(gtk_widget_grab_focus(trigger));
  settle(h, 40);
  g_assert_true(shortcuts_match(h->shortcuts, 0, 'k', 1, trigger));
  settle(h, 80);
  input = find_node(h, EIDOS_UI_SEARCH_FIELD, NULL)->widget;
  g_assert_true(gtk_widget_grab_focus(input));
  settle(h, 40);
  g_assert_true(arrow(h, GDK_KEY_Down, 0));
  g_signal_emit_by_name(input, "activate");
  settle(h, 80);
  find_node(h, EIDOS_UI_TEXT, "edit");
  GtkWidget *docs = row(h, "Docs");
  gtk_test_accessible_assert_property(docs, GTK_ACCESSIBLE_PROPERTY_LABEL,
                                      "Docs");
  gtk_test_accessible_assert_state(docs, GTK_ACCESSIBLE_STATE_EXPANDED, FALSE);
  g_assert_true(gtk_widget_grab_focus(docs));
  settle(h, 40);
  g_assert_true(arrow(h, GDK_KEY_Right, 0));
  gtk_test_accessible_assert_state(docs, GTK_ACCESSIBLE_STATE_EXPANDED, TRUE);
  g_assert_true(arrow(h, GDK_KEY_Down, 0));
  GtkWidget *note = row(h, "Note");
  gtk_test_accessible_assert_state(note, GTK_ACCESSIBLE_STATE_SELECTED, TRUE);
  g_assert_true(gtk_widget_has_focus(note));
  g_assert_true(arrow(h, GDK_KEY_Left, 0));
  g_assert_true(gtk_widget_has_focus(docs));
  g_assert_true(arrow(h, GDK_KEY_Left, 0));
  gtk_test_accessible_assert_state(docs, GTK_ACCESSIBLE_STATE_EXPANDED, FALSE);
  GtkWidget *alpha = row(h, "Alpha"), *beta = row(h, "Beta");
  gtk_test_accessible_assert_property(alpha, GTK_ACCESSIBLE_PROPERTY_LABEL,
                                      "Name Alpha, Size 10");
  g_signal_emit_by_name(button(h, "Size")->widget, "clicked");
  settle(h, 60);
  button(h, "Size  ↑");
  g_assert_true(gtk_widget_grab_focus(beta));
  settle(h, 35);
  g_assert_true(arrow(h, GDK_KEY_Down, 0));
  g_assert_true(gtk_widget_has_focus(alpha));
  gtk_test_accessible_assert_state(alpha, GTK_ACCESSIBLE_STATE_SELECTED, TRUE);
  g_assert_true(eidos_host_destroy(h));
  gtk_window_destroy(GTK_WINDOW(window));
  g_print("PASS: GTK advanced controls\n");
}
