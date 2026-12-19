#define main eidos_native_main
#include EIDOS_LINUX_MAIN
#undef main

static Node *find_node(EidosHost *host, uint32_t kind, const char *label) {
  GHashTableIter it;
  gpointer item;
  g_hash_table_iter_init(&it, host->nodes);
  while (g_hash_table_iter_next(&it, NULL, &item)) {
    Node *n = item;
    if (n->kind != kind)
      continue;
    if (!label ||
        !g_strcmp0(label, GTK_IS_LABEL(n->widget)
                              ? gtk_label_get_text(GTK_LABEL(n->widget))
                              : gtk_button_get_label(GTK_BUTTON(n->widget))))
      return n;
  }
  g_error("Missing node %u (%s)", kind, label ? label : "");
}

static void settle(EidosHost *host) {
  eidos_host_drain(host);
  for (unsigned i = 0; i < 200 && g_main_context_iteration(NULL, FALSE); i++)
    ;
}

static void click(EidosHost *host, const char *label) {
  GtkWidget *button = find_node(host, EIDOS_UI_BUTTON, label)->widget;
  g_signal_emit_by_name(button, "clicked");
  settle(host);
}

int main(void) {
  gtk_init();
  EidosHost *host =
      eidos_host_create_application(eidos_native_registry_create());
  GtkWidget *window = gtk_window_new();
  gtk_window_set_default_size(GTK_WINDOW(window), 420, 260);
  gtk_window_set_child(GTK_WINDOW(window), host->root);
  gtk_window_present(GTK_WINDOW(window));
  settle(host);
  gtk_widget_allocate(host->root, 420, 260, -1, NULL);
  settle(host);
  Node *node = find_node(host, EIDOS_UI_CONTENT_BUTTON, NULL);
  GtkWidget *button = node->widget;
  g_assert_true(GTK_IS_BUTTON(button));
  g_assert_cmpint(gtk_accessible_get_accessible_role(GTK_ACCESSIBLE(button)),
                  ==, GTK_ACCESSIBLE_ROLE_BUTTON);
  gtk_test_accessible_assert_property(button, GTK_ACCESSIBLE_PROPERTY_LABEL,
                                      "Add task");
  gtk_test_accessible_assert_state(node->document, GTK_ACCESSIBLE_STATE_HIDDEN,
                                   TRUE);
  g_assert_false(gtk_widget_get_can_target(node->document));
  Node *icon = find_node(host, EIDOS_UI_ICON, NULL);
  g_assert_cmpstr(gtk_image_get_icon_name(GTK_IMAGE(icon->widget)), ==,
                  "list-add-symbolic");
  g_assert_cmpint(gtk_widget_get_width(icon->widget), >, 0);
  Node *text = find_node(host, EIDOS_UI_TEXT, "Add task");
  g_assert_cmpint(gtk_widget_get_width(text->widget), >, 0);
  for (int x = 5; x < 270; x += 12)
    g_assert_true(gtk_widget_pick(host->root, node->frame.x + x,
                                  node->frame.y + 24,
                                  GTK_PICK_DEFAULT) == button);
  g_assert_true(gtk_widget_has_css_class(button, "suggested-action"));
  gtk_widget_set_state_flags(
      button, GTK_STATE_FLAG_PRELIGHT | GTK_STATE_FLAG_ACTIVE, FALSE);
  settle(host);
  find_node(host, EIDOS_UI_TEXT, "State true true false");
  gtk_widget_unset_state_flags(button,
                               GTK_STATE_FLAG_PRELIGHT | GTK_STATE_FLAG_ACTIVE);
  settle(host);
  find_node(host, EIDOS_UI_TEXT, "State false false false");
  g_signal_emit_by_name(button, "clicked");
  settle(host);
  find_node(host, EIDOS_UI_TEXT, "Clicks 1");
  click(host, "Enable");
  g_assert_false(gtk_widget_is_sensitive(button));
  find_node(host, EIDOS_UI_TEXT, "State false false true");
  click(host, "Enable");
  g_assert_true(gtk_widget_is_sensitive(button));
  find_node(host, EIDOS_UI_TEXT, "State false false false");
  click(host, "Variant");
  g_assert_false(gtk_widget_has_css_class(button, "suggested-action"));
  g_assert_true(gtk_widget_has_css_class(button, "flat"));
  click(host, "Variant");
  g_assert_false(gtk_widget_has_css_class(button, "flat"));
  g_assert_true(gtk_widget_has_css_class(button, "destructive-action"));
  click(host, "Variant");
  g_assert_false(gtk_widget_has_css_class(button, "destructive-action"));
  g_assert_true(eidos_host_destroy(host));
  gtk_window_destroy(GTK_WINDOW(window));
  g_print("PASS: GTK content button targeting, accessibility, state, click and "
          "variants\n");
  return 0;
}
