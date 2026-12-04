#define main eidos_native_main
#include EIDOS_LINUX_MAIN
#undef main
static void settle(void) {
  gint64 end = g_get_monotonic_time() + 300000;
  while (g_get_monotonic_time() < end) {
    while (g_main_context_iteration(NULL, FALSE)) {
    }
    g_usleep(5000);
  }
}
static Node *find(EidosHost *h, uint32_t kind, const char *value) {
  GHashTableIter it;
  gpointer item;
  Node *best = NULL;
  g_hash_table_iter_init(&it, h->nodes);
  while (g_hash_table_iter_next(&it, NULL, &item)) {
    Node *n = item;
    if (n->kind != kind)
      continue;
    const char *t =
        kind == EIDOS_UI_BUTTON ? gtk_button_get_label(GTK_BUTTON(n->widget))
        : kind == EIDOS_UI_INPUT
            ? gtk_editable_get_text(GTK_EDITABLE(n->widget))
        : kind == EIDOS_UI_TOGGLE
            ? gtk_check_button_get_label(GTK_CHECK_BUTTON(n->widget))
            : "";
    if ((!value || g_str_equal(t, value)) && (!best || n->id < best->id))
      best = n;
  }
  g_assert_nonnull(best);
  return best;
}
static void click(EidosHost *h, const char *name) {
  g_signal_emit_by_name(find(h, EIDOS_UI_BUTTON, name)->widget, "clicked");
  settle();
}
static unsigned anchor(EidosHost *h, Node *v) {
  GHashTableIter it;
  gpointer item;
  g_hash_table_iter_init(&it, h->nodes);
  while (g_hash_table_iter_next(&it, NULL, &item)) {
    Node *n = item;
    if (n->kind != EIDOS_UI_TEXT || n->parent < 0)
      continue;
    Node *p = lookup(h, n->parent);
    if (p->parent == (int32_t)v->id && p->frame.y <= v->frame.y + .1 &&
        p->frame.y + p->frame.height > v->frame.y + .1) {
      unsigned index;
      g_assert_cmpint(
          sscanf(gtk_label_get_text(GTK_LABEL(n->widget)), "Row %u:", &index),
          ==, 1);
      return index;
    }
  }
  g_error("No visible anchor");
  return 0;
}
int main(void) {
  gtk_init();
  EidosHost *h = g_new0(EidosHost, 1);
  h->app = eidos_app_create();
  h->nodes =
      g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, node_free);
  GtkApplication *app =
      gtk_application_new("dev.eidos.virtualcheck", G_APPLICATION_NON_UNIQUE);
  g_assert(g_application_register(G_APPLICATION(app), NULL, NULL));
  activate(app, h);
  settle();
  Node *v = find(h, EIDOS_UI_VIRTUAL_LIST, NULL);
  g_assert_cmpuint(g_hash_table_size(h->nodes), <, 500);
  gtk_editable_set_text(GTK_EDITABLE(find(h, EIDOS_UI_INPUT, "100000")->widget),
                        "1000000");
  click(h, "Apply count");
  g_assert_cmpuint(v->virtual_info.item_count, ==, 1000000);
  gtk_editable_set_text(GTK_EDITABLE(find(h, EIDOS_UI_INPUT, "99999")->widget),
                        "500000");
  click(h, "Jump");
  unsigned before = anchor(h, v);
  g_assert_cmpuint(before, ==, 500000);
  g_assert_cmpuint(g_hash_table_size(h->nodes), <, 500);
  GtkAdjustment *a =
      gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(v->widget));
  g_assert_cmpfloat(gtk_adjustment_get_upper(a), <=, 1000001.);
  gtk_check_button_set_active(
      GTK_CHECK_BUTTON(
          find(h, EIDOS_UI_TOGGLE, "Narrow viewport (240 points)")->widget),
      TRUE);
  settle();
  g_assert_cmpuint(anchor(h, v), ==, before);
  click(h, "Expand / collapse record");
  g_assert_cmpuint(anchor(h, v), ==, before);
  double previous = v->virtual_info.offset;
  wheel(NULL, 0, 1, v);
  settle();
  g_assert_cmpfloat(fabs(v->virtual_info.offset - previous), <, 150.);
  gtk_adjustment_set_value(a, gtk_adjustment_get_upper(a) -
                                  gtk_adjustment_get_page_size(a));
  settle();
  g_assert_cmpuint(anchor(h, v), >, 999900);
  g_assert_cmpuint(g_hash_table_size(h->nodes), <, 500);
  GtkWindow *w = gtk_application_get_windows(app)->data;
  gtk_window_destroy(w);
  settle();
  g_object_unref(app);
  puts("PASS: million variable rows, bounded native views/track, jump, width "
       "anchor, logical wheel and native thumb");
  return 0;
}
