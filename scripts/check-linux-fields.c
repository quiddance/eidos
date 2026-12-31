#define main eidos_native_main
#include EIDOS_LINUX_MAIN
#undef main

static GtkWidget *field(EidosHost *host, uint32_t kind) {
  GHashTableIter it;
  gpointer item;
  g_hash_table_iter_init(&it, host->nodes);
  while (g_hash_table_iter_next(&it, NULL, &item)) {
    Node *n = item;
    if (n->kind == kind)
      return n->widget;
  }
  g_error("Missing field %u", kind);
}

static void settle(EidosHost *host) {
  eidos_host_drain(host);
  for (unsigned i = 0; i < 200 && g_main_context_iteration(NULL, FALSE); i++)
    ;
}

int main(void) {
  gtk_init();
  EidosHost *host = eidos_host_create_application(eidos_native_registry_create());
  GtkWidget *window = gtk_window_new();
  gtk_window_set_default_size(GTK_WINDOW(window), 420, 520);
  gtk_window_set_child(GTK_WINDOW(window), host->root);
  gtk_window_present(GTK_WINDOW(window));
  settle(host);
  const uint8_t text[] = "one\ntwo";
  EidosCommand label = {.op = EIDOS_CREATE, .id = 1000000, .parent = host->tree->id,
                        .kind = EIDOS_UI_TEXT, .text = {text, sizeof text - 1}};
  for (int selectable = 0; selectable <= 1; ++selectable) {
    label.checked = selectable;
    create(host, &label);
    Node *node = lookup(host, label.id);
    GtkLabel *widget = GTK_LABEL(node->widget);
    g_assert_cmpint(gtk_label_get_selectable(widget), ==, selectable);
    g_assert_true(gtk_label_get_wrap(widget));
    if (selectable) {
      g_assert_cmpuint(shortcuts_keyboard(host->shortcuts, node->widget, node), ==, EIDOS_KEYBOARD_TEXT_INPUT);
      gtk_label_select_region(widget, 1, 6);
      int start, end;
      g_assert_true(gtk_label_get_selection_bounds(widget, &start, &end));
      g_assert_cmpint(start, ==, 1);
      g_assert_cmpint(end, ==, 6);
    }
    remove_node(host, label.id);
  }
  GtkWidget *search = field(host, EIDOS_UI_SEARCH_FIELD);
  GtkWidget *number = field(host, EIDOS_UI_NUMBER_FIELD);
  GtkWidget *bar = field(host, EIDOS_UI_EXTENSION);
  GtkLabel *badge = GTK_LABEL(field(host, EIDOS_UI_BADGE));
  g_assert_true(GTK_IS_SEARCH_ENTRY(search));
  g_assert_true(gtk_widget_has_css_class(search, "error"));
  gtk_test_accessible_assert_property(search, GTK_ACCESSIBLE_PROPERTY_REQUIRED, TRUE);
  gtk_test_accessible_assert_property(search, GTK_ACCESSIBLE_PROPERTY_DESCRIPTION, "Invalid");
  gtk_editable_set_text(GTK_EDITABLE(search), "book");
  g_signal_emit_by_name(search, "activate");
  settle(host);
  g_assert_false(gtk_widget_has_css_class(search, "error"));
  gtk_test_accessible_assert_property(search, GTK_ACCESSIBLE_PROPERTY_DESCRIPTION, "Hint");
  g_assert_cmpstr(gtk_widget_get_tooltip_text(search), ==, "Search now");
  gtk_editable_set_text(GTK_EDITABLE(number), "-21");
  settle(host);
  g_assert_true(gtk_widget_has_css_class(bar, "linked"));
  GtkToggleButton *second = GTK_TOGGLE_BUTTON(gtk_widget_get_last_child(bar));
  gtk_toggle_button_set_active(second, TRUE);
  settle(host);
  g_assert_cmpstr(gtk_label_get_text(badge), ==, "book -21 Two true");
  g_assert_true(eidos_host_destroy(host));
  gtk_window_destroy(GTK_WINDOW(window));
  g_print("PASS: GTK fields, validation, tooltip, number, submission, segments, badge\n");
}
