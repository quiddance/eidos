#define main eidos_native_main
#include EIDOS_LINUX_MAIN
#undef main
#include "environment.h"
#include <time.h>
extern int32_t eidos_bench_config(uint32_t, uint64_t);
extern int32_t eidos_bench_action(uint32_t, double);
static uint64_t now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000000000ULL + t.tv_nsec;
}
static void values(uint64_t *v) {
  printf("[");
  for (unsigned i = 0; i < 200; i++)
    printf("%s%llu", i ? "," : "", (unsigned long long)v[i]);
  printf("]");
}
static void settle(EidosHost *h) {
  for (unsigned i = 0; i < 64; i++) {
    flush(h);
    if (!h->pending)
      break;
    g_source_remove(h->pending);
    h->pending = 0;
    pump(h);
  }
}
static Node *kind(EidosHost *h, uint32_t k) {
  GHashTableIter it;
  gpointer item;
  g_hash_table_iter_init(&it, h->nodes);
  while (g_hash_table_iter_next(&it, NULL, &item)) {
    Node *n = item;
    if (n->kind == k)
      return n;
  }
  g_error("Missing benchmark node");
  return NULL;
}
static size_t anchor(EidosHost *h, Node *v) {
  GHashTableIter it;
  gpointer item;
  g_hash_table_iter_init(&it, h->nodes);
  while (g_hash_table_iter_next(&it, NULL, &item)) {
    Node *n = item;
    if (n->kind != EIDOS_UI_TEXT)
      continue;
    Node *p = n;
    while (p->parent >= 0 && p->parent != (int32_t)v->id)
      p = lookup(h, p->parent);
    if (p->parent == (int32_t)v->id && p->frame.y <= v->frame.y + .1 &&
        p->frame.y + p->frame.height > v->frame.y + .1) {
      size_t i;
      g_assert_cmpint(
          sscanf(gtk_label_get_text(GTK_LABEL(n->widget)), "Row %zu:", &i), ==,
          1);
      return i;
    }
  }
  g_error("Missing anchor");
  return 0;
}
static EidosHost *make(GtkApplication *app, unsigned kindValue, size_t count) {
  g_assert(eidos_bench_config(kindValue, count));
  EidosHost *h = g_new0(EidosHost, 1);
  h->app = eidos_app_create();
  g_assert_nonnull(h->app);
  h->nodes =
      g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, node_free);
  activate(app, h);
  gtk_window_set_decorated(gtk_application_get_windows(app)->data, FALSE);
  gint64 end = g_get_monotonic_time() + 100000;
  while (g_get_monotonic_time() < end) {
    while (g_main_context_iteration(NULL, FALSE)) {
    }
    g_usleep(1000);
  }
  GtkWindow *window = gtk_application_get_windows(app)->data;
  int desired_height = kindValue ? 600 : 480,
      desired_width = kindValue ? 800 : 360;
  gtk_widget_set_size_request(h->root, desired_width, desired_height);
  gtk_window_set_default_size(window, desired_width, desired_height);
  end = g_get_monotonic_time() + 100000;
  while (g_get_monotonic_time() < end) {
    while (g_main_context_iteration(NULL, FALSE)) {
    }
    g_usleep(1000);
  }
  settle(h);
  g_assert_cmpint(gtk_widget_get_height(h->root), ==, desired_height);
  return h;
}
int main(void) {
  gtk_init();
  GtkApplication *app =
      gtk_application_new("dev.eidos.nativebench", G_APPLICATION_NON_UNIQUE);
  g_assert(g_application_register(G_APPLICATION(app), NULL, NULL));
  printf("{");
  environment();
  printf("\"implementation\":\"eidos-gtk-cairo\",\"unit\":\"ns\",\"warmup\":20,"
         "\"samples\":200,\"presentation_measured\":false,\"list\":[");
  const size_t counts[] = {1000, 100000, 1000000};
  const char *names[] = {"forward", "jump", "expand", "resize"};
  gboolean comma = FALSE;
  for (unsigned c = 0; c < 3; c++)
    for (unsigned op = 0; op < 4; op++) {
      EidosHost *h = make(app, 0, counts[c]);
      Node *v = kind(h, EIDOS_UI_VIRTUAL_LIST);
      uint64_t samples[200];
      size_t maximum = 0;
      for (unsigned i = 0; i < 220; i++) {
        size_t first = op == 2 ? anchor(h, v) : 0;
        uint64_t start = now();
        if (op == 0)
          check(h, eidos_ui_scroll(h->app, v->id, v->virtual_info.offset + 80,
                                   v->sent_width, v->sent_height));
        if (op == 1)
          g_assert(eidos_bench_action(
              1, (double)(size_t)(counts[c] * (i % 2 ? .25 : .75))));
        if (op == 2)
          g_assert(eidos_bench_action(2, first));
        if (op == 3)
          g_assert(eidos_bench_action(3, i % 2 ? 360 : 240));
        settle(h);
        uint64_t elapsed = now() - start;
        if (i >= 20)
          samples[i - 20] = elapsed;
        maximum = MAX(maximum, g_hash_table_size(h->nodes));
      }
      printf("%s{\"records\":%zu,\"operation\":\"%s\",\"viewport\":[%.9g,%.9g],"
             "\"max_native_views\":%zu,\"raw\":",
             comma ? "," : "", counts[c], names[op], v->sent_width,
             v->sent_height, maximum);
      values(samples);
      printf("}");
      comma = TRUE;
      gtk_window_destroy(gtk_application_get_windows(app)->data);
    }
  printf("],\"drawing\":[");
  const size_t groups[] = {100, 1000, 10000};
  comma = FALSE;
  for (unsigned c = 0; c < 3; c++) {
    EidosHost *h = make(app, 1, groups[c]);
    Node *canvas = kind(h, EIDOS_UI_CANVAS);
    cairo_surface_t *surface =
        cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 800, 600);
    cairo_t *cr = cairo_create(surface);
    uint64_t update[200], paint[200];
    for (unsigned i = 0; i < 220; i++) {
      uint64_t start = now();
      g_assert(eidos_bench_action(4, i));
      settle(h);
      uint64_t elapsed = now() - start;
      if (i >= 20)
        update[i - 20] = elapsed;
      start = now();
      drawing_paint(&canvas->drawing, cr, 800, 600);
      cairo_surface_flush(surface);
      elapsed = now() - start;
      if (i >= 20)
        paint[i - 20] = elapsed;
      g_assert_cmpint(cairo_status(cr), ==, CAIRO_STATUS_SUCCESS);
    }
    printf("%s{\"groups\":%zu,\"bitmap\":[800,600],\"update_raw\":",
           comma ? "," : "", groups[c]);
    values(update);
    printf(",\"raw\":");
    values(paint);
    printf("}");
    comma = TRUE;
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    gtk_window_destroy(gtk_application_get_windows(app)->data);
  }
  puts("]}");
  g_object_unref(app);
  return 0;
}
