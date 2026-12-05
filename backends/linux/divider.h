#pragma once
#include "controls.h"
typedef struct {
  GtkWidget *view;
  GtkGesture *drag;
  EidosNativeEmit emit; void *context;
  guint64 revision;
  guint axis, collapsed;
  double position, first, second, origin, pointer_origin;
  gboolean dragging, updating;
} NativeDivider;
static void divider_send(NativeDivider *d, double position) {
  if (!gtk_widget_is_sensitive(d->view) || !gtk_widget_get_mapped(d->view)) return;
  GtkWidget *parent = gtk_widget_get_parent(d->view);
  if (!parent || (d->axis ? gtk_widget_get_height(parent) : gtk_widget_get_width(parent)) - 8 - d->first - d->second <= 0) return;
  guint8 bytes[16]; control_put(bytes, d->revision, 8);
  position = CLAMP(position, 0., 1.); guint64 bits; memcpy(&bits, &position, 8); control_put(bytes + 8, bits, 8);
  d->emit(d->context, (EidosBytes){bytes, sizeof(bytes)});
}
static void divider_value(GtkRange *range, gpointer context) {
  NativeDivider *d = context;
  if (!d->updating) divider_send(d, gtk_range_get_value(range));
}
static void divider_begin(GtkGestureDrag *gesture, double x, double y, gpointer data) {
  NativeDivider *d = data;
  GtkWidget *parent = gtk_widget_get_parent(d->view); graphene_point_t zero = {0,0}, at;
  d->dragging = parent && gtk_widget_is_sensitive(d->view) && gtk_widget_compute_point(d->view, parent, &zero, &at);
  if (d->dragging) { d->origin = d->axis ? at.y : at.x; d->pointer_origin = d->origin + (d->axis ? y : x); gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_CLAIMED); }
}
static void divider_drag_point(NativeDivider *d, double local_x, double local_y) {
  GtkWidget *parent = gtk_widget_get_parent(d->view);
  if (!d->dragging || !parent || !gtk_widget_is_sensitive(d->view)) { d->dragging = FALSE; return; }
  graphene_point_t local = {(float)local_x, (float)local_y}, point;
  if (!gtk_widget_compute_point(d->view, parent, &local, &point)) { d->dragging = FALSE; return; }
  double span = (d->axis ? gtk_widget_get_height(parent) : gtk_widget_get_width(parent)) - 8 - d->first - d->second;
  double current = d->axis ? point.y : point.x;
  if (span > 0) divider_send(d, (d->origin + current - d->pointer_origin - d->first) / span);
}
static void divider_move(GtkGestureDrag *gesture, double x, double y, gpointer data) {
  (void)x; (void)y;
  GdkEventSequence *sequence = gtk_gesture_single_get_current_sequence(GTK_GESTURE_SINGLE(gesture));
  double local_x, local_y;
  if (gtk_gesture_get_point(GTK_GESTURE(gesture), sequence, &local_x, &local_y))
    divider_drag_point(data, local_x, local_y);
}
static void divider_end(GtkGestureDrag *gesture, double x, double y, gpointer data) { divider_move(gesture,x,y,data); ((NativeDivider *)data)->dragging = FALSE; }
static void divider_cancel(GtkGesture *gesture, GdkEventSequence *sequence, gpointer data) { (void)gesture; (void)sequence; ((NativeDivider *)data)->dragging = FALSE; }
static gboolean divider_key(GtkEventControllerKey *controller, guint key, guint code, GdkModifierType modifiers, gpointer data) {
  (void)controller; (void)code; NativeDivider *d = data;
  if (modifiers & (GDK_CONTROL_MASK | GDK_ALT_MASK | GDK_SUPER_MASK)) return FALSE;
  double next = d->position;
  if (key == GDK_KEY_Home) next = 0;
  else if (key == GDK_KEY_End) next = 1;
  else if (key == (d->axis ? GDK_KEY_Up : GDK_KEY_Left)) next -= .01;
  else if (key == (d->axis ? GDK_KEY_Down : GDK_KEY_Right)) next += .01;
  else return FALSE;
  divider_send(d, next); return TRUE;
}
static void divider_update(void *context, EidosBytes bytes) {
  NativeDivider *d = context; ControlReader r = {bytes.data,bytes.len,0,bytes.data && bytes.len == 40};
  guint64 revision = control_integer(&r,8); guint axis = control_integer(&r,4), collapsed = control_integer(&r,4);
  double position = control_double(&r), first = control_double(&r), second = control_double(&r);
  if (!r.valid || !revision || axis > 1 || collapsed > 2 || !isfinite(position) || position < 0 || position > 1 || !isfinite(first) || !isfinite(second) || first < 0 || second < 0) return;
  if (d->revision && d->revision != revision) d->dragging = FALSE;
  d->revision=revision; d->axis=axis; d->collapsed=collapsed; d->position=position; d->first=first; d->second=second;
  d->updating = TRUE;
  gtk_orientable_set_orientation(GTK_ORIENTABLE(d->view), axis ? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL);
  gtk_range_set_value(GTK_RANGE(d->view), position);
  d->updating = FALSE;
  gtk_widget_set_cursor_from_name(d->view, axis ? "row-resize" : "col-resize");
  gtk_accessible_update_property(GTK_ACCESSIBLE(d->view), GTK_ACCESSIBLE_PROPERTY_VALUE_MIN, 0., GTK_ACCESSIBLE_PROPERTY_VALUE_MAX, 1., GTK_ACCESSIBLE_PROPERTY_VALUE_NOW, position, -1);
}
static EidosUiSize divider_measure(void *context, float width, float height) { NativeDivider *d=context; return (EidosUiSize){width>=0?width:(d->axis?24:8),height>=0?height:(d->axis?8:24)}; }
static void divider_dispose(void *context) { NativeDivider *d=context; g_signal_handlers_disconnect_by_data(d->drag,d); g_signal_handlers_disconnect_by_data(d->view,d); g_signal_handlers_disconnect_by_data(g_object_get_data(G_OBJECT(d->view),"eidos-divider-key"),d); g_free(d); }
static EidosNativeComponent builtin_divider(const char *label,EidosBytes props,EidosNativeEmit emit,EidosNativeInvalidate invalidate,void *context) {
  (void)invalidate; NativeDivider *d=g_new0(NativeDivider,1); d->view=gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL,0,1,.01); gtk_scale_set_draw_value(GTK_SCALE(d->view),FALSE); gtk_range_set_round_digits(GTK_RANGE(d->view),-1); d->emit=emit; d->context=context;
  GtkCssProvider *appearance = gtk_css_provider_new();
  gtk_css_provider_load_from_data(appearance,
      "scale { min-width:0; min-height:0; padding:0; margin:0; } scale trough, scale slider { min-width:0; min-height:0; padding:0; margin:0; }", -1);
  gtk_style_context_add_provider(gtk_widget_get_style_context(d->view),GTK_STYLE_PROVIDER(appearance),GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  g_object_unref(appearance);
  gtk_widget_set_focusable(d->view,TRUE); gtk_accessible_update_property(GTK_ACCESSIBLE(d->view),GTK_ACCESSIBLE_PROPERTY_LABEL,label,-1);
  g_signal_connect(d->view,"value-changed",G_CALLBACK(divider_value),d);
  d->drag=gtk_gesture_drag_new(); gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(d->drag),GTK_PHASE_CAPTURE); g_signal_connect(d->drag,"drag-begin",G_CALLBACK(divider_begin),d); g_signal_connect(d->drag,"drag-update",G_CALLBACK(divider_move),d); g_signal_connect(d->drag,"drag-end",G_CALLBACK(divider_end),d); g_signal_connect(d->drag,"cancel",G_CALLBACK(divider_cancel),d); gtk_widget_add_controller(d->view,GTK_EVENT_CONTROLLER(d->drag));
  GtkEventController *key=gtk_event_controller_key_new(); gtk_event_controller_set_propagation_phase(key,GTK_PHASE_CAPTURE); g_signal_connect(key,"key-pressed",G_CALLBACK(divider_key),d); gtk_widget_add_controller(d->view,key);
  g_object_set_data(G_OBJECT(d->view),"eidos-divider-key",key);
  divider_update(d,props); return (EidosNativeComponent){d->view,d,divider_update,divider_measure,divider_dispose,NULL,NULL};
}
