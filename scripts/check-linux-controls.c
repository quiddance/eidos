#define main eidos_native_main
#include EIDOS_LINUX_MAIN
#undef main

static GPtrArray *events;
static void capture(void *context, EidosBytes bytes) {
  (void)context; g_ptr_array_add(events, g_bytes_new(bytes.data, bytes.len));
}
static void invalidate(void *context) { (void)context; }
static void slider_properties(uint8_t bytes[40], uint64_t revision, double min, double max, double value, double step) {
  control_put(bytes, revision, 8); double values[] = {min, max, value, step};
  for (size_t i = 0; i < 4; i++) { uint64_t bits; memcpy(&bits, &values[i], 8); control_put(bytes + 8 + i * 8, bits, 8); }
}
static Node *find_control(EidosHost *host, ControlKind kind) {
  GHashTableIter iter; gpointer item; g_hash_table_iter_init(&iter, host->nodes);
  while (g_hash_table_iter_next(&iter, NULL, &item)) {
    Node *node = item;
    if (node->extension.update == control_update && ((BuiltinControl *)node->extension.context)->kind == kind) return node;
  }
  g_error("Missing builtin control"); return NULL;
}
static int override_count;
static EidosNativeComponent override_slider(const char *label, EidosBytes props, EidosNativeEmit emit, EidosNativeInvalidate invalidation, void *context) {
  override_count++; return builtin_slider(label, props, emit, invalidation, context);
}
int main(void) {
  gtk_init(); events = g_ptr_array_new_with_free_func((GDestroyNotify)g_bytes_unref);
  EidosNativeRegistry *registry = eidos_native_registry_create();
  EidosHost *host = eidos_host_create(eidos_app_create(), registry);
  GtkWidget *window = gtk_window_new(); gtk_window_set_child(GTK_WINDOW(window), host->root);
  gtk_widget_realize(window); gtk_widget_allocate(host->root, 640, 800, -1, NULL); eidos_host_drain(host);
  Node *node = find_control(host, CONTROL_SLIDER);
  GtkRange *range = GTK_RANGE(node->widget);
  g_assert_cmpfloat(gtk_adjustment_get_lower(gtk_range_get_adjustment(range)), ==, -1.);
  g_assert_cmpfloat(gtk_adjustment_get_upper(gtk_range_get_adjustment(range)), ==, 1.);
  g_assert_cmpint(gtk_accessible_get_accessible_role(GTK_ACCESSIBLE(range)), ==, GTK_ACCESSIBLE_ROLE_SLIDER);
  gtk_test_accessible_assert_property(range, GTK_ACCESSIBLE_PROPERTY_VALUE_MIN, -1.);
  gtk_test_accessible_assert_property(range, GTK_ACCESSIBLE_PROPERTY_VALUE_MAX, 1.);
  gtk_range_set_value(range, -.3); eidos_host_drain(host);
  g_assert_cmpfloat(gtk_range_get_value(range), ==, -.25);
  gtk_test_accessible_assert_property(range, GTK_ACCESSIBLE_PROPERTY_VALUE_NOW, -.25);
  gtk_widget_set_sensitive(node->widget, FALSE);
  double before = ((BuiltinControl *)node->extension.context)->value;
  gtk_range_set_value(range, 1.); eidos_host_drain(host);
  g_assert_cmpfloat(((BuiltinControl *)node->extension.context)->value, ==, before);
  gtk_widget_set_sensitive(node->widget, TRUE);
  g_assert_null(builtin_control_factory("dev.eidos.slider", 2));
  g_assert_true(control_slider_valid(0, 1, .35, .1));
  g_assert_false(control_slider_valid(1e16, 1e16 + 20, 1e16, 1.5));

  uint8_t properties[40]; slider_properties(properties, 9, -2.5, 2.5, .35, .1);
  EidosNativeComponent component = builtin_slider("Range", (EidosBytes){properties, 40}, capture, invalidate, NULL);
  g_object_ref_sink(component.widget);
  g_assert_cmpuint(events->len, ==, 0);
  gtk_range_set_value(GTK_RANGE(component.widget), -.26);
  g_assert_cmpuint(events->len, ==, 1);
  gsize size; const uint8_t *event = g_bytes_get_data(g_ptr_array_index(events, 0), &size);
  g_assert_cmpuint(size, ==, 16); g_assert_cmpuint(event[0], ==, 9);
  slider_properties(properties, 10, -1, 1, .35, .1); component.update(component.context, (EidosBytes){properties, 40});
  g_assert_cmpuint(events->len, ==, 1); g_assert_cmpuint(event[0], ==, 9);
  const double tiny_minima[] = {1e16, 1e-300};
  for (size_t i = 0; i < 2; i++) {
    double lower = tiny_minima[i], upper = nextafter(lower, INFINITY);
    slider_properties(properties, 11 + i, lower, upper, lower, 0);
    component.update(component.context, (EidosBytes){properties, 40});
    g_signal_emit_by_name(component.widget, "move-slider", GTK_SCROLL_STEP_FORWARD);
    g_assert_cmpfloat(gtk_range_get_value(GTK_RANGE(component.widget)), ==, upper);
  }
  component.dispose(component.context); g_object_unref(component.widget);

  uint8_t options[36] = {0};
  control_put(options, 7, 8); control_put(options + 8, 2, 4); control_put(options + 12, 0, 4);
  for (int i = 0; i < 2; i++) {
    size_t offset = 16 + i * 10; control_put(options + offset, 1, 4); control_put(options + offset + 4, 1, 4);
    options[offset + 8] = options[offset + 9] = (uint8_t)('a' + i);
  }
  component = builtin_choice("Choice", (EidosBytes){options, sizeof(options)}, capture, invalidate, NULL);
  GtkWidget *choiceWindow = gtk_window_new(); gtk_window_set_child(GTK_WINDOW(choiceWindow), component.widget);
  gtk_widget_set_visible(choiceWindow, TRUE);
  BuiltinControl *selection = component.context;
  GtkWidget *wrapper = component.widget;
  GtkWidget *old_choice = g_object_ref(selection->choice);
  gtk_widget_activate(old_choice); // Exercise the native popup before replacing its owner.
  guint captured = events->len;
  control_put(options, 8, 8); options[24] = options[25] = 'b'; options[34] = options[35] = 'a';
  component.update(component.context, (EidosBytes){options, sizeof(options)});
  g_assert_true(component.widget == wrapper); g_assert_true(selection->choice != old_choice);
  g_assert_null(gtk_widget_get_parent(old_choice)); g_assert_false(gtk_widget_get_mapped(old_choice));
  gtk_drop_down_set_selected(GTK_DROP_DOWN(old_choice), 1);
  g_object_notify(G_OBJECT(old_choice), "selected");
  g_assert_cmpuint(events->len, ==, captured);
  GtkWidget *current_choice = selection->choice;
  control_put(options + 12, 1, 4); component.update(component.context, (EidosBytes){options, sizeof(options)});
  g_assert_true(selection->choice == current_choice); g_assert_cmpuint(events->len, ==, captured);
  g_object_unref(old_choice);
  old_choice = g_object_ref(selection->choice);
  control_put(options, 9, 8); // A -> B -> A can have equal bytes with a new revision.
  component.update(component.context, (EidosBytes){options, sizeof(options)});
  g_assert_true(selection->choice != old_choice);
  gtk_drop_down_set_selected(GTK_DROP_DOWN(old_choice), 0);
  g_object_notify(G_OBJECT(old_choice), "selected");
  g_assert_cmpuint(events->len, ==, captured);
  g_object_unref(old_choice); component.dispose(component.context); gtk_window_destroy(GTK_WINDOW(choiceWindow));

  uint8_t progress[12] = {1};
  component = builtin_progress("Progress", (EidosBytes){progress, 12}, capture, invalidate, NULL);
  GtkWidget *progressWindow = gtk_window_new(); gtk_window_set_child(GTK_WINDOW(progressWindow), component.widget);
  BuiltinControl *activity = component.context;
  g_assert_null(activity->pulse);
  /* Widget mapping is per-app and needs no focus; no full-screen interaction. */
  gtk_widget_set_visible(progressWindow, TRUE);
  g_assert_nonnull(activity->pulse);
  gtk_widget_set_visible(progressWindow, FALSE); g_assert_null(activity->pulse);
  gtk_widget_set_visible(progressWindow, TRUE); g_assert_nonnull(activity->pulse);
  progress[0] = 0; component.update(component.context, (EidosBytes){progress, 12}); g_assert_null(activity->pulse);
  progress[0] = 1; component.update(component.context, (EidosBytes){progress, 12}); g_assert_nonnull(activity->pulse);
  GSource *source = g_source_ref(activity->pulse);
  component.dispose(component.context); g_assert_true(g_source_is_destroyed(source)); g_source_unref(source);
  gtk_window_destroy(GTK_WINDOW(progressWindow));

  EidosNativeFactory progress_options = builtin_control_factory("dev.eidos.progress-options", 1);
  g_assert_nonnull(progress_options);
  g_assert_null(builtin_control_factory("dev.eidos.progress-options", 2));
  progress[0] = 3;
  component = progress_options("Progress", (EidosBytes){progress, 12}, capture, invalidate, NULL);
  activity = component.context;
  progressWindow = gtk_window_new();
  gtk_window_set_child(GTK_WINDOW(progressWindow), component.widget);
  gtk_widget_set_visible(progressWindow, TRUE);
  g_assert_nonnull(activity->pulse);
  progress[0] = 4; component.update(component.context, (EidosBytes){progress, 12});
  g_assert_null(activity->pulse);
  gtk_widget_set_visible(progressWindow, FALSE);
  gtk_widget_set_visible(progressWindow, TRUE);
  while (activity->hide_progress) g_main_context_iteration(NULL, TRUE);
  g_assert_null(activity->pulse);
  gtk_test_accessible_assert_state(component.widget, GTK_ACCESSIBLE_STATE_HIDDEN, TRUE);
  progress[0] = 2; control_put(progress + 4, UINT64_C(0x3fe0000000000000), 8);
  component.update(component.context, (EidosBytes){progress, 12});
  g_assert_cmpfloat(gtk_progress_bar_get_fraction(GTK_PROGRESS_BAR(component.widget)), ==, .5);
  progress[0] = 0; component.update(component.context, (EidosBytes){progress, 12});
  g_assert_false(activity->decorative);
  component.dispose(component.context); gtk_window_destroy(GTK_WINDOW(progressWindow));

  EidosNativeFactory separator = builtin_control_factory("dev.eidos.separator", 1);
  g_assert_nonnull(separator);
  for (uint8_t axis = 0; axis < 2; axis++) {
    uint8_t props[4] = {axis};
    component = separator("", (EidosBytes){props, 4}, capture, invalidate, NULL);
    g_object_ref_sink(component.widget);
    g_assert_false(gtk_widget_get_can_target(component.widget));
    g_assert_false(gtk_widget_get_focusable(component.widget));
    gtk_test_accessible_assert_role(component.widget, GTK_ACCESSIBLE_ROLE_NONE);
    EidosUiSize size = component.measure(component.context, 100, 100);
    g_assert_cmpfloat(size.width, ==, axis);
    g_assert_cmpfloat(size.height, ==, 1 - axis);
    component.dispose(component.context); g_object_unref(component.widget);
  }

  EidosNativeFactory ring = builtin_control_factory("dev.eidos.progress-ring", 1);
  g_assert_nonnull(ring);
  component = ring("Loading", (EidosBytes){progress, 12}, capture, invalidate, NULL);
  activity = component.context;
  g_object_ref_sink(component.widget);
  g_assert_false(gtk_widget_get_can_target(component.widget));
  g_assert_false(gtk_widget_get_focusable(component.widget));
  gtk_test_accessible_assert_role(component.widget, GTK_ACCESSIBLE_ROLE_PROGRESS_BAR);
  gtk_test_accessible_assert_property(component.widget, GTK_ACCESSIBLE_PROPERTY_VALUE_NOW, .5);
  progress[0] = 4; control_put(progress + 4, 0, 8);
  component.update(activity, (EidosBytes){progress, 12});
  g_assert_false(activity->decorative);
  g_assert_cmpuint(activity->ring_tick, ==, 0);
  g_assert_false(gtk_test_accessible_has_property(GTK_ACCESSIBLE(component.widget), GTK_ACCESSIBLE_PROPERTY_VALUE_NOW));
  progress[0] = 5; component.update(activity, (EidosBytes){progress, 12});
  g_assert_true(activity->decorative);
  component.dispose(activity); g_object_unref(component.widget);

  g_assert_true(eidos_host_destroy(host)); gtk_window_destroy(GTK_WINDOW(window));
  registry = eidos_native_registry_create();
  eidos_native_registry_register(registry, "dev.eidos.slider", 1, override_slider);
  host = eidos_host_create(eidos_app_create(), registry);
  g_assert_cmpint(override_count, ==, 1); g_assert_true(eidos_host_destroy(host));
  g_ptr_array_unref(events);
  puts("PASS: embedded GTK semantic range, accessibility role, disabled edits, revision payloads, mapped animation disposal and factory override");
}
