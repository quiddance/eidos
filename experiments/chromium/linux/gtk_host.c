#include "engine_api.h"
#include "host.h"
#include <gdk/x11/gdkx.h>
#include <math.h>
#include <string.h>

static const EidosChromiumApi *engine;
static EidosHost *host;
static GtkWidget *window;
static guint attached_source;
static GdkSurface *window_surface;
static GList *views;
static gboolean foreground;

typedef struct {
  GtkWidget parent;
  void *page;
  uint32_t parent_xid;
  char *current_url;
  EidosNativeEmit emit;
  void *event_context;
  guint placement_source, event_source;
  GByteArray *event;
  uint64_t sequence;
  gboolean has_sequence, disposed;
  uint8_t opcode;
  char *url;
} ChromiumView;
typedef GtkWidgetClass ChromiumViewClass;
G_DEFINE_TYPE(ChromiumView, chromium_view, GTK_TYPE_WIDGET)

static void append_string(GByteArray *bytes, const char *value) {
  if (!value) value = "";
  gsize size = strlen(value);
  if (size > G_MAXUINT32 || !g_utf8_validate(value, size, NULL))
    g_error("Invalid Chromium event string");
  guint32 length = GUINT32_TO_LE((guint32)size);
  g_byte_array_append(bytes, (const guint8 *)&length, 4);
  g_byte_array_append(bytes, (const guint8 *)value, size);
}
static gboolean emit_event(gpointer context) {
  ChromiumView *view = context;
  view->event_source = 0;
  GByteArray *bytes = g_steal_pointer(&view->event);
  if (!view->disposed)
    view->emit(view->event_context, (EidosBytes){bytes->data, bytes->len});
  g_byte_array_unref(bytes);
  return G_SOURCE_REMOVE;
}
static void notify(void *context, uint8_t flags, const char *url,
                   const char *title, const char *error) {
  ChromiumView *view = context;
  if (view->disposed) return;
  if (flags & ~7) g_error("Invalid Chromium event flags");
  g_free(view->current_url);
  view->current_url = g_strdup(url ? url : "");
  if (view->event) g_byte_array_unref(view->event);
  view->event = g_byte_array_new();
  g_byte_array_append(view->event, &flags, 1);
  append_string(view->event, url);
  append_string(view->event, title);
  append_string(view->event, error);
  if (!view->event_source)
    view->event_source = g_idle_add(emit_event, view);
}
static gboolean place(gpointer context) {
  ChromiumView *view = context;
  view->placement_source = 0;
  GtkWidget *widget = GTK_WIDGET(view);
  if (view->disposed || !foreground || !gtk_widget_get_mapped(widget)) return G_SOURCE_REMOVE;
  GtkRoot *root = gtk_widget_get_root(widget);
  if (!root || !GTK_IS_NATIVE(root)) return G_SOURCE_REMOVE;
  GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(root));
  if (!surface || !GDK_IS_X11_SURFACE(surface))
    g_error("Chromium host requires a GTK X11 surface");
  graphene_rect_t rect;
  if (!gtk_widget_compute_bounds(widget, GTK_WIDGET(root), &rect))
    return G_SOURCE_REMOVE;
  int scale = gdk_surface_get_scale_factor(surface);
  double tx, ty;
  gtk_native_get_surface_transform(GTK_NATIVE(root), &tx, &ty);
  double x = (rect.origin.x - tx) * scale, y = (rect.origin.y - ty) * scale;
  double width = rect.size.width * scale, height = rect.size.height * scale;
  if (!isfinite(x) || !isfinite(y) || !isfinite(width) || !isfinite(height) ||
      x < G_MININT || x > G_MAXINT || y < G_MININT || y > G_MAXINT ||
      width < 0 || width > G_MAXINT || height < 0 || height > G_MAXINT)
    g_error("Invalid Chromium surface bounds");
  if (width < 1 || height < 1) {
    if (view->page) engine->visible(view->page, 0);
    return G_SOURCE_REMOVE;
  }
  uint32_t xid = gdk_x11_surface_get_xid(surface);
  gboolean reparented = view->page && view->parent_xid != xid;
  char *reopen = reparented ? g_strdup(view->current_url) : NULL;
  if (reparented) {
    engine->destroy(g_steal_pointer(&view->page));
    if (view->event_source) g_source_remove(view->event_source);
    view->event_source = 0;
    g_clear_pointer(&view->event, g_byte_array_unref);
  }
  if (!view->page) {
    view->parent_xid = xid;
    view->page = engine->create(xid,
                                (int)x, (int)y, (int)width, (int)height,
                                notify, view);
    if (!view->page) g_error("Chromium page creation failed");
    if (reparented && view->opcode != 1 && reopen && *reopen)
      engine->command(view->page, 1, reopen);
    else if (view->has_sequence) engine->command(view->page, view->opcode, view->url);
  } else {
    engine->bounds(view->page, (int)x, (int)y, (int)width, (int)height);
  }
  g_free(reopen);
  engine->visible(view->page, 1);
  return G_SOURCE_REMOVE;
}
static void queue_place(ChromiumView *view) {
  if (!view->disposed && !view->placement_source)
    view->placement_source = g_idle_add(place, view);
}
static void allocated(GtkWidget *widget, int width, int height, int baseline) {
  (void)width; (void)height; (void)baseline;
  queue_place((ChromiumView *)widget);
}
static void mapped(GtkWidget *widget) {
  GTK_WIDGET_CLASS(chromium_view_parent_class)->map(widget);
  queue_place((ChromiumView *)widget);
}
static void unmapped(GtkWidget *widget) {
  ChromiumView *view = (ChromiumView *)widget;
  if (view->page) engine->visible(view->page, 0);
  GTK_WIDGET_CLASS(chromium_view_parent_class)->unmap(widget);
}
static gboolean focused(GtkWidget *widget) {
  ChromiumView *view = (ChromiumView *)widget;
  gboolean result = GTK_WIDGET_CLASS(chromium_view_parent_class)->grab_focus(widget);
  if (view->page) engine->focus(view->page);
  return result;
}
static void release(void *context) {
  ChromiumView *view = context;
  if (view->disposed) return;
  view->disposed = TRUE;
  views = g_list_remove(views, view);
  if (view->placement_source) g_source_remove(view->placement_source);
  if (view->event_source) g_source_remove(view->event_source);
  view->placement_source = view->event_source = 0;
  g_clear_pointer(&view->event, g_byte_array_unref);
  if (view->page) engine->destroy(g_steal_pointer(&view->page));
  g_clear_pointer(&view->url, g_free);
  g_clear_pointer(&view->current_url, g_free);
}
static void disposed(GObject *object) {
  release(object);
  G_OBJECT_CLASS(chromium_view_parent_class)->dispose(object);
}
static void chromium_view_class_init(ChromiumViewClass *class) {
  GtkWidgetClass *widget = GTK_WIDGET_CLASS(class);
  widget->size_allocate = allocated;
  widget->map = mapped;
  widget->unmap = unmapped;
  widget->grab_focus = focused;
  gtk_widget_class_set_accessible_role(widget, GTK_ACCESSIBLE_ROLE_GROUP);
  G_OBJECT_CLASS(class)->dispose = disposed;
}
static void chromium_view_init(ChromiumView *view) {
  gtk_widget_set_focusable(GTK_WIDGET(view), TRUE);
}
static void update(void *context, EidosBytes bytes) {
  ChromiumView *view = context;
  if (view->disposed) return;
  if (!bytes.data || bytes.len < 13) g_error("Truncated Chromium command");
  uint8_t opcode = bytes.data[0];
  uint64_t sequence;
  uint32_t length;
  memcpy(&sequence, bytes.data + 1, 8);
  memcpy(&length, bytes.data + 9, 4);
  sequence = GUINT64_FROM_LE(sequence);
  length = GUINT32_FROM_LE(length);
  if (opcode > 5 || length != bytes.len - 13 ||
      (opcode != 1 && length != 0) ||
      !g_utf8_validate((const char *)bytes.data + 13, length, NULL) ||
      memchr(bytes.data + 13, 0, length))
    g_error("Invalid Chromium command");
  if (view->has_sequence && sequence <= view->sequence) return;
  view->has_sequence = TRUE;
  view->sequence = sequence;
  view->opcode = opcode;
  g_free(view->url);
  view->url = g_strndup((const char *)bytes.data + 13, length);
  if (view->page) engine->command(view->page, opcode, view->url);
}
static EidosUiSize measure(void *context, float width, float height) {
  (void)context; (void)width; (void)height;
  return (EidosUiSize){0, 0};
}
static EidosNativeComponent create(const char *label, EidosBytes properties,
                                   EidosNativeEmit emit,
                                   EidosNativeInvalidate invalidate,
                                   void *event_context) {
  (void)invalidate;
  ChromiumView *view = g_object_new(chromium_view_get_type(), NULL);
  view->emit = emit;
  view->event_context = event_context;
  views = g_list_prepend(views, view);
  gtk_accessible_update_property(GTK_ACCESSIBLE(view),
                                  GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
  update(view, properties);
  return (EidosNativeComponent){GTK_WIDGET(view), view, update, measure, release, NULL, NULL};
}
static void visibility_changed(void) {
  gboolean next = window && gtk_widget_get_mapped(window) &&
      (!window_surface || !(gdk_toplevel_get_state(GDK_TOPLEVEL(window_surface)) & GDK_TOPLEVEL_STATE_MINIMIZED));
  if (host && next != foreground) {
    foreground = next;
    eidos_host_lifecycle(host, next ? EIDOS_FOREGROUND : EIDOS_BACKGROUND);
    for (GList *item = views; item; item = item->next) {
      ChromiumView *view = item->data;
      if (!next && view->page) engine->visible(view->page, 0);
      else if (next) queue_place(view);
    }
  }
}
static void mapped_window(GtkWidget *widget, gpointer context) {
  (void)widget; (void)context;
  visibility_changed();
}
static void state_changed(GObject *object, GParamSpec *property, gpointer context) {
  (void)object; (void)property; (void)context;
  visibility_changed();
}
static void active_changed(GObject *object, GParamSpec *property, gpointer context) {
  (void)property; (void)context;
  if (host) eidos_host_lifecycle(host, gtk_window_is_active(GTK_WINDOW(object)) ? EIDOS_ACTIVATE : EIDOS_DEACTIVATE);
}
void eidos_chromium_stop(void) {
  if (attached_source) g_source_remove(attached_source);
  attached_source = 0;
  if (window_surface) {
    g_signal_handlers_disconnect_by_func(window_surface, state_changed, NULL);
    g_clear_object(&window_surface);
  }
  foreground = FALSE;
  if (host) {
    EidosHost *closing = host;
    host = NULL;
    eidos_host_destroy(closing);
  }
  if (window) {
    GtkWidget *closing = window;
    window = NULL;
    gtk_window_destroy(GTK_WINDOW(closing));
  }
}
static gboolean close_requested(GtkWindow *closing, gpointer context) {
  (void)closing; (void)context;
  eidos_chromium_stop();
  engine->quit();
  return TRUE;
}
static gboolean attached(gpointer context) {
  (void)context;
  attached_source = 0;
  if (host) eidos_host_resize(host);
  return G_SOURCE_REMOVE;
}
int eidos_chromium_start(const EidosChromiumApi *api) {
  if (!api || api->version != 1 || !api->create || !api->bounds ||
      !api->visible || !api->focus || !api->command || !api->destroy || !api->quit || host)
    return 0;
  engine = api;
  if (!gtk_init_check() || !GDK_IS_X11_DISPLAY(gdk_display_get_default())) return 0;
  EidosNativeRegistry *registry = eidos_native_registry_create();
  eidos_native_registry_register(registry, "dev.eidos.experimental.chromium.page", 2, create);
  host = eidos_host_create_application(registry);
  window = gtk_window_new();
  gtk_window_set_title(GTK_WINDOW(window), "Eidos Browser");
  gtk_window_set_default_size(GTK_WINDOW(window), 1100, 800);
  gtk_window_set_child(GTK_WINDOW(window), eidos_host_root(host));
  g_signal_connect(window, "close-request", G_CALLBACK(close_requested), NULL);
  g_signal_connect(window, "notify::is-active", G_CALLBACK(active_changed), NULL);
  g_signal_connect(window, "map", G_CALLBACK(mapped_window), NULL);
  g_signal_connect(window, "unmap", G_CALLBACK(mapped_window), NULL);
  eidos_host_lifecycle(host, EIDOS_LAUNCH);
  gtk_window_present(GTK_WINDOW(window));
  window_surface = g_object_ref(gtk_native_get_surface(GTK_NATIVE(window)));
  g_signal_connect(window_surface, "notify::state", G_CALLBACK(state_changed), NULL);
  visibility_changed();
  // Parent attachment and GTK allocation precede the first surface placement.
  attached_source = g_idle_add(attached, NULL);
  return 1;
}
