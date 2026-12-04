#include "host.h"
extern size_t eidos_test_cleanup_count(void);
extern size_t eidos_test_cancelled_count(void);
int main(void) {
  gtk_init();
  GtkWidget *window = gtk_window_new(),
            *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_window_set_child(GTK_WINDOW(window), box);
  EidosHost *host =
      eidos_host_create_application(eidos_native_registry_create());
  GtkWidget *root = eidos_host_root(host);
  gtk_box_append(GTK_BOX(box), root);
  g_assert_cmpint(eidos_host_destroy(host), ==, 0);
  g_assert_cmpuint(eidos_test_cleanup_count(), ==, 1);
  g_assert_true(gtk_widget_get_parent(root) == box);
  g_assert_null(gtk_widget_get_first_child(root));
  for (int i = 0; i < 50 && !eidos_test_cancelled_count(); i++) {
    while (g_main_context_iteration(NULL, FALSE)) {
    }
    g_usleep(10000);
  }
  g_assert_cmpuint(eidos_test_cancelled_count(), ==, 1);
  gtk_box_append(GTK_BOX(box),
                 gtk_label_new("Containing application survives"));
  gtk_window_destroy(GTK_WINDOW(window));
  g_print("PASS: closing failure cleaned native host and cancelled worker\n");
}
