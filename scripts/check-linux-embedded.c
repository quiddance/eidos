#include "ApplicationNative.h"
#include "host.h"
#include <string.h>
static void settle(unsigned milliseconds) {
  gint64 end = g_get_monotonic_time() + milliseconds * 1000;
  do {
    while (g_main_context_iteration(NULL, FALSE)) {
    }
    g_usleep(1000);
  } while (g_get_monotonic_time() < end);
}
static GtkWidget *find(GtkWidget *root, const char *label) {
  const char *text = GTK_IS_BUTTON(root)
                         ? gtk_button_get_label(GTK_BUTTON(root))
                     : GTK_IS_LABEL(root) ? gtk_label_get_text(GTK_LABEL(root))
                     : GTK_IS_CHECK_BUTTON(root)
                         ? gtk_check_button_get_label(GTK_CHECK_BUTTON(root))
                         : "";
  if (text && !strcmp(text, label))
    return root;
  for (GtkWidget *child = gtk_widget_get_first_child(root); child;
       child = gtk_widget_get_next_sibling(child)) {
    GtkWidget *found = find(child, label);
    if (found)
      return found;
  }
  return NULL;
}
static GtkWidget *range(GtkWidget *root) {
  if (GTK_IS_SCALE(root))
    return root;
  for (GtkWidget *child = gtk_widget_get_first_child(root); child;
       child = gtk_widget_get_next_sibling(child)) {
    GtkWidget *found = range(child);
    if (found)
      return found;
  }
  return NULL;
}
static EidosHost *create_host(void) {
  EidosNativeRegistry *registry = eidos_native_registry_create();
  eidos_register_application_extensions(registry);
  EidosHost *host = eidos_host_create_application(registry);
  eidos_host_lifecycle(host, EIDOS_LAUNCH);
  return host;
}
int main(void) {
  gtk_init();
  GtkWidget *window = gtk_window_new(),
            *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_window_set_child(GTK_WINDOW(window), box);
  gtk_window_set_default_size(GTK_WINDOW(window), 1040, 600);
  EidosHost *first = create_host(), *second = create_host();
  GtkWidget *first_root = eidos_host_root(first),
            *second_root = eidos_host_root(second);
  gtk_widget_set_hexpand(first_root, TRUE);
  gtk_widget_set_hexpand(second_root, TRUE);
  gtk_box_append(GTK_BOX(box), first_root);
  gtk_box_append(GTK_BOX(box), second_root);
  gtk_window_present(GTK_WINDOW(window));
  settle(100);
  if (find(first_root, "Set value to 75")) {
    g_signal_emit_by_name(find(first_root, "Set value to 75"), "clicked");
    g_assert_cmpfloat(gtk_range_get_value(GTK_RANGE(range(first_root))), ==,
                      75);
    g_assert_cmpfloat(gtk_range_get_value(GTK_RANGE(range(second_root))), ==,
                      25);
    gtk_range_set_value(GTK_RANGE(range(first_root)), 42);
    settle(20);
    g_assert_nonnull(find(first_root, "Value: 42.0"));
    g_assert_nonnull(find(first_root, "Native events: 1"));
    GtkWidget *old = g_object_ref(range(first_root));
    gtk_check_button_set_active(
        GTK_CHECK_BUTTON(find(first_root, "Mount native range")), FALSE);
    g_assert_null(range(first_root));
    gtk_check_button_set_active(
        GTK_CHECK_BUTTON(find(first_root, "Mount native range")), TRUE);
    g_assert_true(range(first_root) != old);
    g_object_unref(old);
    gtk_range_set_value(GTK_RANGE(range(first_root)), 51);
  } else {
    g_signal_emit_by_name(find(first_root, "Load catalog"), "clicked");
    g_signal_emit_by_name(find(second_root, "Load catalog"), "clicked");
  }
  eidos_host_lifecycle(first, EIDOS_BACKGROUND);
  eidos_host_destroy(first);
  g_assert_true(gtk_widget_get_parent(first_root) == box);
  g_assert_null(gtk_widget_get_first_child(first_root));
  gtk_box_remove(GTK_BOX(box), first_root);
  if (find(second_root, "Load catalog")) {
    for (int i = 0; i < 40 && !find(second_root, "Loaded 1000 records."); i++)
      settle(50);
    g_assert_nonnull(find(second_root, "Loaded 1000 records."));
  } else
    settle(50);
  first = create_host();
  first_root = eidos_host_root(first);
  gtk_widget_set_hexpand(first_root, TRUE);
  gtk_box_append(GTK_BOX(box), first_root);
  eidos_host_lifecycle(second, EIDOS_ACTIVATE);
  eidos_host_resize(second);
  settle(50);
  eidos_host_destroy(first);
  eidos_host_destroy(second);
  gtk_window_destroy(GTK_WINDOW(window));
  settle(30);
  g_print("PASS: GTK external two-host registry, events, worker wake and "
          "queued disposal\n");
  return 0;
}
