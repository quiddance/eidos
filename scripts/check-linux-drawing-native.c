#define main eidos_native_main
#include EIDOS_LINUX_MAIN
#undef main
#include "check-linux-text-replay.h"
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
  g_hash_table_iter_init(&it, h->nodes);
  while (g_hash_table_iter_next(&it, NULL, &item)) {
    Node *n = item;
    if (n->kind != kind)
      continue;
    const char *t =
        kind == EIDOS_UI_BUTTON ? gtk_button_get_label(GTK_BUTTON(n->widget))
        : kind == EIDOS_UI_TEXT ? gtk_label_get_text(GTK_LABEL(n->widget))
                                : "";
    if (!value || (kind == EIDOS_UI_TEXT ? g_str_has_prefix(t, value)
                                         : g_str_equal(t, value)))
      return n;
  }
  g_error("Missing node %s", value ? value : "");
  return NULL;
}
typedef struct {
  Node *node;
  gboolean removed;
} RetainedCanvas;
static void retained_draw(GtkDrawingArea *area, cairo_t *cr, int width,
                          int height, gpointer context) {
  RetainedCanvas *retained = context;
  g_assert_false(retained->removed);
  canvas_draw(area, cr, width, height, retained->node);
}
static void removed_canvas(EidosHost *host) {
  EidosCommand command = {
      .id = 10000000, .parent = host->tree->id, .kind = EIDOS_UI_CANVAS};
  create(host, &command);
  Node *node = lookup(host, command.id);
  GtkWidget *widget = g_object_ref(node->widget);
  RetainedCanvas retained = {node, FALSE};
  gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(widget), retained_draw,
                                 &retained, NULL);
  remove_node(host, command.id);
  retained.removed = TRUE;
  GtkWidget *window = gtk_window_new();
  gtk_window_set_default_size(GTK_WINDOW(window), 100, 100);
  gtk_window_set_child(GTK_WINDOW(window), widget);
  gtk_window_present(GTK_WINDOW(window));
  gtk_widget_queue_draw(widget);
  settle();
  g_assert_true(gtk_widget_get_mapped(widget));
  gtk_window_destroy(GTK_WINDOW(window));
  g_object_unref(widget);
}
int main(void) {
  gtk_init();
  verify_text_replay();
  EidosHost *h = g_new0(EidosHost, 1);
  h->app = eidos_app_create();
  h->nodes =
      g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, node_free);
  GtkApplication *app =
      gtk_application_new("dev.eidos.drawingcheck", G_APPLICATION_NON_UNIQUE);
  g_assert(g_application_register(G_APPLICATION(app), NULL, NULL));
  activate(app, h);
  settle();
  Node *n = find(h, EIDOS_UI_CANVAS, NULL);
  g_signal_emit_by_name(find(h, EIDOS_UI_BUTTON, "Next data point")->widget,
                        "clicked");
  find(h, EIDOS_UI_TEXT, "Month 5: revenue");
  GListModel *controllers = gtk_widget_observe_controllers(n->widget);
  GtkGestureDrag *drag = NULL;
  for (guint i = 0; i < g_list_model_get_n_items(controllers); i++) {
    GObject *object = g_list_model_get_item(controllers, i);
    if (GTK_IS_GESTURE_DRAG(object)) {
      drag = GTK_GESTURE_DRAG(object);
      break;
    }
    g_object_unref(object);
  }
  g_assert_nonnull(drag);
  double scale = MIN(n->frame.width / 800., n->frame.height / 600.);
  double x = (n->frame.width - 800 * scale) / 2 + 50 * scale,
         y = (n->frame.height - 600 * scale) / 2 + 200 * scale;
  drag_begin(drag, x, y, n);
  find(h, EIDOS_UI_TEXT, "Month 1: revenue");
  drag_update(drag, 2000, 0, n);
  find(h, EIDOS_UI_TEXT, "Month 12: revenue");
  drag_end(drag, 2000, 0, n);
  g_assert_false(n->pointer_down);
  g_object_unref(drag);
  g_object_unref(controllers);
  settle();
  cairo_surface_t *surface =
      cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 800, 600);
  cairo_t *cr = cairo_create(surface);
  drawing_paint(&n->drawing, cr, 800, 600);
  cairo_surface_flush(surface);
  uint32_t *pixel = (uint32_t *)cairo_image_surface_get_data(surface);
  g_assert_cmphex(pixel[300 * 800 + 10] & 0xffffff, ==, 0x152238);
  g_assert_cmpint(cairo_status(cr), ==, CAIRO_STATUS_SUCCESS);
  cairo_surface_write_to_png(surface, "/tmp/eidos-linux-drawing-canvas.png");
  cairo_destroy(cr);
  cairo_surface_destroy(surface);
  EidosDrawCommand commands[5] = {
      {.op = EIDOS_DRAW_FILL_RECT,
       .color = 0xffffffff,
       .args = {0, 0, 100, 100}},
      {.op = EIDOS_DRAW_SAVE},
      {.op = EIDOS_DRAW_CLIP_RECT, .args = {20, 20, 20, 20}},
      {.op = EIDOS_DRAW_FILL_RECT,
       .color = 0xff000080,
       .args = {0, 0, 100, 100}},
      {.op = EIDOS_DRAW_RESTORE}};
  EidosDrawing source = {100, 100, commands, 5};
  NativeDrawing copied = {0};
  drawing_set(&copied, &source);
  commands[3].color = 0;
  surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 100, 100);
  cr = cairo_create(surface);
  drawing_paint(&copied, cr, 100, 100);
  cairo_surface_flush(surface);
  pixel = (uint32_t *)cairo_image_surface_get_data(surface);
  g_assert_cmphex(pixel[10 * 100 + 10] & 0xffffff, ==, 0xffffff);
  g_assert_cmphex(pixel[30 * 100 + 30] & 0xffffff, ==, 0xff7f7f);
  drawing_paint(&copied, cr, 0, 100);
  g_assert_cmpint(cairo_status(cr), ==, CAIRO_STATUS_SUCCESS);
  EidosDrawCommand empty = {
      .op = EIDOS_DRAW_TEXT, .args = {0, 0, 14}, .text = {NULL, 0}};
  EidosDrawing empty_source = {100, 100, &empty, 1};
  drawing_set(&copied, &empty_source);
  drawing_paint(&copied, cr, 100, 100);
  g_assert_cmpint(cairo_status(cr), ==, CAIRO_STATUS_SUCCESS);
  drawing_clear(&copied);
  cairo_destroy(cr);
  cairo_surface_destroy(surface);
  removed_canvas(h);
  gtk_window_destroy(gtk_application_get_windows(app)->data);
  settle();
  g_object_unref(app);
  puts("PASS: native drawing selection/button, captured outside drag, "
       "retained-copy, clip and alpha pixels");
  return 0;
}
