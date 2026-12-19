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
static GtkWidget *menu_popup(EidosHost *h, Node *anchor) {
  GHashTableIter it;
  gpointer v;
  g_hash_table_iter_init(&it, h->menus->menus);
  while (g_hash_table_iter_next(&it, NULL, &v)) {
    EidosMenu *menu = v;
    if (menu->anchor == anchor->id && menu->popover)
      return menu->popover;
  }
  return NULL;
}
static void check_menu(EidosHost *h, Node *anchor) {
  GtkWidget *popup = menu_popup(h, anchor);
  g_assert_nonnull(popup);
  gtk_popover_popdown(GTK_POPOVER(popup));
  settle(h, 240);
}

// A popup can share its parent's clock. Only sample a frame that rendered
// the popup, and keep the compositor's presentation time separate.
typedef struct {
  GdkSurface *surface;
  gboolean rendered;
  gint64 painted;
  GdkFrameTimings *frame;
} OverlayPaint;

// Observe the emission before GTK's render handler consumes it.
static gboolean overlay_render(GSignalInvocationHint *hint, guint count,
                               const GValue *values, gpointer data) {
  (void)hint;
  (void)count;
  OverlayPaint *probe = data;
  if (g_value_get_object(values) == probe->surface)
    probe->rendered = TRUE;
  return TRUE;
}
static void overlay_after_paint(GdkFrameClock *clock, OverlayPaint *probe) {
  if (probe->rendered && !probe->painted) {
    probe->painted = g_get_monotonic_time();
    probe->frame =
        gdk_frame_timings_ref(gdk_frame_clock_get_current_timings(clock));
  }
}
static void next_event(gint64 deadline) {
  if (g_get_monotonic_time() >= deadline)
    g_error("Timed out waiting for a GTK popup frame");
  if (!g_main_context_iteration(NULL, FALSE))
    g_usleep(250);
}
static void click(EidosHost *h, const char *name) {
  Node *anchor = button(h, name);
  gboolean dropdown = g_str_equal(name, "Actions");
  gboolean timed = g_getenv("EIDOS_GTK_OVERLAY_TIMING") &&
                   (dropdown || (h->managed && (g_str_equal(name, "Open") ||
                                                g_str_equal(name, "Preview"))));
  gint64 start = timed ? g_get_monotonic_time() : 0;
  g_signal_emit_by_name(anchor->widget, "clicked");
  if (timed) {
    eidos_host_drain(h);
    gint64 deadline = start + 5 * G_TIME_SPAN_SECOND;
    while (dropdown ? !menu_popup(h, anchor) : !h->modal)
      next_event(deadline);
    GtkWidget *popup =
        dropdown ? menu_popup(h, anchor) : h->modal->surface->container;
    GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(popup));
    GdkFrameClock *clock = gdk_surface_get_frame_clock(surface);
    OverlayPaint probe = {.surface = surface};
    guint signal = g_signal_lookup("render", GDK_TYPE_SURFACE);
    gulong render =
        g_signal_add_emission_hook(signal, 0, overlay_render, &probe, NULL);
    g_assert_nonnull(clock);
    g_assert_true(render != 0);
    gulong paint = g_signal_connect(clock, "after-paint",
                                    G_CALLBACK(overlay_after_paint), &probe);
    while (!probe.painted)
      next_event(deadline);
    g_signal_handler_disconnect(clock, paint);
    g_signal_remove_emission_hook(signal, render);
    while (!gdk_frame_timings_get_complete(probe.frame) &&
           g_get_monotonic_time() < deadline)
      if (!g_main_context_iteration(NULL, FALSE))
        g_usleep(250);
    gint64 presented = gdk_frame_timings_get_presentation_time(probe.frame);
    gdk_frame_timings_unref(probe.frame);
    g_print("GTK %s click to after-paint %" G_GINT64_FORMAT " us",
            dropdown               ? "dropdown"
            : GTK_IS_WINDOW(popup) ? "dialog"
                                   : "popover",
            probe.painted - start);
    if (presented > start)
      g_print(", click to presentation %" G_GINT64_FORMAT " us\n",
              presented - start);
    else
      g_print(", presentation time unavailable\n");
  }
  settle(h, 40);
}
static void outside(EidosHost *h) {
  GtkWidget *shield = h->modal->surface->shield;
  g_assert_true(gtk_widget_pick(h->tree->widget, 1, 1, GTK_PICK_DEFAULT) ==
                shield);
  GListModel *controllers = gtk_widget_observe_controllers(shield);
  for (guint i = 0; i < g_list_model_get_n_items(controllers); i++) {
    GObject *controller = g_list_model_get_item(controllers, i);
    if (GTK_IS_GESTURE_CLICK(controller))
      g_signal_emit_by_name(controller, "pressed", 1, 1., 1.);
    g_object_unref(controller);
  }
  g_object_unref(controllers);
  settle(h, 40);
}
int main(void) {
  prefer_parallels_renderer();
  gtk_init();
  EidosHost *h = eidos_host_create_application(eidos_native_registry_create());
  GtkWidget *window = gtk_window_new();
  gtk_window_set_default_size(GTK_WINDOW(window), 420, 520);
  gtk_window_set_child(GTK_WINDOW(window), h->root);
  gtk_window_present(GTK_WINDOW(window));
  settle(h, 80);
  Node *open = button(h, "Open");
  gtk_widget_grab_focus(open->widget);
  click(h, "Open");
  g_assert_nonnull(h->modal);
  g_assert_cmpuint(h->modal->surface->kind, ==, 2);
  g_assert_cmpfloat(h->modal->frame.height, >, 20);
  g_assert_false(gtk_widget_is_sensitive(open->widget));
  outside(h);
  g_assert_true(gtk_widget_has_focus(button(h, "Done")->widget));
  g_assert_true(navigation_key(NULL, GDK_KEY_Escape, 0, 0, h->root));
  settle(h, 40);
  g_assert_null(h->modal);
  g_assert_true(gtk_widget_has_focus(open->widget));
  click(h, "Open");
  click(h, "Done");
  g_assert_null(h->modal);
  click(h, "Sheet");
  g_assert_cmpuint(h->modal->surface->kind, ==, 3);
  g_assert_cmpfloat(h->modal->frame.y + h->modal->frame.height, ==,
                    h->tree->frame.height);
  navigation_key(NULL, GDK_KEY_Escape, 0, 0, h->root);
  settle(h, 40);
  click(h, "Preview");
  g_assert_cmpuint(h->modal->surface->kind, ==, 1);
  g_assert_true(h->modal->surface->outside);
  outside(h);
  g_assert_null(h->modal);
  click(h, "Toast");
  g_assert_null(h->modal);
  g_assert_nonnull(h->surfaces);
  settle(h, 300);
  g_assert_null(h->surfaces);
  g_assert_true(open->context_menu);
  g_assert_true(overlay_context_key(NULL, GDK_KEY_Menu, 0, 0, open));
  settle(h, 50);
  check_menu(h, open);
  click(h, "Actions");
  check_menu(h, button(h, "Actions"));
  // A framework-owned window can present native transient surfaces.
  h->managed = TRUE;
  click(h, "Open");
  g_assert_true(GTK_IS_WINDOW(h->modal->surface->container));
  GtkWindow *dialog = GTK_WINDOW(h->modal->surface->container);
  g_assert_true(gtk_window_get_modal(dialog));
  g_assert_true(gtk_window_get_transient_for(dialog) == GTK_WINDOW(window));
  gtk_window_close(dialog);
  settle(h, 80);
  g_assert_null(h->modal);
  click(h, "Preview");
  g_assert_true(GTK_IS_POPOVER(h->modal->surface->container));
  gtk_popover_popdown(GTK_POPOVER(h->modal->surface->container));
  settle(h, 240);
  g_assert_null(h->modal);
  click(h, "Open");
  g_assert_true(eidos_host_destroy(h));
  gtk_window_destroy(GTK_WINDOW(window));
  g_print(
      "PASS: GTK overlays, dismissal, focus, toast and both native menus\n");
}
