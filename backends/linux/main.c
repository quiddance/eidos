#include "ApplicationNative.h"
#include "canvas.h"
#include "host.h"
#include "layout.h"
#include "controls.h"
#include "editor.h"
#include "pickers.h"
#include "divider.h"
#include "images.h"
#include "environment.h"
#include <stdlib.h>
#include <math.h>
#include "system_services.h"
typedef struct WakeToken WakeToken;
typedef struct {
  WakeToken *wake;
  uint32_t id;
} ExtensionContext;
struct EidosNativeRegistry {
  GHashTable *factories;
};
EidosNativeRegistry *eidos_native_registry_create(void) {
  EidosNativeRegistry *registry = g_new0(EidosNativeRegistry, 1);
  registry->factories =
      g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
  return registry;
}
void eidos_native_registry_destroy(EidosNativeRegistry *registry) {
  if (registry) {
    g_hash_table_destroy(registry->factories);
    g_free(registry);
  }
}
void eidos_native_registry_register(EidosNativeRegistry *registry,
                                    const char *name, uint32_t version,
                                    EidosNativeFactory factory) {
  char *key = g_strdup_printf("%s:%u", name, version);
  if (g_hash_table_contains(registry->factories, key))
    g_error("Duplicate native extension %s", key);
  g_hash_table_insert(registry->factories, key, factory);
}
typedef struct {
  GtkWidget *widget;
  uint32_t id, kind;
  int32_t parent;
  EidosFrame frame;
  EidosHost *host;
  GtkCssProvider *css;
  GtkOverflow overflow;
  GtkWidget *document;
  EidosVirtual virtual_info;
  NativeDrawing drawing;
  EidosNativeComponent extension;
  ExtensionContext *extension_context;
  double requested_offset;
  float sent_width, sent_height;
  gboolean viewport_pending, pointer_down;
  double pointer_x, pointer_y;
} Node;
struct EidosHost {
  EidosServices *services;
  ImagePool *images;
  EidosEnvironment *environment;
  struct EidosFocus *focus;
  struct EidosShortcuts *shortcuts;
  struct EidosMenus *menus;
  struct EidosInteractions *interactions;
  struct TransferHub *transfers;
  gboolean intrinsic;
  float proposed_width;
  EidosUiSize preferred, delivered;
  EidosHostIntent intent;
  EidosHostPreferredSize size_changed;
  void *callback_context;
  GQueue intents;
  guint callback_source;
  gboolean managed;
  EidosUi *app;
  GtkWidget *root;
  GHashTable *nodes;
  Node *tree;
  int applying;
  guint pending;
  gboolean settling;
  gboolean pumping;
  gboolean closed;
  EidosNativeRegistry *registry;
  WakeToken *wake;
  GThread *owner;
};
struct WakeToken {
  GMutex lock;
  gint references;
  EidosHost *host;
  GMainContext *context;
  gboolean scheduled;
  guint source_id;
  GPtrArray *deliveries;
};
static GtkWindow *services_window(void *context) {
  WakeToken *wake = context;
  GtkRoot *root = wake->host ? gtk_widget_get_root(wake->host->root) : NULL;
  return root && GTK_IS_WINDOW(root) ? GTK_WINDOW(root) : NULL;
}
static gboolean services_ready(void *context) {
  WakeToken *wake = context;
  return wake->host && !wake->host->applying && !wake->host->settling;
}
static WakeToken *wake_ref(WakeToken *wake) {
  g_atomic_int_inc(&wake->references);
  return wake;
}
static void wake_unref(gpointer pointer) {
  WakeToken *wake = pointer;
  if (g_atomic_int_dec_and_test(&wake->references)) {
    g_ptr_array_unref(wake->deliveries);
    g_main_context_unref(wake->context);
    g_mutex_clear(&wake->lock);
    g_free(wake);
  }
}
static gboolean wake_deliver(gpointer pointer) {
  WakeToken *wake = pointer;
  g_mutex_lock(&wake->lock);
  EidosHost *host = wake->host;
  wake->scheduled = FALSE;
  wake->source_id = 0;
  g_mutex_unlock(&wake->lock);
  if (host)
    eidos_host_drain(host);
  return G_SOURCE_REMOVE;
}
static void wake_schedule(void *pointer) {
  WakeToken *wake = pointer;
  g_mutex_lock(&wake->lock);
  if (wake->host && !wake->scheduled) {
    wake->scheduled = TRUE;
    GSource *source = g_idle_source_new();
    g_source_set_callback(source, wake_deliver, wake_ref(wake), wake_unref);
    wake->source_id = g_source_attach(source, wake->context);
    g_source_unref(source);
  }
  g_mutex_unlock(&wake->lock);
}
static void extension_emit(void *context, EidosBytes payload);
static void extension_invalidate(void *context);
static char *text(EidosBytes bytes) {
  return g_strndup((const char *)bytes.data, bytes.len);
}
static void check(EidosHost *h, int ok) {
  if (!ok) {
    char *message = text(eidos_ui_last_error(h->app));
    g_error("Eidos: %s", message);
  }
}
static Node *lookup(EidosHost *h, uint32_t id) {
  Node *n = g_hash_table_lookup(h->nodes, GUINT_TO_POINTER(id));
  g_assert(n);
  return n;
}
static EidosUiSize measure(void *context, uint32_t id, float width,
                           float height) {
  EidosHost *h = context;
  Node *node = lookup(h, id);
  if (node->extension.measure)
    return node->extension.measure(node->extension.context, width, height);
  GtkWidget *widget = node->widget;
  int minimum, w, v;
  if (gtk_widget_get_request_mode(widget) ==
      GTK_SIZE_REQUEST_WIDTH_FOR_HEIGHT) {
    gtk_widget_measure(widget, GTK_ORIENTATION_VERTICAL, -1, &minimum, &v, NULL,
                       NULL);
    gtk_widget_measure(widget, GTK_ORIENTATION_HORIZONTAL,
                       height < 0 ? -1 : MAX((int)height, minimum), &minimum,
                       &w, NULL, NULL);
  } else {
    gtk_widget_measure(widget, GTK_ORIENTATION_HORIZONTAL, -1, &minimum, &w,
                       NULL, NULL);
    gtk_widget_measure(widget, GTK_ORIENTATION_VERTICAL,
                       width < 0 ? -1 : MAX((int)width, minimum), &minimum, &v,
                       NULL, NULL);
  }
  return (EidosUiSize){w, v};
}
static void schedule(EidosHost *h);
#include "focus.h"
#include "shortcuts.h"
#include "menus.h"
#include "application_windows.h"
#include "interactions.h"
#include "transfers.h"
static void virtual_sync(Node *n);
static gboolean deliver_callbacks(gpointer pointer) {
  WakeToken *wake = pointer;
  EidosHost *h = wake->host;
  if (!h || h->closed)
    return G_SOURCE_REMOVE;
  if (h->settling || h->applying || h->pumping)
    return G_SOURCE_CONTINUE;
  h->callback_source = 0;
  // A callback may synchronously destroy the host or enqueue another batch.
  GQueue intents = h->intents;
  g_queue_init(&h->intents);
  while (!g_queue_is_empty(&intents)) {
    GBytes *bytes = g_queue_pop_head(&intents);
    if (wake->host && h->intent) {
      gsize length;
      const void *data = g_bytes_get_data(bytes, &length);
      h->intent(h->callback_context, (EidosBytes){data, length});
    }
    g_bytes_unref(bytes);
  }
  if (wake->host && h->intrinsic && h->size_changed &&
      (h->delivered.width != h->preferred.width ||
       h->delivered.height != h->preferred.height)) {
    h->delivered = h->preferred;
    h->size_changed(h->callback_context, h->preferred);
  }
  return G_SOURCE_REMOVE;
}
static void schedule_callbacks(EidosHost *h) {
  if (!h->callback_source) {
    GSource *source = g_idle_source_new();
    g_source_set_callback(source, deliver_callbacks, wake_ref(h->wake), wake_unref);
    h->callback_source = g_source_attach(source, h->wake->context);
    g_source_unref(source);
  }
}
static void layout(EidosHost *h) {
  EidosFrames frames = {0};
  if (h->intrinsic) {
    EidosUiSize size;
    check(h, eidos_ui_layout_intrinsic(h->app, h->proposed_width, measure, h,
                                       &frames, &size));
    if (size.height < 0) {
      if (!h->settling)
        schedule(h);
      return;
    }
    if (size.width != h->preferred.width || size.height != h->preferred.height) {
      h->preferred = size;
      gtk_widget_queue_resize(h->root);
      if (h->size_changed)
        schedule_callbacks(h);
    }
  } else {
    int width = gtk_widget_get_width(h->root),
        height = gtk_widget_get_height(h->root);
    if (width <= 0 || height <= 0)
      return;
    check(h, eidos_ui_layout(h->app, width, height, measure, h, &frames));
  }
  for (size_t i = 0; i < frames.len; i++)
    lookup(h, frames.data[i].id)->frame = frames.data[i];
  for (size_t i = 0; i < frames.len; i++) {
    const EidosFrame *r = &frames.data[i];
    Node *n = lookup(h, r->id);
    if (n->parent >= 0) {
      Node *p = lookup(h, n->parent);
      if (p->kind != EIDOS_UI_SCROLL) {
        double offset =
            p->kind == EIDOS_UI_VIRTUAL_LIST
                ? gtk_adjustment_get_value(gtk_scrolled_window_get_vadjustment(
                      GTK_SCROLLED_WINDOW(p->widget)))
                : 0;
        native_place(n->widget, r->x - p->frame.x, r->y - p->frame.y + offset,
                     (int)r->width, (int)r->height);
      }
    }
    NativeRect *assigned = native_rect(n->widget);
    native_place(n->widget, assigned->x, assigned->y, (int)r->width,
                 (int)r->height);
  }
  GHashTableIter it;
  gpointer item;
  g_hash_table_iter_init(&it, h->nodes);
  while (g_hash_table_iter_next(&it, NULL, &item)) {
    Node *n = item;
    if (n->kind == EIDOS_UI_VIRTUAL_LIST)
      virtual_sync(n);
  }
  if (h->tree)
    gtk_widget_allocate(h->tree->widget, (int)h->tree->frame.width,
                        (int)h->tree->frame.height, -1, NULL);
  if (!h->settling)
    schedule(h);
}
static void flush(EidosHost *h);
static void changed(GtkWidget *widget, gpointer context) {
  Node *n = context;
  EidosHost *h = n->host;
  if (h->applying)
    return;
  const char *value = n->kind == EIDOS_UI_INPUT
                          ? gtk_editable_get_text(GTK_EDITABLE(widget))
                          : "";
  uint8_t checked = n->kind == EIDOS_UI_TOGGLE
                        ? gtk_check_button_get_active(GTK_CHECK_BUTTON(widget))
                        : 0;
  check(h, eidos_ui_event(h->app, n->id,
                          n->kind == EIDOS_UI_INPUT    ? EIDOS_TEXT_EDIT
                          : n->kind == EIDOS_UI_TOGGLE ? EIDOS_TOGGLE_EDIT
                                                       : EIDOS_CLICK,
                          (EidosBytes){(const uint8_t *)value, strlen(value)},
                          checked));
  flush(h);
}
static void canvas_draw(GtkDrawingArea *area, cairo_t *cr, int width,
                        int height, gpointer data) {
  (void)area;
  drawing_paint(&((Node *)data)->drawing, cr, width, height);
}
static uint32_t modifiers(GdkModifierType value) {
  return (value & GDK_SHIFT_MASK ? 1 : 0) | (value & GDK_CONTROL_MASK ? 2 : 0) |
         (value & GDK_ALT_MASK ? 4 : 0) | (value & GDK_META_MASK ? 8 : 0);
}
static void adjustment_changed(GtkAdjustment *adjustment, gpointer data) {
  Node *n = data;
  if (n->host->applying)
    return;
  double range = MAX(0., gtk_adjustment_get_upper(adjustment) -
                             gtk_adjustment_get_page_size(adjustment));
  n->requested_offset =
      range ? gtk_adjustment_get_value(adjustment) / range *
                  MAX(0., n->virtual_info.extent - n->frame.height)
            : 0;
  n->viewport_pending = TRUE;
  schedule(n->host);
}
static gboolean wheel(GtkEventControllerScroll *c, double dx, double dy,
                      gpointer data) {
  (void)c;
  (void)dx;
  Node *n = data;
  n->requested_offset = MAX(
      0.,
      MIN(MAX(0., n->virtual_info.extent - n->frame.height),
          (n->viewport_pending ? n->requested_offset : n->virtual_info.offset) +
              dy * 40));
  n->viewport_pending = TRUE;
  schedule(n->host);
  return TRUE;
}
static void create(EidosHost *h, const EidosCommand *c) {
  g_assert(!g_hash_table_contains(h->nodes, GUINT_TO_POINTER(c->id)));
  Node *n = g_new0(Node, 1);
  n->id = c->id;
  n->kind = c->kind;
  n->parent = c->parent;
  n->host = h;
  char *value = text(c->text), *label = text(c->label);
  switch (c->kind) {
  case EIDOS_UI_EXTENSION: {
    char *name = text(c->native_extension.name);
    char *key = g_strdup_printf("%s:%u", name, c->native_extension.version);
    EidosNativeFactory factory =
        g_hash_table_lookup(h->registry->factories, key);
    if (!factory)
      factory = builtin_control_factory(name, c->native_extension.version);
    if (!factory && c->native_extension.version == 1) {
      if (!strcmp(name, "dev.eidos.editor")) factory = builtin_editor;
      else if (!strcmp(name, "dev.eidos.date-picker")) factory = builtin_date;
      else if (!strcmp(name, "dev.eidos.time-picker")) factory = builtin_time;
      else if (!strcmp(name, "dev.eidos.color-picker")) factory = builtin_color;
      else if (!strcmp(name, "dev.eidos.split-divider")) factory = builtin_divider;
    }
    gboolean image = !factory && !strcmp(name, "dev.eidos.image") && c->native_extension.version == 1;
    if (!factory && !image)
      g_error("Unsupported native extension %s", key);
    g_free(name);
    g_free(key);
    n->extension_context = g_new0(ExtensionContext, 1);
    n->extension_context->wake = wake_ref(h->wake);
    n->extension_context->id = c->id;
    n->extension = image
        ? image_create(h->images, c->native_extension.properties, extension_emit, extension_invalidate, n->extension_context)
        : factory(label, c->native_extension.properties, extension_emit,
                  extension_invalidate, n->extension_context);
    if (!n->extension.widget || !n->extension.update || !n->extension.measure ||
        !n->extension.dispose)
      g_error("Incomplete native extension factory");
    n->widget = g_object_ref_sink(n->extension.widget);
    break;
  }
  case EIDOS_UI_TEXT:
    n->widget = gtk_label_new(value);
    gtk_label_set_wrap(GTK_LABEL(n->widget), TRUE);
    break;
  case EIDOS_UI_BUTTON:
    n->widget = gtk_button_new_with_label(value);
    break;
  case EIDOS_UI_INPUT:
    n->widget = gtk_entry_new();
    gtk_editable_set_text(GTK_EDITABLE(n->widget), value);
    gtk_accessible_update_property(GTK_ACCESSIBLE(n->widget),
                                   GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
    break;
  case EIDOS_UI_TOGGLE:
    n->widget = gtk_check_button_new_with_label(value);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(n->widget), c->checked);
    break;
  case EIDOS_UI_VIRTUAL_LIST:
  case EIDOS_UI_SCROLL:
    n->widget = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(n->widget),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    if (c->kind == EIDOS_UI_VIRTUAL_LIST) {
      n->document = native_fixed_new();
      gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(n->widget),
                                    n->document);
      g_signal_connect(
          gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(n->widget)),
          "value-changed", G_CALLBACK(adjustment_changed), n);
      GtkEventController *scroll =
          gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_VERTICAL);
      gtk_event_controller_set_propagation_phase(scroll, GTK_PHASE_CAPTURE);
      g_signal_connect(scroll, "scroll", G_CALLBACK(wheel), n);
      gtk_widget_add_controller(n->widget, scroll);
    }
    break;
  case EIDOS_UI_CANVAS: {
    n->widget = gtk_drawing_area_new();
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(n->widget), canvas_draw, n,
                                   NULL);
    if (!h->interactions) h->interactions = interactions_create(h);
    interactions_canvas(h->interactions, n);
    gtk_accessible_update_property(GTK_ACCESSIBLE(n->widget),
                                   GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
    break;
  }
  case EIDOS_UI_COLUMN:
  case EIDOS_UI_ROW:
  case EIDOS_UI_STACK:
    n->widget = native_fixed_new();
    break;
  default:
    g_error("Unsupported native node kind %u", c->kind);
  }
  n->overflow = gtk_widget_get_overflow(n->widget);
  g_free(value);
  g_free(label);
  char *name = g_strdup_printf("eidos-%u", c->id);
  gtk_widget_set_name(n->widget, name);
  g_free(name);
  g_hash_table_insert(h->nodes, GUINT_TO_POINTER(c->id), n);
  if (h->shortcuts) shortcuts_track_tree(h->shortcuts,n->widget);
  if (h->focus || h->shortcuts) g_object_set_data(G_OBJECT(n->widget), "eidos-focus-owner", n);
  if (c->parent < 0) {
    h->tree = n;
    gtk_widget_set_parent(n->widget, h->root);
  } else {
    Node *parent = lookup(h, c->parent);
    if (parent->kind == EIDOS_UI_SCROLL)
      gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(parent->widget),
                                    n->widget);
    else
      gtk_widget_set_parent(n->widget, parent->document ? parent->document
                                                        : parent->widget);
  }
  if (c->kind >= EIDOS_UI_BUTTON && c->kind <= EIDOS_UI_TOGGLE)
    g_signal_connect(n->widget,
                     c->kind == EIDOS_UI_BUTTON  ? "clicked"
                     : c->kind == EIDOS_UI_INPUT ? "changed"
                                                 : "toggled",
                     G_CALLBACK(changed), n);
}
static void remove_node(EidosHost *h, uint32_t id) {
  Node *n = lookup(h, id);
  transfers_remove(h->transfers,id);
  interactions_remove(h->interactions,id);
  menus_remove_node(h->menus,n);
  shortcuts_remove_node(h->shortcuts, id);
  g_object_set_data(G_OBJECT(n->widget), "eidos-focus-owner", NULL);
  g_signal_handlers_disconnect_by_data(n->widget, n);
  if (n->kind == EIDOS_UI_CANVAS || n->kind == EIDOS_UI_VIRTUAL_LIST) {
    GListModel *controllers = gtk_widget_observe_controllers(n->widget);
    for (guint i = 0; i < g_list_model_get_n_items(controllers); i++) {
      GObject *controller = g_list_model_get_item(controllers, i);
      g_signal_handlers_disconnect_by_data(controller, n);
      g_object_unref(controller);
    }
    g_object_unref(controllers);
  }
  if (n->kind == EIDOS_UI_CANVAS)
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(n->widget), NULL, NULL,
                                   NULL);
  if (n->kind == EIDOS_UI_VIRTUAL_LIST)
    g_signal_handlers_disconnect_by_data(
        gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(n->widget)), n);
  if (n->parent < 0) {
    gtk_widget_unparent(n->widget);
    h->tree = NULL;
  } else {
    Node *p = lookup(h, n->parent);
    if (p->kind == EIDOS_UI_SCROLL)
      gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(p->widget), NULL);
    else
      gtk_widget_unparent(n->widget);
  }
  g_hash_table_remove(h->nodes, GUINT_TO_POINTER(id));
}
static void append_number(GString *css, const char *property, double value,
                          const char *unit) {
  char number[G_ASCII_DTOSTR_BUF_SIZE];
  g_ascii_formatd(number, sizeof(number), "%.6f", value);
  g_string_append_printf(css, "%s:%s%s;", property, number, unit);
}
static void append_color(GString *css, const char *property, uint32_t rgba) {
  char alpha[G_ASCII_DTOSTR_BUF_SIZE];
  g_ascii_formatd(alpha, sizeof(alpha), "%.6f", (rgba & 255) / 255.0);
  g_string_append_printf(css, "%s:rgba(%u,%u,%u,%s);", property,
                         (rgba >> 24) & 255, (rgba >> 16) & 255,
                         (rgba >> 8) & 255, alpha);
}
static void font_attributes(GtkWidget *widget, PangoAttrList *attributes) {
  if (GTK_IS_LABEL(widget))
    gtk_label_set_attributes(GTK_LABEL(widget), attributes);
  else if (GTK_IS_ENTRY(widget))
    gtk_entry_set_attributes(GTK_ENTRY(widget), attributes);
  else
    for (GtkWidget *child = gtk_widget_get_first_child(widget); child;
         child = gtk_widget_get_next_sibling(child))
      font_attributes(child, attributes);
}
static void appearance(Node *n, const EidosAppearance *a) {
  if (!n->css) {
    n->css = gtk_css_provider_new();
    gtk_style_context_add_provider(gtk_widget_get_style_context(n->widget),
                                   GTK_STYLE_PROVIDER(n->css),
                                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  }
  GString *css = g_string_new("*{");
  if (a->mask & 1) {
    g_string_append(css, "background-image:none;");
    append_color(css, "background-color", a->background_rgba);
  }
  if (a->mask & 2)
    append_color(css, "color", a->foreground_rgba);
  if (a->mask & 4)
    append_color(css, "border-color", a->border_rgba);
  if (a->mask & 8)
    append_number(css, "font-size", a->font_size, "px");
  if (a->mask & 16) {
    g_string_append(css, "border-style:solid;");
    append_number(css, "border-width", a->border_width, "px");
  }
  if (a->mask & 32)
    append_number(css, "border-radius", a->corner_radius, "px");
  g_string_append(css, "}");
  gtk_css_provider_load_from_data(n->css, css->str, css->len);
  g_string_free(css, TRUE);
  if (n->kind >= EIDOS_UI_TEXT && n->kind <= EIDOS_UI_TOGGLE) {
    PangoAttrList *attributes = NULL;
    if (a->mask & 8) {
      attributes = pango_attr_list_new();
      pango_attr_list_insert(
          attributes, pango_attr_size_new_absolute((int)MIN(
                          (double)a->font_size * PANGO_SCALE, G_MAXINT)));
    }
    font_attributes(n->widget, attributes);
    if (attributes)
      pango_attr_list_unref(attributes);
  }
  gtk_widget_set_opacity(n->widget, a->mask & 64 ? a->opacity : 1);
  gtk_widget_set_sensitive(n->widget, !(a->mask & 128) || a->enabled);
  gtk_widget_set_overflow(n->widget,
                          a->mask & 32 ? GTK_OVERFLOW_HIDDEN : n->overflow);
}
static void node_free(gpointer pointer) {
  Node *n = pointer;
  if (n->extension.dispose) {
    n->extension.dispose(n->extension.context);
    g_object_unref(n->widget);
  }
  if (n->extension_context) {
    wake_unref(n->extension_context->wake);
    g_free(n->extension_context);
  }
  drawing_clear(&n->drawing);
  g_clear_object(&n->css);
  g_free(n);
}
static void flush(EidosHost *h) {
  if (h->closed || h->settling)
    return;
  h->settling = TRUE;
  check(h, environment_deliver(h->environment, h->app));
  for (unsigned pass = 0; pass < 64; pass++) {
    h->applying = 1;
    EidosCommands batch = {0};
    check(h, eidos_ui_updates(h->app, &batch));
    if (!batch.len) {
      if (pass == 0) {
        layout(h);
        h->applying = 0;
        continue;
      }
      h->applying = 0;
      break;
    }
    for (size_t i = 0; i < batch.len; i++) {
      const EidosCommand *c = &batch.data[i];
      if (c->op == EIDOS_HOST_INTENT) {
        g_queue_push_tail(&h->intents, g_bytes_new(c->text.data, c->text.len));
        schedule_callbacks(h);
        continue;
      }
      if (c->op >= 26 && c->op <= 29) {
        if (!h->transfers) h->transfers = transfers_create(h);
        transfers_command(h->transfers,c); continue;
      }
      if (c->op == 24 || c->op == 25) {
        if (!h->interactions) h->interactions = interactions_create(h);
        interactions_command(h->interactions,c); continue;
      }
      if (c->op >= 21 && c->op <= 23) { window_command(h,c); continue; }
      if (c->op >= 17 && c->op <= 20) {
        if (!h->menus) h->menus=menus_create(h);
        menus_command(h->menus,c); continue;
      }
      if (c->op == EIDOS_SHORTCUT_UPSERT || c->op == EIDOS_SHORTCUT_REMOVE) {
        if (!h->shortcuts) h->shortcuts = shortcuts_create(h);
        shortcuts_command(h->shortcuts, c); continue;
      }
      if (c->op == EIDOS_REQUEST_FOCUS || c->op == EIDOS_OBSERVE_FOCUS) {
        if (!h->focus) h->focus = focus_create(h);
        focus_command(h->focus, c);
        continue;
      }
      if (c->op == EIDOS_IMAGE_REGISTER || c->op == EIDOS_IMAGE_RELEASE) {
        images_command(h->images, c); continue;
      }
      if (c->op == EIDOS_SERVICE_REQUEST || c->op == EIDOS_SERVICE_CANCEL) {
        services_command(h->services, c);
        continue;
      }
      if (c->op == EIDOS_CREATE) {
        create(h, c);
        continue;
      }
      if (c->op == EIDOS_REMOVE) {
        remove_node(h, c->id);
        continue;
      }
      Node *n = lookup(h, c->id);
      if (c->op == EIDOS_SET_EXTENSION) {
        if (!n->extension.update)
          g_error("Unknown native extension");
        n->extension.update(n->extension.context,
                            c->native_extension.properties);
        continue;
      }
      if (c->op == EIDOS_SET_VIRTUAL) {
        n->virtual_info = c->virtual_info;
        virtual_sync(n);
        continue;
      }
      if (c->op == EIDOS_SET_DRAWING) {
        drawing_set(&n->drawing, &c->drawing);
        gtk_widget_queue_draw(n->widget);
        continue;
      }
      if (c->op == EIDOS_SET_APPEARANCE) {
        appearance(n, &c->appearance);
        continue;
      }
      if (c->op == EIDOS_MOVE) {
        GtkWidget *parent = gtk_widget_get_parent(n->widget);
        GtkWidget *previous = NULL, *child = gtk_widget_get_first_child(parent);
        uint32_t index = 0;
        while (child && index < c->index) {
          if (child != n->widget) {
            previous = child;
            index++;
          }
          child = gtk_widget_get_next_sibling(child);
        }
        gtk_widget_insert_after(n->widget, parent, previous);
        continue;
      }
      if (c->op == EIDOS_SET_BOOL)
        gtk_check_button_set_active(GTK_CHECK_BUTTON(n->widget), c->checked);
      else if (c->op == EIDOS_SET_TEXT) {
        char *value = text(c->text);
        switch (n->kind) {
        case EIDOS_UI_TEXT:
          gtk_label_set_text(GTK_LABEL(n->widget), value);
          break;
        case EIDOS_UI_BUTTON:
          gtk_button_set_label(GTK_BUTTON(n->widget), value);
          break;
        case EIDOS_UI_INPUT:
          if (!g_str_equal(gtk_editable_get_text(GTK_EDITABLE(n->widget)),
                           value))
            gtk_editable_set_text(GTK_EDITABLE(n->widget), value);
          break;
        case EIDOS_UI_TOGGLE:
          gtk_check_button_set_label(GTK_CHECK_BUTTON(n->widget), value);
          break;
        }
        g_free(value);
      }
    }
    layout(h);
    h->applying = 0;
    if (pass == 63)
      schedule(h);
  }
  h->settling = FALSE;
  images_drain(h->images);
  focus_schedule(h->focus);
  transfers_schedule(h->transfers);
  interactions_schedule(h->interactions);
  shortcuts_schedule(h->shortcuts);
}
static void virtual_sync(Node *n) {
  EidosHost *h = n->host;
  int old = h->applying;
  h->applying = 1;
  double page = MAX(1, n->frame.height),
         extent = MAX(page, MIN(1000000., n->virtual_info.extent));
  double range = MAX(0., n->virtual_info.extent - page),
         physical =
             range ? n->virtual_info.offset / range * (extent - page) : 0;
  gtk_widget_set_size_request(n->document, MAX(1, (int)n->frame.width),
                              (int)ceil(extent));
  GtkAdjustment *a =
      gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(n->widget));
  gtk_adjustment_configure(a, physical, 0, extent, 40, page * .9, page);
  GHashTableIter it;
  gpointer item;
  g_hash_table_iter_init(&it, h->nodes);
  while (g_hash_table_iter_next(&it, NULL, &item)) {
    Node *child = item;
    if (child->parent == (int32_t)n->id)
      native_place(child->widget, child->frame.x - n->frame.x,
                   child->frame.y - n->frame.y + physical,
                   (int)child->frame.width, (int)child->frame.height);
  }
  h->applying = old;
  if (n->sent_width != n->frame.width || n->sent_height != n->frame.height) {
    n->viewport_pending = TRUE;
    n->requested_offset = n->virtual_info.offset;
    schedule(h);
  }
}
static gboolean pump(gpointer context) {
  EidosHost *h = context;
  h->pending = 0;
  if (h->pumping) return G_SOURCE_REMOVE;
  h->pumping = TRUE;
  GArray *ids = g_array_new(FALSE, FALSE, sizeof(uint32_t));
  GHashTableIter it;
  gpointer item;
  g_hash_table_iter_init(&it, h->nodes);
  while (g_hash_table_iter_next(&it, NULL, &item)) {
    Node *n = item;
    if (n->viewport_pending)
      g_array_append_val(ids, n->id);
  }
  for (guint i = 0; i < ids->len; i++) {
    Node *n = g_hash_table_lookup(
        h->nodes, GUINT_TO_POINTER(g_array_index(ids, uint32_t, i)));
    if (!n)
      continue;
    n->viewport_pending = FALSE;
    n->sent_width = n->frame.width;
    n->sent_height = n->frame.height;
    check(h, eidos_ui_scroll(h->app, n->id, n->requested_offset, n->frame.width,
                             n->frame.height));
    flush(h);
  }
  g_array_free(ids, TRUE);
  flush(h);
  h->pumping = FALSE;
  focus_schedule(h->focus);
  transfers_schedule(h->transfers);
  interactions_schedule(h->interactions);
  shortcuts_schedule(h->shortcuts);
  return G_SOURCE_REMOVE;
}
static void schedule(EidosHost *h) {
  if (!h->pending && !h->closed) {
    GSource *source = g_idle_source_new();
    g_source_set_callback(source, pump, h, NULL);
    h->pending = g_source_attach(source, h->wake->context);
    g_source_unref(source);
  }
}
typedef struct {
  GtkWidget parent;
  EidosHost *host;
  GtkCssProvider *css;
  GtkOverflow overflow;
} EidosRoot;
typedef struct {
  GtkWidgetClass parent;
} EidosRootClass;
G_DEFINE_TYPE(EidosRoot, eidos_root, GTK_TYPE_WIDGET)
static void root_allocate(GtkWidget *widget, int width, int height,
                          int baseline) {
  (void)width;
  (void)height;
  (void)baseline;
  EidosRoot *r = (EidosRoot *)widget;
  if (r->host)
    layout(r->host);
}
static void root_measure(GtkWidget *widget, GtkOrientation orientation,
                         int size, int *min, int *natural, int *minbase,
                         int *natbase) {
  (void)size;
  EidosHost *h = ((EidosRoot *)widget)->host;
  *min = *natural = 0;
  if (h && h->intrinsic && h->preferred.height >= 0) {
    if (orientation == GTK_ORIENTATION_VERTICAL)
      *min = *natural = (int)ceilf(h->preferred.height);
    else
      *natural = (int)ceilf(h->preferred.width);
  }
  if (minbase)
    *minbase = -1;
  if (natbase)
    *natbase = -1;
}
static void root_dispose(GObject *object) {
  GtkWidget *child;
  while ((child = gtk_widget_get_first_child(GTK_WIDGET(object))))
    gtk_widget_unparent(child);
  G_OBJECT_CLASS(eidos_root_parent_class)->dispose(object);
}
static void root_snapshot(GtkWidget *widget, GtkSnapshot *snapshot) {
  GtkWidget *child = gtk_widget_get_first_child(widget);
  if (child)
    gtk_widget_snapshot_child(widget, child, snapshot);
}
static void eidos_root_class_init(EidosRootClass *cls) {
  GTK_WIDGET_CLASS(cls)->size_allocate = root_allocate;
  GTK_WIDGET_CLASS(cls)->measure = root_measure;
  GTK_WIDGET_CLASS(cls)->snapshot = root_snapshot;
  G_OBJECT_CLASS(cls)->dispose = root_dispose;
}
static void eidos_root_init(EidosRoot *root) { (void)root; }
static void metrics_changed(GObject *object, GParamSpec *property,
                            gpointer context) {
  (void)object;
  (void)property;
  EidosRoot *root = context;
  check(root->host, eidos_ui_invalidate_measurements(root->host->app));
  flush(root->host);
}
static gint descending_ids(gconstpointer a, gconstpointer b) {
  uint32_t left = GPOINTER_TO_UINT(a), right = GPOINTER_TO_UINT(b);
  return (left < right) - (left > right);
}
int eidos_host_destroy(EidosHost *h) {
  if (!h || h->closed)
    return 1;
  g_assert(h->owner == g_thread_self());
  int ok = eidos_ui_lifecycle(h->app, EIDOS_CLOSING);
  char *error = ok ? NULL : text(eidos_ui_last_error(h->app));
  if (!eidos_ui_clear_waker(h->app)) {
    if (ok)
      error = text(eidos_ui_last_error(h->app));
    ok = 0;
  }
  h->closed = TRUE;
  if (h->callback_source) {
    GSource *source = g_main_context_find_source_by_id(h->wake->context,
                                                       h->callback_source);
    if (source)
      g_source_destroy(source);
  }
  g_queue_clear_full(&h->intents, (GDestroyNotify)g_bytes_unref);
  GtkRoot *owner_window=gtk_widget_get_root(h->root);
  GtkWindow *managed_owner=NULL;
  if(owner_window) {
    g_signal_handlers_disconnect_by_data(owner_window,h);
    if(h->managed && g_object_get_data(G_OBJECT(owner_window),"eidos")==h) {
      g_object_steal_data(G_OBJECT(owner_window),"eidos");
      managed_owner=g_object_ref(GTK_WINDOW(owner_window));
    }
  }
  transfers_close(h->transfers); h->transfers=NULL;
  interactions_close(h->interactions); h->interactions=NULL;
  menus_close(h->menus); h->menus=NULL;
  shortcuts_close(h->shortcuts); h->shortcuts = NULL;
  focus_close(h->focus); h->focus = NULL;
  environment_close(h->environment); h->environment = NULL;
  images_close(h->images); h->images = NULL;
  services_close(h->services);
  h->services = NULL;
  g_mutex_lock(&h->wake->lock);
  h->wake->host = NULL;
  for (guint i = 0; i < h->wake->deliveries->len; i++)
    g_source_destroy(g_ptr_array_index(h->wake->deliveries, i));
  g_ptr_array_set_size(h->wake->deliveries, 0);
  if (h->wake->source_id) {
    GSource *source =
        g_main_context_find_source_by_id(h->wake->context, h->wake->source_id);
    if (source)
      g_source_destroy(source);
  }
  g_mutex_unlock(&h->wake->lock);
  if (h->pending) {
    GSource *source =
        g_main_context_find_source_by_id(h->wake->context, h->pending);
    if (source)
      g_source_destroy(source);
  }
  g_signal_handlers_disconnect_by_data(h->root,h);
  ((EidosRoot *)h->root)->host = NULL;
  g_signal_handlers_disconnect_by_data(h->root, h->root);
  g_signal_handlers_disconnect_by_data(gtk_widget_get_settings(h->root),
                                       h->root);
  GList *ids = g_hash_table_get_keys(h->nodes);
  ids = g_list_sort(ids, descending_ids);
  for (GList *item = ids; item; item = item->next)
    remove_node(h, GPOINTER_TO_UINT(item->data));
  g_list_free(ids);
  g_hash_table_destroy(h->nodes);
  g_object_unref(h->root);
  eidos_ui_destroy(h->app);
  eidos_native_registry_destroy(h->registry);
  wake_unref(h->wake);
  g_free(h);
  if(managed_owner) { gtk_window_destroy(managed_owner); g_object_unref(managed_owner); }
  if (error) {
    g_printerr("Eidos closing: %s\n", error);
    g_free(error);
  }
  return ok;
}
static void dispose(gpointer context) { eidos_host_destroy(context); }
void eidos_host_drain(EidosHost *h) {
  g_assert(h->owner == g_thread_self());
  if (!h->closed && !h->pumping) {
    h->pumping = TRUE;
    check(h, eidos_ui_dispatch(h->app));
    flush(h);
    h->pumping = FALSE;
    focus_schedule(h->focus);
  transfers_schedule(h->transfers);
  interactions_schedule(h->interactions);
  shortcuts_schedule(h->shortcuts);
  }
}
void eidos_host_lifecycle(EidosHost *h, uint32_t event) {
  g_assert(h->owner == g_thread_self());
  if (!h->closed) {
    check(h, eidos_ui_lifecycle(h->app, event));
    flush(h);
  }
}
void eidos_host_resize(EidosHost *h) {
  g_assert(h->owner == g_thread_self());
  if (!h->closed)
    flush(h);
}
void eidos_host_set_callbacks(EidosHost *h, EidosHostIntent intent,
                              EidosHostPreferredSize preferred, void *context) {
  g_assert(h->owner == g_thread_self());
  h->intent = intent;
  h->size_changed = preferred;
  h->callback_context = context;
}
int eidos_host_update_snapshot(EidosHost *h, EidosBytes payload) {
  g_assert(h->owner == g_thread_self());
  if (h->closed || h->applying || h->settling || !eidos_ui_snapshot(h->app, payload))
    return 0;
  flush(h);
  return 1;
}
EidosUiSize eidos_host_size_that_fits(EidosHost *h, float width) {
  g_assert(h->owner == g_thread_self());
  if (h->closed || h->applying || h->settling || !isfinite(width) || width < 0)
    return (EidosUiSize){0, -1};
  h->intrinsic = TRUE;
  h->proposed_width = width;
  flush(h);
  return h->preferred;
}
void eidos_host_use_fixed_viewport(EidosHost *h) {
  g_assert(h->owner == g_thread_self());
  if (!h->closed && h->intrinsic && !h->applying && !h->settling) {
    h->intrinsic = FALSE;
    h->preferred.height = h->delivered.height = -1;
    gtk_widget_queue_resize(h->root);
    flush(h);
  }
}
GtkWidget *eidos_host_root(EidosHost *h) { return h->root; }
EidosHost *eidos_host_create_application(EidosNativeRegistry *registry) {
  EidosUi *app = eidos_app_create();
  if (!app)
    g_error("Could not create Eidos application");
  return eidos_host_create(app, registry);
}
static void window_capabilities(GObject *, GParamSpec *, gpointer);
static EidosHost *host_create_internal(EidosUi *app, EidosNativeRegistry *registry, gboolean managed);
EidosHost *eidos_host_create(EidosUi *app, EidosNativeRegistry *registry) {
  return host_create_internal(app,registry,FALSE);
}
static EidosHost *host_create_internal(EidosUi *app, EidosNativeRegistry *registry, gboolean managed) {
  EidosHost *h = g_new0(EidosHost, 1);
  h->app = app;
  h->preferred.height = h->delivered.height = -1;
  h->managed = managed;
  h->registry = registry;
  h->owner = g_thread_self();
  h->nodes =
      g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, node_free);
  h->wake = g_new0(WakeToken, 1);
  g_mutex_init(&h->wake->lock);
  h->wake->deliveries =
      g_ptr_array_new_with_free_func((GDestroyNotify)g_source_unref);
  h->wake->references = 1;
  h->wake->host = h;
  h->wake->context = g_main_context_ref_thread_default();
  h->root = g_object_ref_sink(g_object_new(eidos_root_get_type(), NULL));
  ((EidosRoot *)h->root)->host = h;
  g_signal_connect(h->root,"notify::root",G_CALLBACK(window_capabilities),h);
  h->services = services_create(app, gtk_widget_get_display(h->root),
                                 h->wake->context, wake_schedule, services_ready, services_window, h->wake);
  h->images = images_create(h->wake->context, services_ready, h->wake);
  g_signal_connect(h->root, "notify::scale-factor", G_CALLBACK(metrics_changed),
                   h->root);
  GtkSettings *settings = gtk_widget_get_settings(h->root);
  h->environment = environment_create(settings, wake_schedule, h->wake);
  const char *properties[] = {"notify::gtk-application-prefer-dark-theme",
                              "notify::gtk-theme-name", "notify::gtk-font-name",
                              "notify::gtk-xft-dpi"};
  for (unsigned i = 0; i < G_N_ELEMENTS(properties); i++)
    g_signal_connect_object(settings, properties[i],
                            G_CALLBACK(metrics_changed), h->root, 0);
  check(h, eidos_ui_set_waker(app, wake_schedule, h->wake));
  flush(h);
  return h;
}
typedef struct {
  WakeToken *wake;
  uint32_t id;
  GBytes *payload;
  GSource *source;
} ExtensionDelivery;
static gboolean extension_deliver(gpointer pointer) {
  ExtensionDelivery *delivery = pointer;
  g_mutex_lock(&delivery->wake->lock);
  EidosHost *h = delivery->wake->host;
  g_ptr_array_remove_fast(delivery->wake->deliveries, delivery->source);
  g_mutex_unlock(&delivery->wake->lock);
  if (h && g_hash_table_contains(h->nodes, GUINT_TO_POINTER(delivery->id))) {
    if (delivery->payload) {
      gsize length;
      const void *data = g_bytes_get_data(delivery->payload, &length);
      check(h, eidos_ui_extension_event(h->app, delivery->id,
                                        (EidosBytes){data, length}));
    } else
      check(h, eidos_ui_invalidate_node(h->app, delivery->id));
    flush(h);
  }
  return G_SOURCE_REMOVE;
}
static void extension_delivery_free(gpointer pointer) {
  ExtensionDelivery *delivery = pointer;
  if (delivery->payload)
    g_bytes_unref(delivery->payload);
  wake_unref(delivery->wake);
  g_free(delivery);
}
static void extension_post(ExtensionContext *context, GBytes *payload) {
  ExtensionDelivery *delivery = g_new0(ExtensionDelivery, 1);
  delivery->wake = wake_ref(context->wake);
  delivery->id = context->id;
  delivery->payload = payload;
  GSource *source = g_idle_source_new();
  g_source_set_callback(source, extension_deliver, delivery,
                        extension_delivery_free);
  delivery->source = source;
  g_mutex_lock(&context->wake->lock);
  if (context->wake->host) {
    g_ptr_array_add(context->wake->deliveries, source);
    g_source_attach(source, context->wake->context);
  } else
    g_source_unref(source);
  g_mutex_unlock(&context->wake->lock);
}
static void extension_emit(void *context, EidosBytes payload) {
  extension_post(context, g_bytes_new(payload.data, payload.len));
}
static void extension_invalidate(void *context) {
  extension_post(context, NULL);
}
static void active_changed(GObject *window, GParamSpec *property,
                           gpointer context) {
  (void)property;
  eidos_host_lifecycle(context, gtk_window_is_active(GTK_WINDOW(window))
                                    ? EIDOS_ACTIVATE
                                    : EIDOS_DEACTIVATE);
}
static void window_capabilities(GObject *root, GParamSpec *property, gpointer data) {
  (void)property; EidosHost *h=data;
  if(h->closed) return;
  GtkRoot *owner=gtk_widget_get_root(GTK_WIDGET(root));
  uint8_t caps[8]={1,0,0,0,0,0,0,0};
  if(owner && GTK_IS_WINDOW(owner)) caps[4]=h->managed?7:1;
  check(h,eidos_ui_host_capabilities(h->app,(EidosBytes){caps,sizeof caps}));
}
static void window_attach(EidosUi *app) {
  EidosNativeRegistry *registry=eidos_native_registry_create();
  eidos_register_application_extensions(registry);
  EidosHost *h=host_create_internal(app,registry,TRUE);
  GtkWidget *window=gtk_application_window_new(application_manager);
  GtkWidget *box=gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
  gtk_widget_set_vexpand(h->root,TRUE);
  gtk_box_append(GTK_BOX(box),h->root);
  gtk_window_set_child(GTK_WINDOW(window),box);
  char *title=text(eidos_ui_title(h->app)); gtk_window_set_title(GTK_WINDOW(window),title); g_free(title);
  EidosUiSize size=eidos_ui_initial_size(h->app);
  gtk_window_set_default_size(GTK_WINDOW(window),size.width,size.height);
  g_signal_connect(window,"notify::is-active",G_CALLBACK(active_changed),h);
  g_object_set_data_full(G_OBJECT(window),"eidos",h,dispose);
  eidos_host_lifecycle(h,EIDOS_LAUNCH);
  uint64_t token=eidos_ui_window_token(h->app);
  if(token) check(h,eidos_window_event(token,1));
  gtk_window_present(GTK_WINDOW(window));
}
static void activate(GtkApplication *application,gpointer context) {
  EidosUi **initial=context;
  if(*initial) { EidosUi *app=*initial; *initial=NULL; window_attach(app); }
  else { GtkWindow *window=gtk_application_get_active_window(application); if(window) gtk_window_present(window); }
}
#ifndef EIDOS_EXTERNAL_HOST
int main(int argc, char **argv) {
  gtk_init();
  EidosUi *application = eidos_app_create();
  if (!application)
    return 1;
  char *identifier = text(eidos_ui_identifier(application));
  GtkApplication *app = gtk_application_new(identifier, G_APPLICATION_DEFAULT_FLAGS);
  g_free(identifier);
  application_manager=app;
  g_signal_connect(app,"activate",G_CALLBACK(activate),&application);
  int result=g_application_run(G_APPLICATION(app),argc,argv);
  if(application) eidos_ui_destroy(application);
  eidos_windows_shutdown();
  application_manager=NULL;
  g_object_unref(app);
  return result;
}

#endif
