#pragma once
#include <gtk/gtk.h>
#include <stdio.h>
#include <sys/utsname.h>
#ifndef EIDOS_BENCH_CONTEXT
#define EIDOS_BENCH_CONTEXT "unreported"
#endif
#ifndef EIDOS_BENCH_REVISION
#define EIDOS_BENCH_REVISION "unknown"
#endif
#ifndef EIDOS_BENCH_RUST
#define EIDOS_BENCH_RUST "unknown"
#endif
#ifndef EIDOS_BENCH_DIRTY
#define EIDOS_BENCH_DIRTY 1
#endif
#define EIDOS_NATIVE_VIEW_SCOPE                                                \
  "managed root, list viewport, row holders, padded columns, labels; "         \
  "excludes toolkit-owned scroll document/chrome and outer window/EidosRoot"
static void environment(void) {
  GListModel *monitors = gdk_display_get_monitors(gdk_display_get_default());
  GdkMonitor *monitor = g_list_model_get_n_items(monitors)
                            ? (GdkMonitor *)g_list_model_get_item(monitors, 0)
                            : NULL;
  int scale = monitor ? gdk_monitor_get_scale_factor(monitor) : 1;
  if (monitor)
    g_object_unref(monitor);
  struct utsname info;
  uname(&info);
  printf("\"environment\":{\"machine\":\"%s\",\"os\":\"Linux "
         "%s\",\"architecture\":\"%s\",\"toolkit\":\"GTK %u.%u.%u Cairo "
         "%s\",\"scale\":%d,\"bitmap_scale\":1,\"machine_context\":\"%s\","
         "\"build_mode\":\"release\",\"compiler\":\"%s\","
         "\"rust_compiler\":\"%s\",\"native_view_scope\":\"%s\",\"revision\":"
         "\"%s\",\"dirty\":%s},",
         info.nodename, info.release, info.machine, gtk_get_major_version(),
         gtk_get_minor_version(), gtk_get_micro_version(),
         cairo_version_string(), scale, EIDOS_BENCH_CONTEXT, __VERSION__,
         EIDOS_BENCH_RUST, EIDOS_NATIVE_VIEW_SCOPE, EIDOS_BENCH_REVISION,
         EIDOS_BENCH_DIRTY ? "true" : "false");
}
