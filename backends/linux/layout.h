#ifndef EIDOS_GTK_LAYOUT_H
#define EIDOS_GTK_LAYOUT_H
#include <gtk/gtk.h>

/* Taffy allocations must not become GTK intrinsic size requests. */
typedef struct {
  double x, y;
  int width, height;
  gboolean assigned;
} NativeRect;
typedef struct {
  GtkWidget parent;
} EidosFixed;
typedef struct {
  GtkWidgetClass parent;
} EidosFixedClass;
G_DEFINE_TYPE(EidosFixed, eidos_fixed, GTK_TYPE_WIDGET)
static NativeRect *native_rect(GtkWidget *widget) {
  NativeRect *rect = g_object_get_data(G_OBJECT(widget), "eidos-allocation");
  if (!rect) {
    rect = g_new0(NativeRect, 1);
    g_object_set_data_full(G_OBJECT(widget), "eidos-allocation", rect, g_free);
  }
  return rect;
}
static GtkBorder native_insets(GtkWidget *widget) {
  GtkBorder border, padding;
  GtkStyleContext *style = gtk_widget_get_style_context(widget);
  gtk_style_context_get_border(style, &border);
  gtk_style_context_get_padding(style, &padding);
  border.left += padding.left;
  border.right += padding.right;
  border.top += padding.top;
  border.bottom += padding.bottom;
  return border;
}
static void fixed_allocate(GtkWidget *widget, int width, int height,
                           int baseline) {
  (void)width;
  (void)height;
  (void)baseline;
  GtkBorder inset = native_insets(widget);
  // Content button coordinates start at the outer edge of the button.
  GtkWidget *parent = gtk_widget_get_parent(widget);
  if (GTK_IS_BUTTON(parent))
    inset = native_insets(parent);
  for (GtkWidget *child = gtk_widget_get_first_child(widget); child;
       child = gtk_widget_get_next_sibling(child)) {
    NativeRect *r = native_rect(child);
    if (!r->assigned || !gtk_widget_should_layout(child))
      continue;
    graphene_point_t point =
        GRAPHENE_POINT_INIT(r->x - inset.left, r->y - inset.top);
    gtk_widget_allocate(child, r->width, r->height, -1,
                        gsk_transform_translate(NULL, &point));
  }
}
static void fixed_measure(GtkWidget *widget, GtkOrientation orientation,
                          int size, int *minimum, int *natural, int *minbase,
                          int *natbase) {
  (void)size;
  NativeRect *r = native_rect(widget);
  GtkBorder inset = native_insets(widget);
  *minimum = *natural = MAX(0, orientation == GTK_ORIENTATION_HORIZONTAL
                                   ? r->width - inset.left - inset.right
                                   : r->height - inset.top - inset.bottom);
  if (minbase)
    *minbase = -1;
  if (natbase)
    *natbase = -1;
}
static void fixed_snapshot(GtkWidget *widget, GtkSnapshot *snapshot) {
  for (GtkWidget *child = gtk_widget_get_first_child(widget); child;
       child = gtk_widget_get_next_sibling(child))
    gtk_widget_snapshot_child(widget, child, snapshot);
}
static void fixed_dispose(GObject *object) {
  GtkWidget *child;
  while ((child = gtk_widget_get_first_child(GTK_WIDGET(object))))
    gtk_widget_unparent(child);
  G_OBJECT_CLASS(eidos_fixed_parent_class)->dispose(object);
}
static void eidos_fixed_class_init(EidosFixedClass *cls) {
  GtkWidgetClass *widget = GTK_WIDGET_CLASS(cls);
  widget->size_allocate = fixed_allocate;
  widget->measure = fixed_measure;
  widget->snapshot = fixed_snapshot;
  gtk_widget_class_set_css_name(widget, "widget");
  G_OBJECT_CLASS(cls)->dispose = fixed_dispose;
}
static void eidos_fixed_init(EidosFixed *fixed) { (void)fixed; }
static GtkWidget *native_fixed_new(void) {
  return g_object_new(eidos_fixed_get_type(), NULL);
}
static void native_place(GtkWidget *widget, double x, double y, int width,
                         int height) {
  NativeRect *r = native_rect(widget);
  gboolean size_changed = r->width != width || r->height != height;
  if (r->assigned && !size_changed && r->x == x && r->y == y)
    return;
  *r = (NativeRect){x, y, MAX(0, width), MAX(0, height), TRUE};
  if (size_changed &&
      G_TYPE_CHECK_INSTANCE_TYPE(widget, eidos_fixed_get_type()))
    gtk_widget_queue_resize(widget);
  GtkWidget *parent = gtk_widget_get_parent(widget);
  if (parent)
    gtk_widget_queue_allocate(parent);
}
#endif
