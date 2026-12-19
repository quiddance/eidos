#define main eidos_native_main
#include EIDOS_LINUX_MAIN
#undef main

static void settle(EidosHost *h) {
  eidos_host_drain(h);
  gint64 until = g_get_monotonic_time() + 120000;
  do {
    while (g_main_context_iteration(NULL, FALSE)) {
    }
    g_usleep(1000);
  } while (g_get_monotonic_time() < until);
}

static GtkWidget *find_widget(EidosHost *h, guint kind, const char *text) {
  GHashTableIter it;
  gpointer v;
  g_hash_table_iter_init(&it, h->nodes);
  while (g_hash_table_iter_next(&it, NULL, &v)) {
    Node *n = v;
    if (n->kind != kind)
      continue;
    GtkWidget *w = n->widget;
    if (!text)
      return w;
    const char *label = n->caption ? gtk_label_get_text(GTK_LABEL(n->caption))
                        : GTK_IS_LABEL(w) ? gtk_label_get_text(GTK_LABEL(w))
                        : GTK_IS_BUTTON(w)
                            ? gtk_button_get_label(GTK_BUTTON(w))
                            : gtk_check_button_get_label(GTK_CHECK_BUTTON(w));
    if (!g_strcmp0(label, text))
      return w;
  }
  g_error("Missing node %u %s", kind, text ? text : "");
}

static void click(EidosHost *h, const char *label) {
  g_signal_emit_by_name(find_widget(h, EIDOS_UI_BUTTON, label), "clicked");
  settle(h);
}

static void marks(EidosHost *h) {
  GtkCheckButton *one = GTK_CHECK_BUTTON(find_widget(h, EIDOS_UI_RADIO, "One"));
  GtkCheckButton *two = GTK_CHECK_BUTTON(find_widget(h, EIDOS_UI_RADIO, "Two"));
  GtkCheckButton *all =
      GTK_CHECK_BUTTON(find_widget(h, EIDOS_UI_CHECKBOX, "Select all tools"));
  g_assert_true(gtk_check_button_get_active(one));
  g_assert_true(gtk_check_button_get_inconsistent(all));
  gtk_widget_activate(GTK_WIDGET(two));
  settle(h);
  g_assert_false(gtk_check_button_get_active(one));
  g_assert_true(gtk_check_button_get_active(two));
  gtk_widget_activate(GTK_WIDGET(all));
  settle(h);
  g_assert_false(gtk_check_button_get_inconsistent(all));
  g_assert_true(gtk_check_button_get_active(all));
  find_widget(h, EIDOS_UI_TEXT, "Mode 2 tools 2");
  gtk_widget_activate(find_widget(h, EIDOS_UI_CHECKBOX, "Brush"));
  settle(h);
  g_assert_true(gtk_check_button_get_inconsistent(all));
  find_widget(h, EIDOS_UI_TEXT, "Mode 2 tools 1");
}

static void password(EidosHost *h) {
  GtkWidget *field = find_widget(h, EIDOS_UI_SECURE_INPUT, NULL);
  g_assert_true(GTK_IS_PASSWORD_ENTRY(field));
  gtk_editable_set_text(GTK_EDITABLE(field), "sample");
  settle(h);
  click(h, "Show password");
  field = find_widget(h, EIDOS_UI_SECURE_INPUT, NULL);
  g_assert_true(GTK_IS_ENTRY(field));
  g_assert_cmpstr(gtk_editable_get_text(GTK_EDITABLE(field)), ==, "sample");
  gtk_editable_set_text(GTK_EDITABLE(field), "changed");
  settle(h);
  click(h, "Hide password");
  field = find_widget(h, EIDOS_UI_SECURE_INPUT, NULL);
  g_assert_true(GTK_IS_PASSWORD_ENTRY(field));
  g_assert_cmpstr(gtk_editable_get_text(GTK_EDITABLE(field)), ==, "changed");
}

static void tags(EidosHost *h) {
  GtkEditable *entry = GTK_EDITABLE(find_widget(h, EIDOS_UI_INPUT, NULL));
  gtk_editable_set_text(entry, "  Ink  ");
  settle(h);
  g_signal_emit_by_name(entry, "activate");
  settle(h);
  find_widget(h, EIDOS_UI_TEXT, "Ink");
  g_assert_cmpstr(gtk_editable_get_text(entry), ==, "");
  gtk_editable_set_text(entry, "Ink");
  settle(h);
  click(h, "Add tag");
  find_widget(h, EIDOS_UI_TEXT, "Tags 1");
  GtkWidget *remove = find_widget(h, EIDOS_UI_CONTENT_BUTTON, NULL);
  gtk_test_accessible_assert_property(remove, GTK_ACCESSIBLE_PROPERTY_LABEL,
                                      "Remove Ink");
  g_signal_emit_by_name(remove, "clicked");
  settle(h);
  find_widget(h, EIDOS_UI_TEXT, "Tags 0");
}

int main(void) {
  gtk_init();
  EidosHost *h = eidos_host_create_application(eidos_native_registry_create());
  GtkWindow *window = GTK_WINDOW(gtk_window_new());
  gtk_window_set_default_size(window, 520, 900);
  gtk_window_set_child(window, h->root);
  gtk_window_present(window);
  settle(h);
  marks(h);
  password(h);
  tags(h);
  GtkWidget *bold = find_widget(h, EIDOS_UI_BUTTON, "Bold");
  GtkWidget *help = find_widget(h, EIDOS_UI_BUTTON, "Help");
  gtk_test_accessible_assert_state(bold, GTK_ACCESSIBLE_STATE_PRESSED,
                                   GTK_ACCESSIBLE_TRISTATE_FALSE);
  g_assert_true(GTK_IS_TOGGLE_BUTTON(bold));
  g_assert_true(GTK_IS_LINK_BUTTON(help));
  gtk_test_accessible_assert_role(help, GTK_ACCESSIBLE_ROLE_LINK);
  g_assert_false(gtk_link_button_get_visited(GTK_LINK_BUTTON(help)));
  GtkWidget *more = find_widget(h, EIDOS_UI_BUTTON, "More");
  g_assert_true(gtk_widget_has_css_class(gtk_widget_get_parent(more), "linked"));
  click(h, "Bold");
  gtk_test_accessible_assert_state(bold, GTK_ACCESSIBLE_STATE_PRESSED,
                                   GTK_ACCESSIBLE_TRISTATE_TRUE);
  click(h, "Help");
  g_assert_true(gtk_link_button_get_visited(GTK_LINK_BUTTON(help)));
  click(h, "Save");
  find_widget(h, EIDOS_UI_TEXT, "Actions true true true");
  GHashTableIter it;
  gpointer v;
  click(h, "Advance");
  find_widget(h, EIDOS_UI_TEXT, "2 of 2 · Send · Current");
  GtkProgressBar *steps = NULL;
  int bars = 0;
  g_hash_table_iter_init(&it, h->nodes);
  while (g_hash_table_iter_next(&it, NULL, &v)) {
    GtkWidget *w = ((Node *)v)->widget;
    if (GTK_IS_PROGRESS_BAR(w)) {
      bars++;
      if (gtk_progress_bar_get_fraction(GTK_PROGRESS_BAR(w)) == .5)
        steps = GTK_PROGRESS_BAR(w);
    }
  }
  g_assert_cmpint(bars, ==, 2);
  g_assert_nonnull(steps);
  click(h, "Advance");
  g_assert_cmpfloat(gtk_progress_bar_get_fraction(steps), ==, 1.);
  click(h, "Fail");
  find_widget(h, EIDOS_UI_TEXT, "Offline");
  click(h, "Retry");
  find_widget(h, EIDOS_UI_TEXT, "Recovered");
  g_assert_true(eidos_host_destroy(h));
  gtk_window_destroy(window);
  g_print("PASS: GTK catalog controls\n");
}
