#pragma once
#include <gtk/gtk.h>

// Handwritten layout: native labels keep their intrinsic GTK size requests.
struct Placement {
  float x = 0, y = 0;
  int width = 0, height = 0;
};
struct BenchmarkBox {
  GtkWidget parent;
};
struct BenchmarkBoxClass {
  GtkWidgetClass parent;
};
G_DEFINE_TYPE(BenchmarkBox, benchmark_box, GTK_TYPE_WIDGET)
static Placement &placement(GtkWidget *widget) {
  auto *value = static_cast<Placement *>(
      g_object_get_data(G_OBJECT(widget), "placement"));
  if (!value) {
    value = new Placement;
    g_object_set_data_full(
        G_OBJECT(widget), "placement", value,
        [](gpointer data) { delete static_cast<Placement *>(data); });
  }
  return *value;
}
static void benchmark_box_class_init(BenchmarkBoxClass *type) {
  auto *widget = GTK_WIDGET_CLASS(type);
  widget->measure = [](GtkWidget *self, GtkOrientation direction, int,
                       int *minimum, int *natural, int *minbase, int *natbase) {
    auto &p = placement(self);
    *minimum = *natural =
        direction == GTK_ORIENTATION_HORIZONTAL ? p.width : p.height;
    if (minbase)
      *minbase = -1;
    if (natbase)
      *natbase = -1;
  };
  widget->size_allocate = [](GtkWidget *self, int, int, int) {
    for (auto *child = gtk_widget_get_first_child(self); child;
         child = gtk_widget_get_next_sibling(child)) {
      auto &p = placement(child);
      graphene_point_t point = GRAPHENE_POINT_INIT(p.x, p.y);
      gtk_widget_allocate(child, p.width, p.height, -1,
                          gsk_transform_translate(nullptr, &point));
    }
  };
  widget->snapshot = [](GtkWidget *self, GtkSnapshot *snapshot) {
    for (auto *child = gtk_widget_get_first_child(self); child;
         child = gtk_widget_get_next_sibling(child))
      gtk_widget_snapshot_child(self, child, snapshot);
  };
  G_OBJECT_CLASS(type)->dispose = [](GObject *self) {
    while (auto *child = gtk_widget_get_first_child(GTK_WIDGET(self)))
      gtk_widget_unparent(child);
    G_OBJECT_CLASS(benchmark_box_parent_class)->dispose(self);
  };
}
static void benchmark_box_init(BenchmarkBox *) {}
static GtkWidget *box() {
  return GTK_WIDGET(g_object_new(benchmark_box_get_type(), nullptr));
}
static void assign(GtkWidget *widget, float x, float y, int width, int height) {
  auto &p = placement(widget);
  bool size_changed = p.width != width || p.height != height;
  if (!size_changed && p.x == x && p.y == y)
    return;
  p = {x, y, width, height};
  if (size_changed &&
      G_TYPE_CHECK_INSTANCE_TYPE(widget, benchmark_box_get_type()))
    gtk_widget_queue_resize(widget);
  if (auto *parent = gtk_widget_get_parent(widget))
    gtk_widget_queue_allocate(parent);
}
