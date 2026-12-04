#include <gtk/gtk.h>
#include <gdk/wayland/gdkwayland.h>
#include <stdio.h>

typedef struct { GtkApplication *app; GtkWidget *window, *label; unsigned ticks, actions; } Probe;
static void clicked(GtkButton *button, gpointer data) {
  (void)button;
  Probe *p=data;
  p->actions++;
  gtk_label_set_text(GTK_LABEL(p->label), "GLib-owned native input delivered");
}
static gboolean tick(gpointer data) {
  Probe *p=data;
  if (++p->ticks < 5) return G_SOURCE_CONTINUE;
  GdkDisplay *display=gtk_widget_get_display(p->window);
  GdkSurface *surface=gtk_native_get_surface(GTK_NATIVE(p->window));
  gboolean wayland=GDK_IS_WAYLAND_DISPLAY(display) && GDK_IS_WAYLAND_SURFACE(surface);
  printf("{\"gtk_major\":%u,\"gtk_minor\":%u,\"wayland\":%s,\"native_surface\":%s,\"native_display\":%s,\"glib_timer_dispatches\":%u,\"native_actions\":%u,\"chromium_embedded\":false}\n",
    gtk_get_major_version(),gtk_get_minor_version(),wayland?"true":"false",
    wayland&&gdk_wayland_surface_get_wl_surface(surface)?"true":"false",
    wayland&&gdk_wayland_display_get_wl_display(display)?"true":"false",p->ticks,p->actions);
  gtk_window_destroy(GTK_WINDOW(p->window));
  g_application_quit(G_APPLICATION(p->app));
  return G_SOURCE_REMOVE;
}
static void activate(GtkApplication *app,gpointer data) {
  Probe *p=data;p->app=app;
  p->window=gtk_application_window_new(app);
  gtk_window_set_title(GTK_WINDOW(p->window),"Eidos GTK Wayland integration probe");
  gtk_window_set_default_size(GTK_WINDOW(p->window),480,160);
  GtkWidget *box=gtk_box_new(GTK_ORIENTATION_VERTICAL,12);
  p->label=gtk_label_new("Native toolkit surface and event-loop probe");
  GtkWidget *button=gtk_button_new_with_label("Dispatch native action");
  gtk_box_append(GTK_BOX(box),p->label);gtk_box_append(GTK_BOX(box),button);
  gtk_window_set_child(GTK_WINDOW(p->window),box);
  g_signal_connect(button,"clicked",G_CALLBACK(clicked),p);
  gtk_window_present(GTK_WINDOW(p->window));
  g_signal_emit_by_name(button,"clicked");
  g_timeout_add(40,tick,p);
}
int main(int argc,char **argv) {
  Probe probe={0};
  GtkApplication *app=gtk_application_new("dev.eidos.chromium.gtkprobe",G_APPLICATION_NON_UNIQUE);
  g_signal_connect(app,"activate",G_CALLBACK(activate),&probe);
  int result=g_application_run(G_APPLICATION(app),argc,argv);
  g_object_unref(app);return result;
}
