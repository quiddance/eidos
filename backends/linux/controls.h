#pragma once
#include "native_extensions.h"
#include <math.h>
#include <string.h>

/* Builtin properties are source-coupled versioned extension snapshots. */
typedef struct {
  const uint8_t *data;
  size_t size, offset;
  gboolean valid;
} ControlReader;
static uint64_t control_integer(ControlReader *r, size_t bytes) {
  if (!r->valid || bytes > r->size - r->offset) { r->valid = FALSE; return 0; }
  uint64_t value = 0;
  for (size_t i = 0; i < bytes; i++) value |= (uint64_t)r->data[r->offset++] << (i * 8);
  return value;
}
static double control_double(ControlReader *r) {
  uint64_t bits = control_integer(r, 8); double value;
  memcpy(&value, &bits, 8); return value;
}
static char *control_text(ControlReader *r, size_t length, size_t maximum, gboolean nonempty) {
  if (!r->valid || length > maximum || length > r->size - r->offset || (nonempty && !length)) {
    r->valid = FALSE; return NULL;
  }
  const char *text = (const char *)r->data + r->offset;
  if (memchr(text, 0, length) || !g_utf8_validate(text, length, NULL)) { r->valid = FALSE; return NULL; }
  r->offset += length;
  return g_strndup(text, length);
}
static void control_put(uint8_t *bytes, uint64_t value, size_t count) {
  for (size_t i = 0; i < count; i++) bytes[i] = (uint8_t)(value >> (i * 8));
}
typedef enum { CONTROL_SLIDER, CONTROL_PROGRESS, CONTROL_CHOICE } ControlKind;
typedef struct {
  GtkWidget *view;
  GtkWidget *choice;
  char *label;
  ControlKind kind;
  EidosNativeEmit emit;
  void *event_context;
  uint64_t revision;
  double min, max, value, step;
  gboolean updating, indeterminate;
  GSource *pulse;
  gint64 last_pulse;
  guint count;
  GBytes *choice_domain;
} BuiltinControl;
static gboolean control_slider_valid(double min, double max, double value, double step) {
  double width = max - min;
  if (!isfinite(min) || !isfinite(max) || !isfinite(value) || !isfinite(width)
      || min >= max || value < min || value > max || !isfinite(step) || step < 0) return FALSE;
  if (step == 0) return TRUE;
  double magnitude = MAX(MAX(fabs(min), fabs(max)), width);
  double next = nextafter(magnitude, INFINITY);
  double spacing = isfinite(next) ? next - magnitude : magnitude - nextafter(magnitude, 0);
  return ceil(width / step) <= 1048576 && step >= spacing && min + step > min && max - step < max;
}
static double control_increment(double min, double max, double step, gboolean page) {
  if (step) return step;
  double width = max - min, magnitude = MAX(MAX(fabs(min), fabs(max)), width);
  double next = nextafter(magnitude, INFINITY);
  double spacing = isfinite(next) ? next - magnitude : magnitude - nextafter(magnitude, 0);
  return MIN(width, MAX(width / (page ? 10. : 100.), spacing));
}
static double control_snap(BuiltinControl *c, double value) {
  value = CLAMP(value, c->min, c->max);
  if (!c->step) return value;
  double index = floor((value - c->min) / c->step);
  double lower = CLAMP(c->min + index * c->step, c->min, c->max);
  double upper = CLAMP(c->min + (index + 1) * c->step, c->min, c->max);
  return value - lower < upper - value ? lower : upper;
}
static void control_slider_changed(GtkRange *range, gpointer context) {
  BuiltinControl *c = context;
  if (c->updating || !gtk_widget_is_sensitive(c->view)) return;
  double value = control_snap(c, gtk_range_get_value(range));
  c->updating = TRUE; gtk_range_set_value(range, value); c->updating = FALSE;
  if (value == c->value) return;
  c->value = value;
  uint8_t bytes[16]; uint64_t bits;
  memcpy(&bits, &value, 8); control_put(bytes, c->revision, 8); control_put(bytes + 8, bits, 8);
  c->emit(c->event_context, (EidosBytes){bytes, sizeof(bytes)});
}
static void control_choice_changed(GObject *object, GParamSpec *property, gpointer context) {
  (void)object; (void)property;
  BuiltinControl *c = context;
  if (c->updating || !gtk_widget_is_sensitive(c->view)) return;
  guint selected = gtk_drop_down_get_selected(GTK_DROP_DOWN(c->choice));
  if (selected >= c->count) return;
  uint8_t bytes[12]; control_put(bytes, c->revision, 8); control_put(bytes + 8, selected, 4);
  c->emit(c->event_context, (EidosBytes){bytes, sizeof(bytes)});
}
static gboolean control_pulse(gpointer context) {
  BuiltinControl *c = context;
  gint64 now = g_get_monotonic_time();
  double elapsed = MAX(0., (now - c->last_pulse) / 1000000.);
  c->last_pulse = now;
  /* GTK owns rendering/animation. The periodic activity hint advances by elapsed
     time, not by the number of display frames or timer deliveries. */
  gtk_progress_bar_set_pulse_step(GTK_PROGRESS_BAR(c->view), MIN(1., elapsed * .2));
  gtk_progress_bar_pulse(GTK_PROGRESS_BAR(c->view));
  return G_SOURCE_CONTINUE;
}
static void control_sync_pulse(BuiltinControl *c) {
  gboolean active = c->indeterminate && gtk_widget_get_mapped(c->view);
  if (!active && c->pulse) {
    g_source_destroy(c->pulse); g_source_unref(c->pulse); c->pulse = NULL;
  } else if (active && !c->pulse) {
    c->last_pulse = g_get_monotonic_time();
    c->pulse = g_timeout_source_new(100);
    g_source_set_callback(c->pulse, control_pulse, c, NULL);
    g_source_attach(c->pulse, g_main_context_get_thread_default());
    gtk_progress_bar_pulse(GTK_PROGRESS_BAR(c->view));
  }
}
static void control_mapped(GtkWidget *widget, gpointer context) {
  (void)widget; control_sync_pulse(context);
}
static void control_update(void *context, EidosBytes bytes) {
  BuiltinControl *c = context;
  ControlReader r = {bytes.data, bytes.len, 0, bytes.data != NULL && bytes.len <= 1048576};
  if (c->kind == CONTROL_SLIDER) {
    uint64_t revision = control_integer(&r, 8);
    double min = control_double(&r), max = control_double(&r), value = control_double(&r), step = control_double(&r);
    if (!r.valid || r.offset != r.size || !revision || !control_slider_valid(min, max, value, step))
      g_error("Invalid builtin slider properties");
    c->updating = TRUE;
    c->revision = revision; c->min = min; c->max = max; c->value = value; c->step = step;
    gtk_range_set_range(GTK_RANGE(c->view), min, max);
    gtk_range_set_increments(GTK_RANGE(c->view), control_increment(min, max, step, FALSE), control_increment(min, max, step, TRUE));
    gtk_range_set_value(GTK_RANGE(c->view), value);
    c->updating = FALSE;
  } else if (c->kind == CONTROL_PROGRESS) {
    uint32_t mode = (uint32_t)control_integer(&r, 4); double fraction = control_double(&r);
    if (!r.valid || r.offset != r.size || mode > 1 || !isfinite(fraction) || fraction < 0 || fraction > 1 || (mode == 1 && fraction != 0))
      g_error("Invalid builtin progress properties");
    c->indeterminate = mode == 1;
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(c->view), fraction);
    control_sync_pulse(c);
  } else {
    uint64_t revision = control_integer(&r, 8);
    uint32_t count = (uint32_t)control_integer(&r, 4), selected = (uint32_t)control_integer(&r, 4);
    if (!revision || count > 4096 || (selected != UINT32_MAX && selected >= count)) r.valid = FALSE;
    GtkStringList *labels = gtk_string_list_new(NULL);
    GHashTable *keys = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    for (uint32_t i = 0; i < count && r.valid; i++) {
      size_t key_size = control_integer(&r, 4), label_size = control_integer(&r, 4);
      char *key = control_text(&r, key_size, 256, TRUE);
      char *label = control_text(&r, label_size, 4096, FALSE);
      if (key && g_hash_table_contains(keys, key)) r.valid = FALSE;
      if (key) g_hash_table_add(keys, key);
      if (label) { gtk_string_list_append(labels, label); g_free(label); }
    }
    g_hash_table_unref(keys);
    if (!r.valid || r.offset != r.size) { g_object_unref(labels); g_error("Invalid builtin choice properties"); }
    GBytes *domain = g_bytes_new(bytes.data + 16, bytes.len - 16);
    gboolean changed = !c->choice_domain || !g_bytes_equal(c->choice_domain, domain);
    gboolean replace = !c->choice || revision != c->revision || changed;
    if (c->revision && revision == c->revision && changed) {
      g_bytes_unref(domain); g_object_unref(labels); g_error("Choice domain changed without a revision");
    }
    c->updating = TRUE;
    c->revision = revision; c->count = count;
    if (replace) {
      GtkRoot *root = gtk_widget_get_root(c->view);
      GtkWidget *focus = root ? gtk_root_get_focus(root) : NULL;
      gboolean restore_focus = c->choice && focus &&
          (focus == c->choice || gtk_widget_is_ancestor(focus, c->choice));
      if (c->choice) {
        // Disconnect first: an old popup action may retain the detached widget.
        g_signal_handlers_disconnect_by_data(c->choice, c);
        gtk_box_remove(GTK_BOX(c->view), c->choice);
      }
      c->choice = gtk_drop_down_new(G_LIST_MODEL(g_object_ref(labels)), NULL);
      gtk_widget_set_hexpand(c->choice, TRUE);
      gtk_accessible_update_property(GTK_ACCESSIBLE(c->choice), GTK_ACCESSIBLE_PROPERTY_LABEL, c->label, -1);
      gtk_box_append(GTK_BOX(c->view), c->choice);
      g_signal_connect(c->choice, "notify::selected", G_CALLBACK(control_choice_changed), c);
      if (restore_focus) gtk_widget_grab_focus(c->choice);
    }
    gtk_drop_down_set_selected(GTK_DROP_DOWN(c->choice), selected);
    c->updating = FALSE;
    g_clear_pointer(&c->choice_domain, g_bytes_unref); c->choice_domain = domain;
    g_object_unref(labels);
  }
}
static EidosUiSize control_measure(void *context, float width, float height) {
  (void)height; BuiltinControl *c = context;
  int minimum, natural, vertical;
  gtk_widget_measure(c->view, GTK_ORIENTATION_HORIZONTAL, -1, &minimum, &natural, NULL, NULL);
  int measured_width = c->kind == CONTROL_CHOICE ? natural : MAX(200, natural);
  if (width >= 0) measured_width = MIN(measured_width, (int)width);
  gtk_widget_measure(c->view, GTK_ORIENTATION_VERTICAL, measured_width, &minimum, &vertical, NULL, NULL);
  return (EidosUiSize){measured_width, vertical};
}
static void control_dispose(void *context) {
  BuiltinControl *c = context;
  c->indeterminate = FALSE; control_sync_pulse(c);
  g_signal_handlers_disconnect_by_data(c->view, c);
  if (c->choice) g_signal_handlers_disconnect_by_data(c->choice, c);
  g_free(c->label);
  g_clear_pointer(&c->choice_domain, g_bytes_unref);
  g_free(c);
}
static EidosNativeComponent control_create(ControlKind kind, const char *label, EidosBytes properties,
                                            EidosNativeEmit emit, void *event_context) {
  BuiltinControl *c = g_new0(BuiltinControl, 1);
  c->kind = kind; c->emit = emit; c->event_context = event_context; c->label = g_strdup(label);
  if (kind == CONTROL_SLIDER) {
    c->view = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 1, .01);
    gtk_scale_set_draw_value(GTK_SCALE(c->view), FALSE);
    gtk_range_set_round_digits(GTK_RANGE(c->view), -1);
  } else if (kind == CONTROL_PROGRESS) c->view = gtk_progress_bar_new();
  else c->view = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
  gtk_accessible_update_property(GTK_ACCESSIBLE(c->view), GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
  control_update(c, properties);
  if (kind == CONTROL_SLIDER) g_signal_connect(c->view, "value-changed", G_CALLBACK(control_slider_changed), c);
  else if (kind == CONTROL_PROGRESS) {
    g_signal_connect(c->view, "map", G_CALLBACK(control_mapped), c);
    g_signal_connect(c->view, "unmap", G_CALLBACK(control_mapped), c);
  }
  return (EidosNativeComponent){c->view, c, control_update, control_measure, control_dispose, NULL, NULL};
}
#define CONTROL_FACTORY(function, kind) \
static EidosNativeComponent function(const char *label, EidosBytes props, EidosNativeEmit emit, EidosNativeInvalidate invalidate, void *context) { \
  (void)invalidate; return control_create(kind, label, props, emit, context); \
}
CONTROL_FACTORY(builtin_slider, CONTROL_SLIDER)
CONTROL_FACTORY(builtin_progress, CONTROL_PROGRESS)
CONTROL_FACTORY(builtin_choice, CONTROL_CHOICE)
#undef CONTROL_FACTORY
static EidosNativeFactory builtin_control_factory(const char *name, uint32_t version) {
  if (version != 1) return NULL;
  if (!strcmp(name, "dev.eidos.slider")) return builtin_slider;
  if (!strcmp(name, "dev.eidos.progress")) return builtin_progress;
  if (!strcmp(name, "dev.eidos.choice")) return builtin_choice;
  return NULL;
}
