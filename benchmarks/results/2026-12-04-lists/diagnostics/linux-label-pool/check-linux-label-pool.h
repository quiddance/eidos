/* Native GTK invalidation remains authoritative after detached label reuse. */
static int label_height(GtkWidget *widget, int width) {
  int minimum, natural;
  gtk_widget_measure(widget, GTK_ORIENTATION_HORIZONTAL, -1, &minimum, &natural,
                     NULL, NULL);
  width = MAX(width, minimum);
  gtk_widget_measure(widget, GTK_ORIENTATION_VERTICAL, width, &minimum,
                     &natural, NULL, NULL);
  return natural;
}
static void label_pool_check(void) {
  LabelPool pool = {0};
  EidosAppearance appearance = {0};
  GtkCssProvider *css = NULL;
  GtkWidget *parent = native_fixed_new();
  g_object_ref_sink(parent);
  GtkWidget *window = gtk_window_new();
  gtk_window_set_default_size(GTK_WINDOW(window), 400, 400);
  native_place(parent, 0, 0, 400, 400);
  gtk_window_set_child(GTK_WINDOW(window), parent);
  gtk_window_present(GTK_WINDOW(window));
  settle();
  GtkWidget *label = gtk_label_new("Wrapped native text with several words");
  gtk_label_set_wrap(GTK_LABEL(label), TRUE);
  native_place(label, 0, 0, 300, 300);
  gtk_widget_set_parent(label, parent);
  int before = label_height(label, 100);
  label_pool_put(&pool, label, &css, appearance, GTK_OVERFLOW_VISIBLE, FALSE);
  gtk_widget_unparent(label);
  g_assert_null(gtk_widget_get_parent(label));
  g_assert_false(gtk_widget_get_mapped(label));
  EidosAppearance different = {.mask = 8, .font_size = 30};
  g_assert_null(label_pool_take(&pool, "changed", &appearance));
  g_assert_null(label_pool_take(&pool, "Wrapped native text with several words",
                                &different));
  ReusableLabel *taken = label_pool_take(
      &pool, "Wrapped native text with several words", &appearance);
  g_assert_true(taken->widget == label);
  GtkCssProvider *theme = gtk_css_provider_new();
  gtk_css_provider_load_from_data(
      theme, "#rebound {min-height:200px;} #new-parent {font-size:32px;}", -1);
  gtk_style_context_add_provider_for_display(gtk_widget_get_display(parent),
                                             GTK_STYLE_PROVIDER(theme),
                                             GTK_STYLE_PROVIDER_PRIORITY_USER);
  gtk_widget_set_name(label, "rebound");
  native_place(label, 0, 0, 300, 300);
  gtk_widget_set_parent(label, parent);
  gtk_widget_queue_resize(label);
  settle();
  GtkWidget *fresh = gtk_label_new("Wrapped native text with several words");
  gtk_label_set_wrap(GTK_LABEL(fresh), TRUE);
  gtk_widget_set_name(fresh, "rebound");
  native_place(fresh, 0, 0, 300, 300);
  gtk_widget_set_parent(fresh, parent);
  settle();
  g_assert_cmpint(label_height(label, 100), ==, label_height(fresh, 100));
  g_assert_cmpint(label_height(fresh, 100), >=, 200);
  gtk_widget_unparent(fresh);
  gtk_widget_set_name(label, "ordinary");
  gtk_widget_set_name(parent, "new-parent");
  settle();
  g_assert_cmpint(label_height(label, 100), >, before);
  gtk_style_context_remove_provider_for_display(gtk_widget_get_display(parent),
                                                GTK_STYLE_PROVIDER(theme));
  g_object_unref(theme);
  gtk_widget_unparent(label);
  reusable_label_free(taken);
  gtk_window_destroy(GTK_WINDOW(window));
  g_object_unref(parent);
  for (unsigned i = 0; i < LABEL_POOL_LIMIT + 8; i++) {
    label = gtk_label_new("bounded");
    g_object_ref_sink(label);
    label_pool_put(&pool, label, &css, appearance, GTK_OVERFLOW_VISIBLE, FALSE);
    g_object_unref(label);
  }
  g_assert_cmpuint(pool.entries.length, ==, LABEL_POOL_LIMIT);
  g_assert_cmpuint(pool.bytes, <=, LABEL_POOL_BYTES);
  gpointer weak = ((ReusableLabel *)pool.entries.head->data)->widget;
  g_object_add_weak_pointer(G_OBJECT(weak), &weak);
  label_pool_clear(&pool);
  g_assert_null(weak);
  g_assert_cmpuint(pool.bytes, ==, 0);
}
static void label_pool_host_check(EidosHost *host) {
  const char *value = "Native pooled label";
  EidosBytes bytes = {(const uint8_t *)value, strlen(value)};
  LabelInitial initial = {.text = bytes,
                          .appearance = {.mask = 8, .font_size = 20}};
  EidosCommand command = {.op = EIDOS_CREATE,
                          .kind = EIDOS_UI_TEXT,
                          .id = 10000001,
                          .parent = (int32_t)host->tree->id};
  create(host, &command, &initial);
  Node *first = lookup(host, command.id);
  appearance(first, &initial.appearance);
  GtkWidget *widget = first->widget;
  GtkCssProvider *provider = first->css;
  remove_node(host, command.id);
  g_assert_null(gtk_widget_get_parent(widget));
  command.id++;
  create(host, &command, &initial);
  Node *second = lookup(host, command.id);
  g_assert_true(second->widget == widget);
  g_assert_true(second->css == provider);
  g_assert_cmpstr(gtk_widget_get_name(widget), ==, "eidos-10000002");
  appearance(second, &initial.appearance);
  g_assert_true(second->css == provider);
  EidosAppearance reset = {0};
  appearance(second, &reset);
  g_assert_null(gtk_label_get_attributes(GTK_LABEL(widget)));
  gtk_label_set_text(GTK_LABEL(widget), "Edited native text");
  remove_node(host, command.id);
  g_assert_null(label_pool_take(&host->labels, value, &initial.appearance));
  gpointer weak = widget;
  g_object_add_weak_pointer(G_OBJECT(widget), &weak);
  label_pool_clear(&host->labels);
  g_assert_null(weak);
}
