#define main eidos_native_main
#include EIDOS_LINUX_MAIN
#undef main

static Node *find(EidosHost *host, const char *value) {
  GHashTableIter iter;
  gpointer item;
  g_hash_table_iter_init(&iter, host->nodes);
  while (g_hash_table_iter_next(&iter, NULL, &item)) {
    Node *node = item;
    const char *label = node->kind == EIDOS_UI_BUTTON ? gtk_button_get_label(GTK_BUTTON(node->widget))
                       : node->kind == EIDOS_UI_TEXT ? gtk_label_get_text(GTK_LABEL(node->widget)) : "";
    if (g_str_equal(label, value)) return node;
  }
  return NULL;
}
static Node *required(EidosHost *host, const char *value) {
  Node *node = find(host, value);
  g_assert_nonnull(node);
  return node;
}
static void click(EidosHost *host, const char *value) {
  g_signal_emit_by_name(required(host, value)->widget, "clicked");
  eidos_host_drain(host);
}
static void resize_host(EidosHost *host, int width) {
  gtk_widget_allocate(host->root, width, 700, -1, NULL);
  eidos_host_resize(host);
  eidos_host_drain(host);
}
static void same_frame_text_updates(void) {
  GtkWidget *window = gtk_window_new();
  GtkWidget *fixed = native_fixed_new();
  GtkWidget *label = gtk_label_new("Short");
  gtk_label_set_wrap(GTK_LABEL(label), TRUE);
  gtk_widget_set_parent(label, fixed);
  gtk_window_set_child(GTK_WINDOW(window), fixed);
  gtk_widget_realize(window);
  native_place(label, 0, 0, 140, 180);
  gtk_widget_allocate(fixed, 140, 180, -1, NULL);
  PangoLayout *layout = gtk_label_get_layout(GTK_LABEL(label));
  g_assert_cmpint(pango_layout_get_line_count(layout), ==, 1);
  gtk_label_set_text(GTK_LABEL(label), "Text changes wrap inside the same native allocation without a new outer Eidos frame.");
  gtk_widget_allocate(fixed, 140, 180, -1, NULL);
  layout = gtk_label_get_layout(GTK_LABEL(label));
  g_assert_cmpint(pango_layout_get_line_count(layout), >, 1);
  int before_height, after_height;
  pango_layout_get_pixel_size(layout, NULL, &before_height);
  PangoAttrList *attributes = pango_attr_list_new();
  pango_attr_list_insert(attributes, pango_attr_size_new(20 * PANGO_SCALE));
  gtk_label_set_attributes(GTK_LABEL(label), attributes);
  pango_attr_list_unref(attributes);
  gtk_widget_allocate(fixed, 140, 180, -1, NULL);
  pango_layout_get_pixel_size(gtk_label_get_layout(GTK_LABEL(label)), NULL, &after_height);
  g_assert_cmpint(after_height, >, before_height);
  g_assert_cmpint(gtk_widget_get_width(label), ==, 140);
  gtk_window_destroy(GTK_WINDOW(window));
}
int main(void) {
  gtk_init();
  same_frame_text_updates();
  EidosHost *host = eidos_host_create(eidos_app_create(), eidos_native_registry_create());
  GtkWidget *window = gtk_window_new();
  gtk_window_set_child(GTK_WINDOW(window), host->root);
  gtk_widget_realize(window);
  resize_host(host, 760);
  if (find(host, "Reverse layers")) {
    GtkWidget *top = required(host, "Top layer")->widget;
    g_assert_true(gtk_widget_get_last_child(gtk_widget_get_parent(top)) == top);
    GtkWidget *first = required(host, "Keyed layer 1")->widget;
    GtkWidget *last = required(host, "Keyed layer 3")->widget;
    GtkWidget *stack = gtk_widget_get_parent(gtk_widget_get_parent(last));
    g_assert_true(gtk_widget_get_last_child(stack) == gtk_widget_get_parent(last));
    click(host, "Reverse layers");
    g_assert_true(required(host, "Keyed layer 1")->widget == first);
    g_assert_true(gtk_widget_get_last_child(stack) == gtk_widget_get_parent(first));
    resize_host(host, 300);
    g_assert_nonnull(find(host, "Narrow viewport control"));
    resize_host(host, 760);
    g_assert_null(find(host, "Narrow viewport control"));
  } else {
    Node *first = required(host, "Choose card 1");
    GtkWidget *retained = first->widget;
    uint32_t a = first->parent, b = required(host, "Choose card 2")->parent;
    g_assert_cmpfloat(lookup(host, b)->frame.x, >, lookup(host, a)->frame.x);
    click(host, "Choose card 1");
    click(host, "Reverse cards");
    click(host, "Add card");
    g_assert_nonnull(find(host, "Choose card 7"));
    g_assert_nonnull(find(host, "Card 1 taps: 1"));
    click(host, "Remove last card");
    g_assert_null(find(host, "Choose card 7"));
    g_assert_true(required(host, "Choose card 1")->widget == retained);
    resize_host(host, 360);
    g_assert_cmpfloat(fabs(lookup(host, a)->frame.x - lookup(host, b)->frame.x), <, 1.);
    g_assert_cmpfloat(lookup(host, a)->frame.y, !=, lookup(host, b)->frame.y);
    click(host, "Wrapping row");
    click(host, "Item 1");
    g_assert_nonnull(find(host, "Item 1 selected."));
    click(host, "Stack");
    click(host, "Use base button");
    g_assert_nonnull(find(host, "Base button selected."));
    GtkWidget *badge = required(host, "Overlay badge")->widget;
    g_assert_true(gtk_widget_get_last_child(gtk_widget_get_parent(badge)) == badge);
  }
  g_assert_true(eidos_host_destroy(host));
  gtk_window_destroy(GTK_WINDOW(window));
  puts("PASS: Eidos GTK layout native controls, keyed identity, responsive geometry and stack order");
  return 0;
}
