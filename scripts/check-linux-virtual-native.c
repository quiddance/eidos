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
static void allocations(EidosHost *h) {
  GHashTableIter it;
  gpointer item;
  g_hash_table_iter_init(&it, h->nodes);
  while (g_hash_table_iter_next(&it, NULL, &item)) {
    Node *n = item;
    if (n->kind >= EIDOS_UI_TEXT && n->kind <= EIDOS_UI_TOGGLE) {
      int width, height;
      gtk_widget_get_size_request(n->widget, &width, &height);
      g_assert_cmpint(width, ==, -1);
      g_assert_cmpint(height, ==, -1);
      g_assert_cmpint(gtk_widget_get_width(n->widget), >, 0);
      if (n->parent >= 0) {
        Node *parent = lookup(h, n->parent);
        g_assert_cmpfloat(n->frame.y + n->frame.height, <=,
                          parent->frame.y + parent->frame.height + 1.1);
      }
    }
  }
}
static void container_insets(void) {
  GtkWidget *root = native_fixed_new(), *box = native_fixed_new();
  GtkWidget *label = gtk_label_new("Native child");
  g_object_ref_sink(root);
  gtk_widget_set_parent(box, root);
  gtk_widget_set_parent(label, box);
  GtkCssProvider *css = gtk_css_provider_new();
  gtk_css_provider_load_from_data(css, "*{border:3px solid red;padding:5px;}",
                                  -1);
  gtk_style_context_add_provider(gtk_widget_get_style_context(box),
                                 GTK_STYLE_PROVIDER(css), 600);
  native_place(root, 0, 0, 200, 200);
  native_place(box, 5, 5, 100, 100);
  native_place(label, 10, 10, 20, 20);
  gtk_widget_allocate(root, 200, 200, -1, NULL);
  graphene_rect_t bounds;
  g_assert_true(gtk_widget_compute_bounds(label, root, &bounds));
  g_assert_cmpfloat(bounds.origin.x, ==, 15);
  g_assert_cmpfloat(bounds.origin.y, ==, 15);
  g_assert_cmpfloat(bounds.size.width, ==, 20);
  int minimum, natural;
  gtk_widget_measure(box, GTK_ORIENTATION_HORIZONTAL, -1, &minimum, &natural,
                     NULL, NULL);
  g_assert_cmpint(minimum, ==, 100);
  g_assert_cmpint(natural, ==, 100);
  g_object_unref(css);
  g_object_unref(root);
}
static void intrinsic_measurements(EidosHost *h) {
  Node temporary = {.id = UINT32_MAX, .kind = EIDOS_UI_TEXT};
  temporary.widget = gtk_label_new(
      "Wrapped native text must remain intrinsic across assigned allocations. "
      "A second sentence makes narrow and wide constraints different.");
  g_object_ref_sink(temporary.widget);
  gtk_label_set_wrap(GTK_LABEL(temporary.widget), TRUE);
  g_hash_table_insert(h->nodes, GUINT_TO_POINTER(temporary.id), &temporary);
  EidosUiSize narrow = measure(h, temporary.id, 100, -1);
  EidosUiSize wide = measure(h, temporary.id, 400, -1);
  g_assert_cmpfloat(narrow.height, >, wide.height);
  native_place(temporary.widget, 0, 0, 900, 900);
  EidosUiSize unchanged = measure(h, temporary.id, 100, -1);
  g_assert_cmpfloat(unchanged.height, ==, narrow.height);
  PangoAttrList *attrs = pango_attr_list_new();
  pango_attr_list_insert(attrs, pango_attr_size_new_absolute(28 * PANGO_SCALE));
  gtk_label_set_attributes(GTK_LABEL(temporary.widget), attrs);
  pango_attr_list_unref(attrs);
  EidosUiSize larger = measure(h, temporary.id, 100, -1);
  g_assert_cmpfloat(larger.height, >, narrow.height);
  gtk_label_set_text(GTK_LABEL(temporary.widget), "Short");
  g_assert_cmpfloat(measure(h, temporary.id, 100, -1).height, <, larger.height);
  GtkWidget *container = native_fixed_new();
  g_object_ref_sink(container);
  gtk_widget_set_parent(temporary.widget, container);
  gtk_widget_set_overflow(container, GTK_OVERFLOW_HIDDEN);
  native_place(temporary.widget, 3, 4, 12, 8);
  gtk_widget_allocate(container, 20, 20, -1, NULL);
  g_assert_cmpint(gtk_widget_get_width(temporary.widget), ==, 12);
  g_assert_cmpint(gtk_widget_get_height(temporary.widget), ==, 8);
  g_assert_cmpint(gtk_widget_get_overflow(container), ==, GTK_OVERFLOW_HIDDEN);
  gtk_widget_unparent(temporary.widget);
  g_object_unref(container);
  g_hash_table_steal(h->nodes, GUINT_TO_POINTER(temporary.id));
  g_object_unref(temporary.widget);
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
  container_insets();
  intrinsic_measurements(h);
  allocations(h);
  GtkSettings *settings = gtk_widget_get_settings(h->root);
  char *original_font = NULL, *original_theme = NULL;
  int original_dpi;
  gboolean original_dark;
  g_object_get(settings, "gtk-font-name", &original_font, "gtk-theme-name",
               &original_theme, "gtk-xft-dpi", &original_dpi,
               "gtk-application-prefer-dark-theme", &original_dark, NULL);
  g_object_set(settings, "gtk-font-name", "Sans 20", "gtk-theme-name",
               "Adwaita", "gtk-xft-dpi", 144 * 1024,
               "gtk-application-prefer-dark-theme", !original_dark, NULL);
  settle();
  allocations(h);
  g_object_set(settings, "gtk-font-name", original_font, "gtk-theme-name",
               original_theme, "gtk-xft-dpi", original_dpi,
               "gtk-application-prefer-dark-theme", original_dark, NULL);
  g_free(original_font);
  g_free(original_theme);
  settle();
  allocations(h);
  Node *v = find(h, EIDOS_UI_VIRTUAL_LIST, NULL);
  g_assert_cmpuint(g_hash_table_size(h->nodes), <, 500);
  gtk_editable_set_text(GTK_EDITABLE(find(h, EIDOS_UI_INPUT, "100000")->widget),
                        "1000000");
  click(h, "Apply count");
  g_assert_cmpuint(v->virtual_info.item_count, ==, 1000000);
  gtk_editable_set_text(GTK_EDITABLE(find(h, EIDOS_UI_INPUT, "99999")->widget),
                        "500000");
  click(h, "Jump");
  allocations(h);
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
  allocations(h);
  double previous = v->virtual_info.offset;
  wheel(NULL, 0, 1, v);
  settle();
  g_assert_cmpfloat(fabs(v->virtual_info.offset - previous), <, 150.);
  gtk_adjustment_set_value(a, gtk_adjustment_get_upper(a) -
                                  gtk_adjustment_get_page_size(a));
  settle();
  g_assert_cmpuint(anchor(h, v), >, 999900);
  g_assert_cmpuint(g_hash_table_size(h->nodes), <, 500);
  click(h, "First");
  g_assert_cmpuint(anchor(h, v), ==, 0);
  gtk_editable_set_text(
      GTK_EDITABLE(
          find(h, EIDOS_UI_INPUT, "Variable height native row. ")->widget),
      "Live edited text with enough words to change wrapped row heights. ");
  settle();
  allocations(h);
  g_assert_cmpuint(anchor(h, v), ==, 0);
  gboolean edited = FALSE;
  GHashTableIter iter;
  gpointer item;
  g_hash_table_iter_init(&iter, h->nodes);
  while (g_hash_table_iter_next(&iter, NULL, &item)) {
    Node *node = item;
    if (node->kind == EIDOS_UI_TEXT &&
        strstr(gtk_label_get_text(GTK_LABEL(node->widget)),
               "Row 0: Live edited"))
      edited = TRUE;
  }
  g_assert_true(edited);
  click(h, "Last");
  g_assert_cmpuint(anchor(h, v), >, 999900);
  allocations(h);
  g_assert_cmpuint(g_hash_table_size(h->nodes), <, 500);
  GtkWindow *w = gtk_application_get_windows(app)->data;
  gtk_window_destroy(w);
  settle();
  g_object_unref(app);
  puts("PASS: million variable rows, bounded native views/track, jump, width "
       "anchor, logical wheel and native thumb");
  return 0;
}
