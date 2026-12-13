#define _POSIX_C_SOURCE 200809L
#define EIDOS_EXTERNAL_HOST
#include "main.c"
#include <inttypes.h>
#include <stdio.h>
#include <time.h>

extern EidosUi *perf_create(uint32_t kind);
extern uint64_t perf_tick(uint32_t frame);
extern int32_t perf_drag(EidosUi *app, uint32_t phase, uint32_t frame);

enum { BENCH_WARMUP = 20, BENCH_SAMPLES = 120 };
typedef struct {
  GMainLoop *loop;
  GtkWidget *stage, *root, *entry, *button, *document;
  EidosHost *host;
  GtkWidget *witness;
  unsigned run, kind, frame, witness_id;
  gboolean embedded, native;
  uint64_t previous, ns[BENCH_SAMPLES], gap[BENCH_SAMPLES];
  GdkFrameTimings *timings[BENCH_SAMPLES];
} SurfaceBench;

static uint64_t bench_now(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
    g_error("clock_gettime failed");
  return (uint64_t)ts.tv_sec * UINT64_C(1000000000) + ts.tv_nsec;
}

static void bench_expect(gboolean ok, const char *message) {
  if (!ok)
    g_error("Surface benchmark: %s", message);
}

static GtkWidget *bench_native_list(SurfaceBench *b) {
  GtkWidget *scroll = gtk_scrolled_window_new();
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER,
                                 GTK_POLICY_AUTOMATIC);
  b->document = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), b->document);
  for (unsigned i = 0; i < 60; i++) {
    char *value = g_strdup_printf(
        "Report %03u / revision 000000. The latest measurements cover layout, "
        "input handling and changes to visible rows. Each label wraps across "
        "multiple lines as the window narrows. The next sample tracks changes "
        "across all visible items.\nDetails for this entry include the sample "
        "period, the current value and the previous reading.",
        i);
    GtkWidget *label = gtk_label_new(value);
    g_free(value);
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_box_append(GTK_BOX(b->document), label);
  }
  return scroll;
}

static void bench_mount(SurfaceBench *b) {
  b->native = b->run == 16;
  b->embedded = b->run >= 8 && !b->native;
  b->kind = b->native ? 2 : b->run % 8;
  b->frame = 0;
  b->witness = NULL;
  g_printerr("kind=%u embedded=%d native=%d\n", b->kind, b->embedded,
             b->native);
  if (b->embedded) {
    b->entry = gtk_entry_new();
    gtk_editable_set_text(GTK_EDITABLE(b->entry), "Settings");
    b->button = gtk_button_new_with_label("Apply");
    gtk_widget_set_parent(b->entry, b->stage);
    gtk_widget_set_parent(b->button, b->stage);
    native_place(b->entry, 16, 40, 176, 40);
    native_place(b->button, 16, 92, 110, 40);
  }
  if (b->native) {
    b->root = bench_native_list(b);
  } else {
    EidosUi *app = perf_create(b->kind);
    bench_expect(app != NULL, "fixture creation failed");
    b->host = eidos_host_create(app, eidos_native_registry_create());
    b->root = eidos_host_root(b->host);
  }
  gtk_widget_set_parent(b->root, b->stage);
  native_place(b->root, b->embedded ? 216 : 0, b->embedded ? 40 : 0, 800, 600);
  if (!b->native) {
    eidos_host_lifecycle(b->host, EIDOS_LAUNCH);
    GHashTableIter it;
    gpointer value;
    g_hash_table_iter_init(&it, b->host->nodes);
    while (g_hash_table_iter_next(&it, NULL, &value)) {
      Node *node = value;
      if (node->kind == EIDOS_UI_TEXT &&
          (!b->witness || node->id < b->witness_id)) {
        b->witness = node->widget;
        b->witness_id = node->id;
      }
    }
  }
}

static void bench_verify(SurfaceBench *b, int width) {
  bench_expect(gtk_widget_get_mapped(b->root) &&
                   gtk_widget_get_width(b->root) == width &&
                   gtk_widget_get_height(b->root) == 600,
               "invalid viewport");
  if (b->native) {
    GtkWidget *last = gtk_widget_get_last_child(b->document);
    bench_expect(gtk_widget_get_height(b->document) > 600 &&
                     gtk_widget_get_width(last) > 0 &&
                     pango_layout_get_line_count(
                         gtk_label_get_layout(GTK_LABEL(last))) > 1,
                 "native paragraphs did not wrap");
    return;
  }
  if (b->embedded)
    bench_expect(
        gtk_widget_get_first_child(b->stage) == b->entry &&
            gtk_widget_get_next_sibling(b->entry) == b->button &&
            gtk_widget_get_next_sibling(b->button) == b->root &&
            !strcmp(gtk_editable_get_text(GTK_EDITABLE(b->entry)),
                    "Settings") &&
            !strcmp(gtk_button_get_label(GTK_BUTTON(b->button)), "Apply") &&
            gtk_widget_get_width(b->entry) > 0 &&
            gtk_widget_get_height(b->button) > 0,
        "native siblings changed");
  unsigned expected[] = {1000, 500, 60, 100, 0, b->frame % 2 ? 0 : 100, 0, 100};
  unsigned labels = 0;
  GHashTableIter it;
  gpointer value;
  g_hash_table_iter_init(&it, b->host->nodes);
  while (g_hash_table_iter_next(&it, NULL, &value))
    labels += ((Node *)value)->kind == EIDOS_UI_TEXT;
  bench_expect(labels == expected[b->kind], "unexpected number of labels");
  if (b->witness)
    bench_expect(lookup(b->host, b->witness_id)->widget == b->witness,
                 "lost label identity");
  switch (b->kind) {
  case 0:
    bench_expect(strcmp(gtk_label_get_text(GTK_LABEL(b->witness)), "000") != 0,
                 "unchanged sparse label");
    break;
  case 1:
    bench_expect(gtk_widget_get_opacity(b->witness) < 1, "unchanged opacity");
    break;
  case 2:
    bench_expect(lookup(b->host, b->witness_id)->frame.width == width &&
                     pango_layout_get_line_count(
                         gtk_label_get_layout(GTK_LABEL(b->witness))) > 1,
                 "label did not follow viewport");
    break;
  case 3:
    bench_expect(lookup(b->host, b->witness_id)->frame.y > 0,
                 "keyed row did not move");
    break;
  case 4:
    bench_expect(lookup(b->host, 2)->frame.x > 0, "spring did not move");
    break;
  case 6: {
    NativeDrawing *drawing = &lookup(b->host, 1)->drawing;
    float x = 148.f + 135.f * sinf(b->frame * .055f);
    bench_expect(drawing->len == 2 &&
                     fabsf(drawing->commands[1].args[0] - x) < .1f,
                 "canvas did not follow drag");
    break;
  }
  case 7:
    bench_expect(
        !strstr(gtk_label_get_text(GTK_LABEL(b->witness)), "revision 000000."),
        "unchanged multiline text");
    break;
  }
}

static void bench_array(const char *key, const uint64_t *values,
                        unsigned count) {
  printf(",\"%s\":[", key);
  for (unsigned i = 0; i < count; ++i)
    printf("%s%" PRIu64, i ? "," : "", values[i]);
  putchar(']');
}

static void bench_finish(SurfaceBench *b) {
  uint64_t gaps[BENCH_SAMPLES];
  unsigned count = 0;
  gint64 last = 0;
  for (unsigned i = 0; i < BENCH_SAMPLES; i++) {
    GdkFrameTimings *timing = b->timings[i];
    gint64 stamp = timing && gdk_frame_timings_get_complete(timing)
                       ? gdk_frame_timings_get_presentation_time(timing)
                       : 0;
    // Require two consecutive observed timestamps. Never use predicted
    // presentation.
    if (last > 0 && stamp > last)
      gaps[count++] = (uint64_t)(stamp - last) * 1000;
    last = stamp;
    if (timing)
      gdk_frame_timings_unref(timing);
    b->timings[i] = NULL;
  }
  printf("{\"kind\":%u,\"embedded\":%s,\"native\":%s", b->kind,
         b->embedded ? "true" : "false", b->native ? "true" : "false");
  bench_array("ns", b->ns, BENCH_SAMPLES);
  bench_array("gap", b->gap, BENCH_SAMPLES);
  if (count)
    bench_array("presentation_gap_ns", gaps, count);
  puts("}");
  fflush(stdout);
  if (b->kind == 6) {
    bench_expect(perf_drag(b->host->app, 2, b->frame) == 1, "drag end failed");
    eidos_host_drain(b->host);
  }
  gtk_widget_unparent(b->root);
  if (b->host) {
    bench_expect(eidos_host_destroy(b->host), "host teardown failed");
    b->host = NULL;
  }
  if (b->embedded) {
    gtk_widget_unparent(b->entry);
    gtk_widget_unparent(b->button);
  }
}

static gboolean bench_tick(GtkWidget *stage, GdkFrameClock *clock,
                           gpointer data) {
  SurfaceBench *b = data;
  if (b->frame >= BENCH_WARMUP + BENCH_SAMPLES) {
    // Allow the final sampled frame to reach the compositor before collecting
    // timings.
    if (++b->frame < BENCH_WARMUP + BENCH_SAMPLES + 4)
      return G_SOURCE_CONTINUE;
    bench_finish(b);
    if (++b->run == 17) {
      g_main_loop_quit(b->loop);
      return G_SOURCE_REMOVE;
    }
    bench_mount(b);
    return G_SOURCE_CONTINUE;
  }
  if (!gtk_widget_get_mapped(b->root) || !gtk_widget_get_width(b->root))
    return G_SOURCE_CONTINUE;
  int width = b->kind == 2 ? 640 + abs((int)(b->frame % 80) - 40) * 4 : 800;
  uint64_t start = bench_now();
  if (b->host) {
    if (b->kind == 6)
      bench_expect(perf_drag(b->host->app, b->frame ? 1 : 0, b->frame) == 1,
                   "drag delivery failed");
    else if (b->kind != 2)
      perf_tick(b->frame);
  }
  if (b->kind == 2)
    native_place(b->root, b->embedded ? 216 : 0, b->embedded ? 40 : 0, width,
                 600);
  if (b->host && b->kind != 2)
    eidos_host_drain(b->host);
  gtk_widget_allocate(stage, gtk_widget_get_width(stage),
                      gtk_widget_get_height(stage), -1, NULL);
  if (b->host && b->kind == 2)
    eidos_host_drain(b->host);
  uint64_t end = bench_now();
  if (b->frame >= BENCH_WARMUP) {
    unsigned i = b->frame - BENCH_WARMUP;
    b->ns[i] = end - start;
    b->gap[i] = start - b->previous;
    GdkFrameTimings *timing = gdk_frame_clock_get_current_timings(clock);
    if (timing)
      b->timings[i] = gdk_frame_timings_ref(timing);
  }
  b->previous = start;
  if (b->frame == 1 || b->frame == 2 ||
      b->frame == BENCH_WARMUP + BENCH_SAMPLES - 1)
    bench_verify(b, width);
  ++b->frame;
  return G_SOURCE_CONTINUE;
}

int main(void) {
  gtk_init();
  SurfaceBench bench = {0};
  bench.loop = g_main_loop_new(NULL, FALSE);
  GtkWindow *window = GTK_WINDOW(gtk_window_new());
  gtk_window_set_title(window, "Eidos surface benchmark");
  gtk_window_set_default_size(window, 1040, 680);
  gtk_window_set_decorated(window, FALSE);
  bench.stage = native_fixed_new();
  gtk_window_set_child(window, bench.stage);
  bench_mount(&bench);
  gtk_widget_add_tick_callback(bench.stage, bench_tick, &bench, NULL);
  gtk_window_present(window);
  g_main_loop_run(bench.loop);
  gtk_window_destroy(window);
  g_main_loop_unref(bench.loop);
  return 0;
}
