#include "native_extensions.h"
#include <math.h>
#include <string.h>
typedef struct {
  GtkWidget *view;
  EidosNativeEmit emit;
  void *context;
  gboolean updating;
} RangeControl;
static double read_double(const uint8_t *data) {
  uint64_t bits;
  double value;
  memcpy(&bits, data, 8);
  bits = GUINT64_FROM_LE(bits);
  memcpy(&value, &bits, 8);
  return value;
}
static void update(void *context, EidosBytes properties) {
  RangeControl *range = context;
  if (properties.len != 24)
    g_error("Range properties require three doubles");
  double min = read_double(properties.data),
         max = read_double(properties.data + 8),
         value = read_double(properties.data + 16);
  if (!isfinite(min) || !isfinite(max) || !isfinite(value) || min >= max ||
      value < min || value > max)
    g_error("Invalid range properties");
  range->updating = TRUE;
  gtk_range_set_range(GTK_RANGE(range->view), min, max);
  gtk_range_set_value(GTK_RANGE(range->view), value);
  range->updating = FALSE;
}
static void changed(GtkRange *widget, gpointer context) {
  RangeControl *range = context;
  if (range->updating)
    return;
  double value = gtk_range_get_value(widget);
  uint64_t bits;
  memcpy(&bits, &value, 8);
  bits = GUINT64_TO_LE(bits);
  range->emit(range->context, (EidosBytes){(const uint8_t *)&bits, 8});
}
static EidosUiSize measure(void *context, float width, float height) {
  (void)height;
  RangeControl *range = context;
  int min, natural;
  gtk_widget_measure(range->view, GTK_ORIENTATION_VERTICAL,
                     width < 0 ? -1 : (int)width, &min, &natural, NULL, NULL);
  return (EidosUiSize){width < 0 ? 240 : MIN(width, 240), MAX(natural, 32)};
}
static void dispose(void *context) {
  RangeControl *range = context;
  g_signal_handlers_disconnect_by_data(range->view, range);
  g_free(range);
}
static EidosNativeComponent create(const char *label, EidosBytes properties,
                                   EidosNativeEmit emit,
                                   EidosNativeInvalidate invalidate,
                                   void *event_context) {
  (void)invalidate;
  RangeControl *range = g_new0(RangeControl, 1);
  range->view =
      gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 1, 0.01);
  gtk_scale_set_draw_value(GTK_SCALE(range->view), FALSE);
  gtk_accessible_update_property(GTK_ACCESSIBLE(range->view),
                                 GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
  range->emit = emit;
  range->context = event_context;
  update(range, properties);
  g_signal_connect(range->view, "value-changed", G_CALLBACK(changed), range);
  return (EidosNativeComponent){range->view, range, update, measure, dispose, NULL, NULL};
}
void register_range_control(EidosNativeRegistry *registry) {
  eidos_native_registry_register(registry, "dev.eidos.example.range", 1,
                                 create);
}
