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

static Node *find_node(EidosHost *h, guint kind, const char *label) {
  GHashTableIter it;
  gpointer v;
  g_hash_table_iter_init(&it, h->nodes);
  while (g_hash_table_iter_next(&it, NULL, &v)) {
    Node *n = v;
    if (n->kind == kind &&
        (!label || !g_strcmp0(gtk_label_get_text(GTK_LABEL(n->widget)), label)))
      return n;
  }
  g_error("Missing node %u %s", kind, label ? label : "");
}

static GtkWidget *cell(EidosHost *h, const char *value) {
  Node *n = find_node(h, EIDOS_UI_TEXT, value);
  while (n->kind != EIDOS_UI_CONTENT_BUTTON)
    n = lookup(h, n->parent);
  return n->widget;
}

static void edit(EidosHost *h) {
  GtkWidget *units = cell(h, "18");
  gtk_test_accessible_assert_property(units, GTK_ACCESSIBLE_PROPERTY_LABEL,
                                      "Units: 18");
  g_signal_emit_by_name(units, "clicked");
  settle(h);
  GtkWidget *entry = find_node(h, EIDOS_UI_INPUT, NULL)->widget;
  g_assert_cmpstr(gtk_editable_get_text(GTK_EDITABLE(entry)), ==, "18");
  gtk_editable_set_text(GTK_EDITABLE(entry), "25");
  g_signal_emit_by_name(entry, "activate");
  settle(h);
  GtkWidget *updated = cell(h, "25");
  gtk_test_accessible_assert_property(updated, GTK_ACCESSIBLE_PROPERTY_LABEL,
                                      "Units: 25");
  gtk_test_accessible_assert_state(updated, GTK_ACCESSIBLE_STATE_SELECTED,
                                   TRUE);
  g_assert_true(gtk_widget_has_focus(updated));
}

static void dates(EidosHost *h) {
  GtkCalendar *start = NULL, *end = NULL;
  GHashTableIter it;
  gpointer v;
  g_hash_table_iter_init(&it, h->nodes);
  while (g_hash_table_iter_next(&it, NULL, &v)) {
    Node *n = v;
    if (!GTK_IS_CALENDAR(n->widget))
      continue;
    GtkCalendar *calendar = GTK_CALENDAR(n->widget);
    GDateTime *date = gtk_calendar_get_date(calendar);
    if (g_date_time_get_day_of_month(date) == 5)
      start = calendar;
    else
      end = calendar;
    g_date_time_unref(date);
  }
  g_assert_nonnull(start);
  g_assert_nonnull(end);
  gtk_test_accessible_assert_property(start, GTK_ACCESSIBLE_PROPERTY_LABEL,
                                      "Stay Start");
  gtk_test_accessible_assert_property(end, GTK_ACCESSIBLE_PROPERTY_LABEL,
                                      "Stay End");
  GDateTime *day = g_date_time_new_utc(2028, 2, 14, 12, 0, 0);
  gtk_calendar_select_day(start, day);
  g_date_time_unref(day);
  settle(h);
  find_node(h, EIDOS_UI_TEXT, "Days 14–22");
  day = g_date_time_new_utc(2028, 2, 8, 12, 0, 0);
  gtk_calendar_select_day(end, day);
  g_date_time_unref(day);
  settle(h);
  find_node(h, EIDOS_UI_TEXT, "Days 14–14");
}

static graphene_point_t position(EidosHost *h, const char *label) {
  GtkWidget *widget = find_node(h, EIDOS_UI_TEXT, label)->widget;
  graphene_rect_t rect;
  g_assert_true(gtk_widget_compute_bounds(widget, h->root, &rect));
  return rect.origin;
}

int main(void) {
  gtk_init();
  EidosHost *h = eidos_host_create_application(eidos_native_registry_create());
  GtkWindow *window = GTK_WINDOW(gtk_window_new());
  gtk_window_set_default_size(window, 680, 960);
  gtk_window_set_child(window, h->root);
  gtk_window_present(window);
  settle(h);
  edit(h);
  dates(h);
  find_node(h, EIDOS_UI_TEXT, "10:01");
  g_assert_cmpfloat(position(h, "Packed").y, <, position(h, "Shipped").y);
  g_assert_cmpfloat(position(h, "Tile 0").x, <, position(h, "Tile 1").x);
  g_assert_cmpfloat(position(h, "Tile 0").y, ==, position(h, "Tile 1").y);
  gtk_window_set_default_size(window, 340, 960);
  settle(h);
  g_assert_cmpfloat(position(h, "Tile 0").x, ==, position(h, "Tile 1").x);
  g_assert_cmpfloat(position(h, "Tile 0").y, <, position(h, "Tile 1").y);
  g_assert_cmpfloat(position(h, "Start").y, <, position(h, "End").y);
  g_assert_true(eidos_host_destroy(h));
  gtk_window_destroy(window);
  g_print("PASS: GTK specialized controls\n");
}
