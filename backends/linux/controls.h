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
typedef enum { CONTROL_SLIDER, CONTROL_PROGRESS, CONTROL_CHOICE, CONTROL_SEGMENTED, CONTROL_TABS, CONTROL_TOOLBAR, CONTROL_PROGRESS_OPTIONS, CONTROL_RING } ControlKind;
typedef struct {
  GtkWidget *view;
  GtkWidget *choice;
  GtkWidget *strip, *overflow;
  GSimpleAction *activate;
  int width;
  char *label;
  ControlKind kind;
  EidosNativeEmit emit;
  void *event_context;
  uint64_t revision;
  double min, max, value, step;
  gboolean updating, indeterminate, decorative;
  GSource *pulse, *hide_progress;
  gint64 last_pulse;
  guint ring_tick;
  GtkSettings *ring_settings;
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
static void segment_changed(GtkToggleButton *button, gpointer context) {
  BuiltinControl *c = context;
  if (c->updating || !gtk_widget_is_sensitive(c->view)) return;
  if (!gtk_toggle_button_get_active(button)) {
    // A one-item group behaves as an independent toggle in GTK.
    if (c->count == 1) {
      c->updating = TRUE;
      gtk_toggle_button_set_active(button, TRUE);
      c->updating = FALSE;
    }
    return;
  }
  guint index = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(button), "segment"));
  uint8_t bytes[12];
  control_put(bytes, c->revision, 8);
  control_put(bytes + 8, index, 4);
  c->emit(c->event_context, (EidosBytes){bytes, sizeof(bytes)});
}
typedef struct { GtkToggleButton parent; } EidosTab;
typedef struct { GtkToggleButtonClass parent; } EidosTabClass;
G_DEFINE_TYPE(EidosTab, eidos_tab, GTK_TYPE_TOGGLE_BUTTON)
static void eidos_tab_init(EidosTab *tab) { (void)tab; }
static void eidos_tab_class_init(EidosTabClass *cls) {
  gtk_widget_class_set_accessible_role(GTK_WIDGET_CLASS(cls), GTK_ACCESSIBLE_ROLE_TAB);
}

static void toolbar_activate(GSimpleAction *action, GVariant *parameter, gpointer data) {
  (void)action;
  BuiltinControl *c = data;
  guint index = g_variant_get_uint32(parameter);
  if (c->updating || index >= c->count || !gtk_widget_is_sensitive(c->view)) return;
  uint8_t bytes[12];
  control_put(bytes, c->revision, 8);
  control_put(bytes + 8, index, 4);
  c->emit(c->event_context, (EidosBytes){bytes, sizeof(bytes)});
}
static void toolbar_resize(BuiltinControl *c, int width) {
  if (c->kind != CONTROL_TOOLBAR) return;
  c->width = width;
  gtk_widget_set_visible(c->strip, TRUE);
  int natural;
  gtk_widget_measure(c->strip, GTK_ORIENTATION_HORIZONTAL, -1, NULL, &natural, NULL, NULL);
  gboolean compact = width >= 0 && natural > width;
  gtk_widget_set_visible(c->overflow, compact);
  gtk_widget_set_visible(c->strip, !compact);
}
static void update_toolbar(BuiltinControl *c, GtkStringList *labels) {
  gtk_menu_button_popdown(GTK_MENU_BUTTON(c->overflow));
  GtkWidget *child;
  while ((child = gtk_widget_get_first_child(c->strip)))
    gtk_box_remove(GTK_BOX(c->strip), child);
  GMenu *menu = g_menu_new(), *section = g_menu_new();
  for (guint i = 0; i < c->count; ++i) {
    const char *label = gtk_string_list_get_string(labels, i);
    if (!*label) {
      gtk_box_append(GTK_BOX(c->strip), gtk_separator_new(GTK_ORIENTATION_VERTICAL));
      g_menu_append_section(menu, NULL, G_MENU_MODEL(section));
      g_object_unref(section);
      section = g_menu_new();
      continue;
    }
    GtkWidget *button = gtk_button_new_with_label(label);
    gtk_widget_add_css_class(button, "flat");
    gtk_actionable_set_action_target(GTK_ACTIONABLE(button), "u", i);
    gtk_actionable_set_action_name(GTK_ACTIONABLE(button), "toolbar.activate");
    gtk_box_append(GTK_BOX(c->strip), button);
    GMenuItem *item = g_menu_item_new(label, NULL);
    g_menu_item_set_action_and_target(item, "toolbar.activate", "u", i);
    g_menu_append_item(section, item);
    g_object_unref(item);
  }
  g_menu_append_section(menu, NULL, G_MENU_MODEL(section));
  gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(c->overflow), G_MENU_MODEL(menu));
  g_object_unref(section);
  g_object_unref(menu);
  toolbar_resize(c, c->width);
}
static void disconnect_segments(BuiltinControl *c) {
  for (GtkWidget *v = gtk_widget_get_first_child(c->strip); v; v = gtk_widget_get_next_sibling(v))
    g_signal_handlers_disconnect_by_data(v, c);
}
static void update_segments(BuiltinControl *c, GtkStringList *labels, gboolean replace, guint selected) {
  GtkRoot *root = replace ? gtk_widget_get_root(c->strip) : NULL;
  GtkWidget *focus = root ? gtk_root_get_focus(root) : NULL;
  gboolean restore = focus && gtk_widget_is_ancestor(focus, c->strip);
  if (replace) {
    disconnect_segments(c);
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(c->strip)))
      gtk_box_remove(GTK_BOX(c->strip), child);
    GtkToggleButton *first = NULL;
    for (guint i = 0; i < c->count; ++i) {
      const char *label = gtk_string_list_get_string(labels, i);
      GtkWidget *segment = c->kind == CONTROL_TABS
          ? g_object_new(eidos_tab_get_type(), "label", label, NULL)
          : gtk_toggle_button_new_with_label(label);
      if (c->kind == CONTROL_TABS) gtk_widget_add_css_class(segment, "flat");
      if (first) gtk_toggle_button_set_group(GTK_TOGGLE_BUTTON(segment), first);
      else first = GTK_TOGGLE_BUTTON(segment);
      gtk_widget_set_hexpand(segment, TRUE);
      g_object_set_data(G_OBJECT(segment), "segment", GUINT_TO_POINTER(i));
      g_signal_connect(segment, "toggled", G_CALLBACK(segment_changed), c);
      gtk_box_append(GTK_BOX(c->strip), segment);
    }
  }
  guint index = 0;
  for (GtkWidget *v = gtk_widget_get_first_child(c->strip); v; v = gtk_widget_get_next_sibling(v)) {
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(v), index == selected);
    if (c->kind == CONTROL_TABS)
      gtk_accessible_update_state(GTK_ACCESSIBLE(v), GTK_ACCESSIBLE_STATE_SELECTED, index == selected, -1);
    if (restore && index == (selected == UINT32_MAX ? 0 : selected))
      gtk_widget_grab_focus(v);
    ++index;
  }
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
static void ring_draw(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer context) {
  BuiltinControl *c = context;
  double size = MIN(width, height);
  if (size <= 0) return;
  GdkRGBA ink;
  gtk_style_context_get_color(gtk_widget_get_style_context(GTK_WIDGET(area)), &ink);
  cairo_set_line_width(cr, size / 8.);
  cairo_set_source_rgba(cr, ink.red, ink.green, ink.blue, ink.alpha * .2);
  cairo_arc(cr, width / 2., height / 2., size * .4375, 0, 2 * G_PI);
  cairo_stroke(cr);
  double start = -G_PI / 2.;
  if (c->ring_tick) start += (c->last_pulse % 1000000) * (2 * G_PI / 1000000.);
  double sweep = c->value < 0 ? .3 : c->value;
  if (sweep > 0) {
    gdk_cairo_set_source_rgba(cr, &ink);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_arc(cr, width / 2., height / 2., size * .4375, start, start + 2 * G_PI * sweep);
    cairo_stroke(cr);
  }
}
static gboolean ring_frame(GtkWidget *widget, GdkFrameClock *clock, gpointer context) {
  BuiltinControl *c = context;
  c->last_pulse = gdk_frame_clock_get_frame_time(clock);
  gtk_widget_queue_draw(widget);
  return G_SOURCE_CONTINUE;
}
static void ring_sync(BuiltinControl *c) {
  gboolean enabled = FALSE;
  g_object_get(c->ring_settings, "gtk-enable-animations", &enabled, NULL);
  gboolean active = enabled && c->indeterminate && gtk_widget_get_mapped(c->view);
  if (active && !c->ring_tick)
    c->ring_tick = gtk_widget_add_tick_callback(c->view, ring_frame, c, NULL);
  else if (!active && c->ring_tick) {
    gtk_widget_remove_tick_callback(c->view, c->ring_tick);
    c->ring_tick = 0;
  }
  gtk_widget_queue_draw(c->view);
}
static void ring_motion_changed(GObject *settings, GParamSpec *property, gpointer context) {
  (void)settings; (void)property;
  ring_sync(context);
}
static void control_sync_pulse(BuiltinControl *c) {
  if (c->kind == CONTROL_RING) { ring_sync(c); return; }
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
static gboolean control_hide_progress(gpointer context) {
  BuiltinControl *c = context;
  g_clear_pointer(&c->hide_progress, g_source_unref);
  if (c->decorative && gtk_widget_get_mapped(c->view))
    gtk_accessible_update_state(GTK_ACCESSIBLE(c->view), GTK_ACCESSIBLE_STATE_HIDDEN, TRUE, -1);
  return G_SOURCE_REMOVE;
}
static void control_mapped(GtkWidget *widget, gpointer context) {
  BuiltinControl *c = context;
  control_sync_pulse(c);
  // GTK updates HIDDEN after map. Reapply only if still decorative at idle.
  if (c->decorative && gtk_widget_get_mapped(widget) && !c->hide_progress) {
    c->hide_progress = g_idle_source_new();
    g_source_set_callback(c->hide_progress, control_hide_progress, c, NULL);
    g_source_attach(c->hide_progress, g_main_context_get_thread_default());
  }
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
  } else if (c->kind == CONTROL_PROGRESS || c->kind == CONTROL_PROGRESS_OPTIONS || c->kind == CONTROL_RING) {
    uint32_t mode = (uint32_t)control_integer(&r, 4); double fraction = control_double(&r);
    if (!r.valid || r.offset != r.size || mode > (c->kind == CONTROL_RING ? 5u : c->kind == CONTROL_PROGRESS_OPTIONS ? 4u : 1u) || !isfinite(fraction) || fraction < 0 ||
        fraction > 1 || ((mode != 0 && mode != 2) && fraction != 0))
      g_error("Invalid builtin progress properties");
    gboolean decorative = mode >= 2 && !(c->kind == CONTROL_RING && mode == 4);
    if (decorative != c->decorative) {
      c->decorative = decorative;
      if (decorative)
        gtk_accessible_update_state(GTK_ACCESSIBLE(c->view), GTK_ACCESSIBLE_STATE_HIDDEN, TRUE, -1);
      else if (gtk_widget_get_mapped(c->view))
        gtk_accessible_reset_state(GTK_ACCESSIBLE(c->view), GTK_ACCESSIBLE_STATE_HIDDEN);
    }
    // Setting a zero fraction exits GTK activity mode for inactive indicators.
    c->indeterminate = mode == 1 || mode == 3;
    if (c->kind == CONTROL_RING) {
      GtkAccessible *ax = GTK_ACCESSIBLE(c->view);
      c->value = mode == 0 || mode == 2 ? fraction : -1.;
      if (c->value < 0)
        gtk_accessible_reset_property(ax, GTK_ACCESSIBLE_PROPERTY_VALUE_NOW);
      else
        gtk_accessible_update_property(ax, GTK_ACCESSIBLE_PROPERTY_VALUE_MIN, 0.,
                                       GTK_ACCESSIBLE_PROPERTY_VALUE_MAX, 1.,
                                       GTK_ACCESSIBLE_PROPERTY_VALUE_NOW, fraction, -1);
      gtk_accessible_update_state(ax, GTK_ACCESSIBLE_STATE_BUSY, c->value < 0, -1);
    } else gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(c->view), fraction);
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
    gboolean replace = !c->choice_domain || revision != c->revision || changed;
    if (c->revision && revision == c->revision && changed) {
      g_bytes_unref(domain); g_object_unref(labels); g_error("Choice domain changed without a revision");
    }
    c->updating = TRUE;
    c->revision = revision; c->count = count;
    if (c->kind == CONTROL_TOOLBAR) {
      if (selected != UINT32_MAX) g_error("Toolbar cannot have a selected item");
      if (replace) update_toolbar(c, labels);
    } else if (c->kind == CONTROL_SEGMENTED || c->kind == CONTROL_TABS) {
      update_segments(c, labels, replace, selected);
    } else if (replace) {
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
    if (c->choice) gtk_drop_down_set_selected(GTK_DROP_DOWN(c->choice), selected);
    c->updating = FALSE;
    g_clear_pointer(&c->choice_domain, g_bytes_unref); c->choice_domain = domain;
    g_object_unref(labels);
  }
}
static EidosUiSize control_measure(void *context, float width, float height) {
  (void)height; BuiltinControl *c = context;
  if (c->kind == CONTROL_RING)
    return (EidosUiSize){width >= 0 ? MIN(width, 24) : 24, height >= 0 ? MIN(height, 24) : 24};
  int minimum, natural, vertical;
  gtk_widget_measure(c->view, GTK_ORIENTATION_HORIZONTAL, -1, &minimum, &natural, NULL, NULL);
  int measured_width = (c->kind == CONTROL_CHOICE || c->kind == CONTROL_SEGMENTED) ? natural : MAX(200, natural);
  if (width >= 0) measured_width = MIN(measured_width, (int)width);
  // Taffy can probe zero width while GTK requires its horizontal minimum.
  gtk_widget_measure(c->view, GTK_ORIENTATION_VERTICAL, MAX(measured_width, minimum),
                     NULL, &vertical, NULL, NULL);
  return (EidosUiSize){measured_width, vertical};
}
static void control_dispose(void *context) {
  BuiltinControl *c = context;
  c->indeterminate = FALSE; control_sync_pulse(c);
  if (c->kind == CONTROL_RING) {
    g_signal_handlers_disconnect_by_data(c->ring_settings, c);
    g_object_unref(c->ring_settings);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(c->view), NULL, NULL, NULL);
  }
  if (c->hide_progress) {
    g_source_destroy(c->hide_progress);
    g_source_unref(c->hide_progress);
  }
  g_signal_handlers_disconnect_by_data(c->view, c);
  if (c->kind == CONTROL_SEGMENTED || c->kind == CONTROL_TABS) disconnect_segments(c);
  if (c->activate) {
    g_signal_handlers_disconnect_by_data(c->activate, c);
    g_object_unref(c->activate);
  }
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
  } else if (kind == CONTROL_PROGRESS || kind == CONTROL_PROGRESS_OPTIONS) c->view = gtk_progress_bar_new();
  else if (kind == CONTROL_RING) {
    c->view = g_object_new(GTK_TYPE_DRAWING_AREA, "accessible-role", GTK_ACCESSIBLE_ROLE_PROGRESS_BAR, NULL);
    gtk_widget_set_can_target(c->view, FALSE);
    gtk_widget_set_focusable(c->view, FALSE);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(c->view), ring_draw, c, NULL);
    c->ring_settings = g_object_ref(gtk_widget_get_settings(c->view));
    g_signal_connect(c->ring_settings, "notify::gtk-enable-animations", G_CALLBACK(ring_motion_changed), c);
  }
  else if (kind == CONTROL_TABS)
    c->view = g_object_new(GTK_TYPE_BOX, "accessible-role", GTK_ACCESSIBLE_ROLE_TAB_LIST, NULL);
  else if (kind == CONTROL_TOOLBAR)
    c->view = g_object_new(GTK_TYPE_ACTION_BAR, "accessible-role", GTK_ACCESSIBLE_ROLE_TOOLBAR, NULL);
  else c->view = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
  if (kind == CONTROL_SEGMENTED) {
    c->strip = c->view;
    gtk_widget_add_css_class(c->view, "linked");
  } else if (kind == CONTROL_TABS) {
    c->strip = c->view;
    gtk_widget_add_css_class(c->strip, "linked");
    gtk_accessible_update_property(GTK_ACCESSIBLE(c->strip), GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
    c->view = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(c->view), GTK_POLICY_AUTOMATIC, GTK_POLICY_NEVER);
    gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(c->view), TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(c->view), c->strip);
  } else if (kind == CONTROL_TOOLBAR) {
    c->width = -1;
    c->strip = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    c->overflow = gtk_menu_button_new();
    gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(c->overflow), "view-more-symbolic");
    gtk_action_bar_pack_start(GTK_ACTION_BAR(c->view), c->strip);
    gtk_action_bar_pack_end(GTK_ACTION_BAR(c->view), c->overflow);
    GSimpleActionGroup *group = g_simple_action_group_new();
    c->activate = g_simple_action_new("activate", G_VARIANT_TYPE_UINT32);
    g_signal_connect(c->activate, "activate", G_CALLBACK(toolbar_activate), c);
    g_action_map_add_action(G_ACTION_MAP(group), G_ACTION(c->activate));
    gtk_widget_insert_action_group(c->view, "toolbar", G_ACTION_GROUP(group));
    g_object_unref(group);
  }
  gtk_accessible_update_property(GTK_ACCESSIBLE(c->view), GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
  control_update(c, properties);
  if (kind == CONTROL_SLIDER) g_signal_connect(c->view, "value-changed", G_CALLBACK(control_slider_changed), c);
  else if (kind == CONTROL_PROGRESS || kind == CONTROL_PROGRESS_OPTIONS || kind == CONTROL_RING) {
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
CONTROL_FACTORY(builtin_ring, CONTROL_RING)
CONTROL_FACTORY(builtin_progress, CONTROL_PROGRESS)
CONTROL_FACTORY(builtin_progress_options, CONTROL_PROGRESS_OPTIONS)
CONTROL_FACTORY(builtin_choice, CONTROL_CHOICE)
CONTROL_FACTORY(builtin_segmented, CONTROL_SEGMENTED)
CONTROL_FACTORY(builtin_tabs, CONTROL_TABS)
CONTROL_FACTORY(builtin_toolbar, CONTROL_TOOLBAR)
#undef CONTROL_FACTORY
static void separator_draw(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer context) {
  GtkWidget *view = GTK_WIDGET(area);
  GtkStyleContext *style = gtk_widget_get_style_context(view);
  GdkRGBA ink;
  if (!gtk_style_context_lookup_color(style, "borders", &ink)) {
    gtk_style_context_get_color(style, &ink);
    ink.alpha *= .2;
  }
  gboolean vertical = GPOINTER_TO_INT(context);
  int scale = gtk_widget_get_scale_factor(view);
  double center = floor(((vertical ? width : height) * scale - 1.) / 2.) / scale;
  gdk_cairo_set_source_rgba(cr, &ink);
  if (vertical) cairo_rectangle(cr, center, 0, 1. / scale, height);
  else cairo_rectangle(cr, 0, center, width, 1. / scale);
  cairo_fill(cr);
}
static EidosUiSize separator_measure(void *context, float width, float height) {
  (void)width; (void)height;
  return GPOINTER_TO_INT(context) ? (EidosUiSize){1, 0} : (EidosUiSize){0, 1};
}
static gpointer separator_axis(EidosBytes bytes) {
  ControlReader r = {bytes.data, bytes.len, 0, bytes.data && bytes.len == 4};
  guint axis = control_integer(&r, 4);
  if (!r.valid || axis > 1) g_error("Invalid separator properties");
  return GUINT_TO_POINTER(axis);
}
static void separator_update(void *context, EidosBytes bytes) {
  if (context != separator_axis(bytes)) g_error("Separator orientation is immutable");
}
static void separator_dispose(void *context) { (void)context; }
static EidosNativeComponent builtin_separator(const char *label, EidosBytes props, EidosNativeEmit emit,
                                               EidosNativeInvalidate invalidate, void *context) {
  (void)label; (void)emit; (void)invalidate; (void)context;
  gpointer axis = separator_axis(props);
  GtkWidget *view = g_object_new(GTK_TYPE_DRAWING_AREA, "accessible-role", GTK_ACCESSIBLE_ROLE_NONE, NULL);
  gtk_widget_set_can_target(view, FALSE);
  gtk_widget_set_focusable(view, FALSE);
  gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(view), separator_draw, axis, NULL);
  return (EidosNativeComponent){view, axis, separator_update, separator_measure, separator_dispose, NULL, NULL};
}
static EidosNativeFactory builtin_control_factory(const char *name, uint32_t version) {
  if (version != 1) return NULL;
  if (!strcmp(name, "dev.eidos.separator")) return builtin_separator;
  if (!strcmp(name, "dev.eidos.tabs")) return builtin_tabs;
  if (!strcmp(name, "dev.eidos.toolbar")) return builtin_toolbar;
  if (!strcmp(name, "dev.eidos.slider")) return builtin_slider;
  if (!strcmp(name, "dev.eidos.progress-ring")) return builtin_ring;
  if (!strcmp(name, "dev.eidos.progress")) return builtin_progress;
  if (!strcmp(name, "dev.eidos.progress-options")) return builtin_progress_options;
  if (!strcmp(name, "dev.eidos.segmented")) return builtin_segmented;
  if (!strcmp(name, "dev.eidos.choice")) return builtin_choice;
  return NULL;
}
