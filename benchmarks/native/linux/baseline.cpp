#include "../fixture.h"
#include "environment.h"
#include <cassert>
#include <gtk/gtk.h>
struct GtkBaseline {
  void environment() { ::environment(); }
  double viewport_width(int width) { return width; }
  struct Row {
    GtkWidget *box, *padding, *label;
  };
  GtkWidget *window, *container, *viewport, *fixed;
  double physical = 0;
  cairo_surface_t *surface;
  cairo_t *cr;
  GtkBaseline() {
    gtk_init();
    window = gtk_window_new();
    gtk_window_set_decorated(GTK_WINDOW(window), FALSE);
    fixed = gtk_fixed_new();
    viewport = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(viewport),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(viewport), fixed);
    container = gtk_fixed_new();
    gtk_fixed_put(GTK_FIXED(container), viewport, 0, 0);
    gtk_window_set_child(GTK_WINDOW(window), container);
    gtk_window_set_default_size(GTK_WINDOW(window), 360, 480);
    gtk_window_present(GTK_WINDOW(window));
    while (g_main_context_iteration(nullptr, FALSE)) {
    }
    gint64 end = g_get_monotonic_time() + 100000;
    while (g_get_monotonic_time() < end) {
      while (g_main_context_iteration(nullptr, FALSE)) {
      }
      g_usleep(1000);
    }
    gtk_widget_set_size_request(container, 360, 480);
    gtk_widget_set_size_request(viewport, 360, 480);
    gtk_window_set_default_size(GTK_WINDOW(window), 360, 480);
    end = g_get_monotonic_time() + 100000;
    while (g_get_monotonic_time() < end) {
      while (g_main_context_iteration(nullptr, FALSE)) {
      }
      g_usleep(1000);
    }
    assert(gtk_widget_get_height(viewport) == 480);
    surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 800, 600);
    cr = cairo_create(surface);
  }
  ~GtkBaseline() {
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    gtk_window_destroy(GTK_WINDOW(window));
  }
  Row create(const std::string &caption) {
    Row r{gtk_fixed_new(), gtk_fixed_new(), gtk_label_new(caption.c_str())};
    gtk_label_set_wrap(GTK_LABEL(r.label), TRUE);
    PangoAttrList *a = pango_attr_list_new();
    pango_attr_list_insert(a, pango_attr_size_new_absolute(14 * PANGO_SCALE));
    gtk_label_set_attributes(GTK_LABEL(r.label), a);
    pango_attr_list_unref(a);
    gtk_fixed_put(GTK_FIXED(r.padding), r.label, 4, 4);
    gtk_fixed_put(GTK_FIXED(r.box), r.padding, 0, 0);
    gtk_fixed_put(GTK_FIXED(fixed), r.box, 0, 0);
    return r;
  }
  void remove(Row &r) { gtk_fixed_remove(GTK_FIXED(fixed), r.box); }
  void text(Row &r, const std::string &caption) {
    gtk_label_set_text(GTK_LABEL(r.label), caption.c_str());
  }
  double measure(Row &r, int width) {
    gtk_widget_set_size_request(r.label, -1, -1);
    int min, natural;
    gtk_widget_measure(r.label, GTK_ORIENTATION_VERTICAL, width - 8, &min,
                       &natural, nullptr, nullptr);
    return natural + 8;
  }
  void place(Row &r, double y, int width, double height) {
    gtk_fixed_move(GTK_FIXED(fixed), r.box, 0, y + physical);
    gtk_widget_set_size_request(r.box, width, (int)height);
    gtk_widget_set_size_request(r.padding, width, (int)height);
    gtk_widget_set_size_request(r.label, width - 8, (int)height - 8);
  }
  void begin_layout(int width, int height, double extent, double offset) {
    double track = std::max((double)height, std::min(1000000., extent));
    double range = std::max(0., extent - height);
    physical = range ? offset / range * (track - height) : 0;
    gtk_widget_set_size_request(fixed, width, (int)std::ceil(track));
    gtk_adjustment_configure(
        gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(viewport)),
        physical, 0, track, 40, height * .9, height);
  }
  void layout(int width, int height) {
    gtk_widget_set_size_request(viewport, width, height);
    gtk_widget_allocate(container, 360, 480, -1, nullptr);
    gtk_widget_allocate(viewport, width, height, -1, nullptr);
  }
  void paint(size_t count, unsigned phase) {
    cairo_save(cr);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_paint(cr);
    cairo_rectangle(cr, 0, 0, 800, 600);
    cairo_clip(cr);
    cairo_translate(cr, phase % 2, 0);
    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *font = pango_font_description_from_string("Sans");
    pango_font_description_set_absolute_size(font, 14 * PANGO_SCALE);
    pango_layout_set_font_description(layout, font);
    pango_layout_set_text(layout, "Row", 3);
    for (size_t i = 0; i < count; i++) {
      double x = (i % 20) * 40, y = ((i / 20) % 15) * 40;
      cairo_set_source_rgba(cr, 38. / 255, 89. / 255, 179. / 255, 166. / 255);
      cairo_rectangle(cr, x, y, 30, 20);
      cairo_fill(cr);
      cairo_save(cr);
      cairo_translate(cr, x + 20, y + 15);
      cairo_scale(cr, 10, 6);
      cairo_arc(cr, 0, 0, 1, 0, 2 * G_PI);
      cairo_restore(cr);
      cairo_set_source_rgba(cr, 204. / 255, 51. / 255, 26. / 255, 179. / 255);
      cairo_fill(cr);
      cairo_move_to(cr, x, y + 30);
      cairo_curve_to(cr, x + 10, y, x + 20, y + 40, x + 30, y + 10);
      cairo_set_line_width(cr, 2);
      cairo_set_source_rgba(cr, 26. / 255, 153. / 255, 51. / 255, 1);
      cairo_stroke(cr);
      cairo_set_source_rgb(cr, 0, 0, 0);
      cairo_move_to(cr, x, y + 22);
      pango_cairo_show_layout(cr, layout);
    }
    g_object_unref(layout);
    pango_font_description_free(font);
    cairo_restore(cr);
    cairo_surface_flush(surface);
    assert(cairo_status(cr) == CAIRO_STATUS_SUCCESS);
  }
};
int main() {
  GtkBaseline platform;
  baseline::run(platform, "handwritten-gtk-cairo");
}
