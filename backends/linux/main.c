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
#include "otp.h"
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
  char *spoken_label;
  gboolean secondary_placeholder, custom_placeholder;
  GtkEditable *composition_delegate;
  GtkOverflow overflow;
  GtkAlign button_alignment;
  GtkWidget *caption, *disclosure;
  guint navigation_keys;
  uint32_t reveal_target;
  gboolean observes_button, navigation_back, context_menu, middle_click, blocked, disabled;
  guint overlay_event, overlay_action;
  struct OverlaySurface *surface;
  GtkEventControllerMotion *hover;
  gboolean hovered;
  uint8_t button_state;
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
#ifdef EIDOS_STORY_WATCH
  double story_offsets[2];
  gboolean restore_story;
#endif
  gboolean managed;
  guint color_scheme;
  EidosUi *app;
  GtkWidget *root;
  GHashTable *nodes;
  Node *tree, *modal;
  GList *surfaces;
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
  if (node->kind == EIDOS_UI_OTP_INPUT || node->kind == EIDOS_UI_OTP_DISPLAY)
    return (EidosUiSize){width < 0 ? 360 : MIN(width, 360),
                         height < 0 ? 52 : MIN(height, 52)};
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
  if (node->kind == EIDOS_UI_TEXT && width >= 0 &&
      gtk_label_get_single_line_mode(GTK_LABEL(widget)))
    return (EidosUiSize){MIN(width, w), v};
  return (EidosUiSize){w, v};
}
static void schedule(EidosHost *h);
#include "focus.h"
#include "shortcuts.h"
#include "menus.h"
#include "application_windows.h"
#include "interactions.h"
#include "transfers.h"
static void flush(EidosHost *h);
#include "overlays.h"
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
static void reveal_target(Node *scroll) {
  Node *target = g_hash_table_lookup(scroll->host->nodes, GUINT_TO_POINTER(scroll->reveal_target));
  scroll->reveal_target = 0;
  if (!target || !gtk_widget_is_ancestor(target->widget, scroll->widget) ||
      !gtk_widget_is_visible(target->widget) || target->frame.height <= 0)
    return;
  GtkAdjustment *a = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scroll->widget));
  double page = gtk_adjustment_get_page_size(a);
  if (page <= 0)
    return;
  double top = target->frame.y - scroll->frame.y;
  double end = top + target->frame.height - page;
  gtk_adjustment_set_value(a, CLAMP(gtk_adjustment_get_value(a), MIN(top, end), MAX(top, end)));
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
    if (n->extension.update == control_update)
      toolbar_resize(n->extension.context, (int)r->width);
    if (n->kind == EIDOS_UI_ICON)
      gtk_image_set_pixel_size(GTK_IMAGE(n->widget),
                               MAX(1, (int)MIN(r->width, r->height)));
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
  gboolean reveal = FALSE;
  GHashTableIter it;
  gpointer item;
  g_hash_table_iter_init(&it, h->nodes);
  while (g_hash_table_iter_next(&it, NULL, &item)) {
    Node *n = item;
    reveal |= n->reveal_target != 0;
    if (n->kind == EIDOS_UI_VIRTUAL_LIST)
      virtual_sync(n);
  }
  overlay_layout(h);
  if (h->tree)
    gtk_widget_allocate(h->tree->widget, (int)h->tree->frame.width,
                        (int)h->tree->frame.height, -1, NULL);
  if (reveal) {
    g_hash_table_iter_init(&it, h->nodes);
    while (g_hash_table_iter_next(&it, NULL, &item)) {
      Node *scroll = item;
      if (scroll->reveal_target)
        reveal_target(scroll);
    }
  }
  if (!h->settling)
    schedule(h);
}
// GtkText keeps preedit outside the editable buffer. A cancellation may
// therefore clear the preedit without a corresponding "changed" signal.
static void input_preedit(GtkText *editor, const char *text, gpointer context) {
  Node *n = context;
  EidosHost *h = n->host;
  if (h->closed || h->applying || GTK_EDITABLE(editor) != n->composition_delegate ||
      g_hash_table_lookup(h->nodes, GUINT_TO_POINTER(n->id)) != n ||
      !gtk_widget_is_sensitive(n->widget) || !gtk_widget_is_visible(n->widget))
    return;
  check(h, eidos_ui_event(h->app, n->id, EIDOS_COMPOSITION,
                          (EidosBytes){NULL, 0}, text && *text));
  flush(h);
}
static void changed(GtkWidget *widget, gpointer context) {
  Node *n = context;
  EidosHost *h = n->host;
  if (h->applying)
    return;
  gboolean input = n->kind == EIDOS_UI_SEARCH_FIELD || n->kind == EIDOS_UI_NUMBER_FIELD ||
                   n->kind == EIDOS_UI_INPUT || n->kind == EIDOS_UI_SECURE_INPUT ||
                   n->kind == EIDOS_UI_OTP_INPUT;
  const char *value = input ? gtk_editable_get_text(GTK_EDITABLE(widget)) : "";
  uint8_t checked = 0;
  uint32_t event = input ? EIDOS_TEXT_EDIT : EIDOS_CLICK;
  if (n->kind == EIDOS_UI_RADIO && !gtk_check_button_get_active(GTK_CHECK_BUTTON(widget)))
    return;
  if (n->kind == EIDOS_UI_TOGGLE) {
    checked = gtk_check_button_get_active(GTK_CHECK_BUTTON(widget));
    event = EIDOS_TOGGLE_EDIT;
  } else if (n->kind == EIDOS_UI_SWITCH) {
    checked = gtk_switch_get_active(GTK_SWITCH(widget));
    event = EIDOS_TOGGLE_EDIT;
  }
  check(h, eidos_ui_event(h->app, n->id, event,
                          (EidosBytes){(const uint8_t *)value, strlen(value)},
                          checked));
  flush(h);
}
static void middle_released(GtkGestureClick *gesture, int count, double x,
                            double y, gpointer data) {
  Node *n = data;
  EidosHost *h = n->host;
  GtkWidget *widget = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));
  if (count < 1 || h->closed || h->applying || widget != n->widget ||
      g_hash_table_lookup(h->nodes, GUINT_TO_POINTER(n->id)) != n ||
      !gtk_widget_get_mapped(widget) || !gtk_widget_is_sensitive(widget) ||
      !gtk_widget_contains(widget, x, y))
    return;
  check(h, eidos_ui_event(h->app, n->id, EIDOS_MIDDLE_CLICK, (EidosBytes){0}, 0));
  flush(h);
}
static void scrim_released(GtkGestureClick *gesture, int count, double x,
                           double y, gpointer data) {
  (void)count;
  GtkWidget *widget = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));
  if (gtk_widget_get_mapped(widget) && gtk_widget_is_sensitive(widget) &&
      gtk_widget_contains(widget, x, y))
    changed(widget, data);
}
static void switch_changed(GObject *object, GParamSpec *property, gpointer data) {
  (void)property;
  changed(GTK_WIDGET(object), data);
}
static uint32_t modifiers(GdkModifierType value);
static void submitted(GtkWidget *widget, gpointer data) {
  Node *n = data;
  EidosHost *h = n->host;
  if (h->applying || !gtk_widget_is_sensitive(widget))
    return;
  GdkSeat *seat = gdk_display_get_default_seat(gtk_widget_get_display(widget));
  GdkDevice *keyboard = seat ? gdk_seat_get_keyboard(seat) : NULL;
  uint8_t bits = keyboard ? modifiers(gdk_device_get_modifier_state(keyboard)) : 0;
  check(h, eidos_ui_event(h->app, n->id, EIDOS_SUBMIT, (EidosBytes){0}, bits));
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
// GTK updates HIDDEN after emitting map. Apply the decorative override
// once mapping has finished, including after a window is shown again.
static gboolean hide_decoration_idle(gpointer widget) {
  if (gtk_widget_get_mapped(widget))
    gtk_accessible_update_state(GTK_ACCESSIBLE(widget),
                                GTK_ACCESSIBLE_STATE_HIDDEN, TRUE, -1);
  return G_SOURCE_REMOVE;
}
static void hide_decoration(GtkWidget *widget, gpointer data) {
  (void)data;
  GSource *source = g_idle_source_new();
  g_source_set_callback(source, hide_decoration_idle, g_object_ref(widget),
                        g_object_unref);
  g_source_attach(source, g_main_context_get_thread_default());
  g_source_unref(source);
}

static const char *symbolic_icon(const char *value) {
  static const struct { const char *key, *name; } names[] = {
    {"add", "list-add-symbolic"}, {"remove", "list-remove-symbolic"},
    {"close", "window-close-symbolic"}, {"search", "system-search-symbolic"},
    {"settings", "preferences-system-symbolic"}, {"back", "go-previous-symbolic"},
    {"forward", "go-next-symbolic"}, {"check", "object-select-symbolic"},
    {"disclosure-end", "pan-end-symbolic"}, {"disclosure-down", "pan-down-symbolic"},
    {"note", "document-edit-symbolic"}, {"checklist", "view-list-symbolic"},
    {"link", "insert-link-symbolic"},
    {"delete", "user-trash-symbolic"}, {"more", "view-more-symbolic"}
  };
  for (size_t i = 0; i < G_N_ELEMENTS(names); i++)
    if (!strcmp(value, names[i].key))
      return names[i].name;
  return "image-missing-symbolic";
}

static void hover_changed(GObject *controller, GParamSpec *property, gpointer context) {
  (void)controller;
  (void)property;
  schedule(((Node *)context)->host);
}

static void button_flags_changed(GtkWidget *widget, GtkStateFlags previous,
                                 gpointer context) {
  GtkStateFlags changed = previous ^ gtk_widget_get_state_flags(widget);
  if (changed & (GTK_STATE_FLAG_PRELIGHT | GTK_STATE_FLAG_ACTIVE |
                 GTK_STATE_FLAG_INSENSITIVE))
    schedule(((Node *)context)->host);
}

static void appearance(Node *n, const EidosAppearance *a);
// Navigation belongs to the application click handler.
static gboolean application_link(GtkLinkButton *button, gpointer data) {
  (void)button;
  (void)data;
  return TRUE;
}
static GtkWidget *action_button(Node *n, guint role, const char *value) {
  if (role == 1)
    return gtk_toggle_button_new_with_label(value);
  if (role == 2) {
    GtkWidget *link = gtk_link_button_new_with_label("", value);
    g_signal_connect(link, "activate-link", G_CALLBACK(application_link), NULL);
    return link;
  }
  if (role != 3 && role != 4 && role != 6 && role != 7)
    return gtk_button_new_with_label(value);
  GtkWidget *button = gtk_button_new();
  GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  n->caption = gtk_label_new(value);
  gtk_widget_set_visible(n->caption, *value != 0);
  gtk_box_append(GTK_BOX(row), n->caption);
  if (role == 6) {
    n->disclosure = gtk_image_new_from_icon_name("pan-end-symbolic");
    gtk_box_prepend(GTK_BOX(row), n->disclosure);
  } else {
    gtk_box_append(GTK_BOX(row), gtk_image_new_from_icon_name("pan-down-symbolic"));
    gtk_accessible_update_property(GTK_ACCESSIBLE(button),
                                   GTK_ACCESSIBLE_PROPERTY_HAS_POPUP, TRUE, -1);
  }
  gtk_widget_set_halign(row, GTK_ALIGN_CENTER);
  gtk_button_set_child(GTK_BUTTON(button), row);
  return button;
}
static char *current_theme_name(GtkSettings *settings) {
  const char *theme = g_getenv("GTK_THEME");
  g_autofree char *name = NULL;
  if (!theme || !*theme) {
    g_object_get(settings, "gtk-theme-name", &name, NULL);
    theme = name ? name : "";
  }
  return g_ascii_strdown(theme, -1);
}
static gboolean high_contrast_theme(const char *base) {
  return strstr(base, "highcontrast") || strstr(base, "high-contrast") ||
         strstr(base, "-hc") || strstr(base, ":hc");
}
static void update_overshoot(GtkSettings *settings, GParamSpec *property,
                             GtkCssProvider *provider) {
  (void)property;
  g_autofree char *base = current_theme_name(settings);
  gboolean contrast = high_contrast_theme(base);
  base[strcspn(base, "-:")] = '\0';
  gboolean supported = !contrast && (g_str_equal(base, "yaru") ||
                                      g_str_equal(base, "adwaita") ||
                                      g_str_equal(base, "default"));
  // GTK switches from 100px of overshoot to 50px on release. Cap both
  // gradients at their release sizes while retaining the native fade.
  const char *css = "scrolledwindow > overshoot.top, scrolledwindow > overshoot.bottom {"
                    "background-size: 100% min(calc(3% + 0px), calc(0% + 1.5px)),"
                    "100% min(calc(50% + 0px), calc(0% + 25px));}";
  gtk_css_provider_load_from_data(provider, supported ? css : "", -1);
}
static void style_overshoot(GtkWidget *widget) {
  if (gtk_check_version(4, 22, 0))
    return;
  GtkSettings *settings = gtk_widget_get_settings(widget);
  const char *key = "eidos-overshoot";
  GtkCssProvider *provider = g_object_get_data(G_OBJECT(settings), key);
  if (!provider) {
    provider = gtk_css_provider_new();
    g_object_set_data_full(G_OBJECT(settings), key, provider, g_object_unref);
    update_overshoot(settings, NULL, provider);
    g_signal_connect_object(settings, "notify::gtk-theme-name",
                            G_CALLBACK(update_overshoot), provider, 0);
  }
  gtk_style_context_add_provider(gtk_widget_get_style_context(widget),
                                 GTK_STYLE_PROVIDER(provider),
                                 GTK_STYLE_PROVIDER_PRIORITY_APPLICATION - 1);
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
  case EIDOS_UI_BADGE:
    n->widget = gtk_label_new(value);
    if (c->label.len)
      gtk_accessible_update_property(GTK_ACCESSIBLE(n->widget),
                                     GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
    appearance(n, &(EidosAppearance){0});
    break;
  case EIDOS_UI_TEXT:
    // GTK roles must be set before the accessibility context is realized.
    n->widget = c->index >= 1 && c->index <= 6
        ? g_object_new(GTK_TYPE_LABEL, "accessible-role", GTK_ACCESSIBLE_ROLE_HEADING,
                       "label", value, NULL)
        : gtk_label_new(value);
    gtk_label_set_xalign(GTK_LABEL(n->widget), 0.f);
    gtk_label_set_wrap(GTK_LABEL(n->widget), TRUE);
    if (c->checked)
      gtk_label_set_selectable(GTK_LABEL(n->widget), TRUE);
    break;
  case EIDOS_UI_ICON:
    n->widget = gtk_image_new_from_icon_name(symbolic_icon(value));
    if (c->label.len)
      gtk_accessible_update_property(GTK_ACCESSIBLE(n->widget),
                                     GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
    else
      g_signal_connect_after(n->widget, "map", G_CALLBACK(hide_decoration), NULL);
    break;
  case EIDOS_UI_SCRIM: {
    n->widget = g_object_new(GTK_TYPE_DRAWING_AREA, "accessible-role",
                             GTK_ACCESSIBLE_ROLE_NONE, NULL);
    gtk_widget_set_focusable(n->widget, FALSE);
    GtkGesture *click = gtk_gesture_click_new();
    g_signal_connect(click, "released", G_CALLBACK(scrim_released), n);
    gtk_widget_add_controller(n->widget, GTK_EVENT_CONTROLLER(click));
    break;
  }
  case EIDOS_UI_CONTENT_BUTTON:
    n->widget = gtk_button_new();
    n->document = native_fixed_new();
    gtk_widget_set_can_target(n->document, FALSE);
    g_signal_connect_after(n->document, "map", G_CALLBACK(hide_decoration), NULL);
    gtk_button_set_child(GTK_BUTTON(n->widget), n->document);
    gtk_accessible_update_property(GTK_ACCESSIBLE(n->widget),
                                   GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
    break;
  case EIDOS_UI_BUTTON:
    n->widget = action_button(n, c->index, value);
    if (c->index == 4 || c->index == 5) {
      gtk_widget_add_css_class(lookup(h, c->parent)->widget, "linked");
      gtk_widget_add_css_class(lookup(h, c->parent)->widget, "horizontal");
    }
    if (c->label.len)
      gtk_accessible_update_property(GTK_ACCESSIBLE(n->widget),
                                     GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
    n->button_alignment =
        gtk_widget_get_halign(gtk_button_get_child(GTK_BUTTON(n->widget)));
    break;
  case EIDOS_UI_OTP_DISPLAY:
    n->widget = otp_display_new(c->index, label, value);
    break;
  case EIDOS_UI_SEARCH_FIELD:
  case EIDOS_UI_NUMBER_FIELD:
  case EIDOS_UI_INPUT:
  case EIDOS_UI_SECURE_INPUT:
  case EIDOS_UI_OTP_INPUT:
    n->widget = c->kind == EIDOS_UI_OTP_INPUT ? otp_new(c->index, c->checked)
              : c->kind == EIDOS_UI_SEARCH_FIELD ? gtk_search_entry_new()
              : c->kind == EIDOS_UI_SECURE_INPUT && !c->checked ? gtk_password_entry_new()
                                                 : gtk_entry_new();
    if (c->kind == EIDOS_UI_NUMBER_FIELD)
      gtk_entry_set_input_purpose(GTK_ENTRY(n->widget), c->index ? GTK_INPUT_PURPOSE_NUMBER : GTK_INPUT_PURPOSE_DIGITS);
    if (c->kind == EIDOS_UI_SEARCH_FIELD)
      g_object_set(n->widget, "placeholder-text", label, NULL);
    if (c->kind == EIDOS_UI_INPUT)
      g_object_set_data_full(G_OBJECT(n->widget), "eidos-input-label", g_strdup(label), g_free);
    gtk_editable_set_text(GTK_EDITABLE(n->widget), value);
    if (c->kind == EIDOS_UI_OTP_INPUT)
      gtk_editable_set_position(GTK_EDITABLE(n->widget), -1);
    gtk_accessible_update_property(GTK_ACCESSIBLE(n->widget),
                                   GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
    break;
  case EIDOS_UI_RADIO:
  case EIDOS_UI_CHECKBOX:
  case EIDOS_UI_TOGGLE:
    if (c->kind == EIDOS_UI_CHECKBOX && !c->text.len && c->label.len) {
      n->widget = gtk_check_button_new();
      gtk_accessible_update_property(GTK_ACCESSIBLE(n->widget),
                                     GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
    } else {
      n->widget = gtk_check_button_new_with_label(value);
    }
    gtk_check_button_set_active(GTK_CHECK_BUTTON(n->widget), c->checked);
    break;
  case EIDOS_UI_SWITCH:
    n->widget = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(n->widget), c->checked);
    gtk_accessible_update_property(GTK_ACCESSIBLE(n->widget),
                                   GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
    break;
  case EIDOS_UI_VIRTUAL_LIST:
  case EIDOS_UI_SCROLL:
    n->widget = gtk_scrolled_window_new();
    style_overshoot(n->widget);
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
    if (c->kind == EIDOS_UI_RADIO) {
      GtkWidget *sibling = gtk_widget_get_first_child(parent->widget);
      for (; sibling; sibling = gtk_widget_get_next_sibling(sibling)) {
        if (GTK_IS_CHECK_BUTTON(sibling)) {
          gtk_check_button_set_group(GTK_CHECK_BUTTON(n->widget), GTK_CHECK_BUTTON(sibling));
          break;
        }
      }
    }
    if (parent->kind == EIDOS_UI_SCROLL)
      gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(parent->widget),
                                    n->widget);
    else
      gtk_widget_set_parent(n->widget, parent->document ? parent->document
                                                        : parent->widget);
  }
  if (c->kind == EIDOS_UI_BUTTON || c->kind == EIDOS_UI_CONTENT_BUTTON)
    g_signal_connect(n->widget, "clicked", G_CALLBACK(changed), n);
  else if (c->kind == EIDOS_UI_SEARCH_FIELD || c->kind == EIDOS_UI_NUMBER_FIELD ||
           c->kind == EIDOS_UI_INPUT || c->kind == EIDOS_UI_SECURE_INPUT ||
           c->kind == EIDOS_UI_OTP_INPUT)
    g_signal_connect(n->widget, "changed", G_CALLBACK(changed), n);
  else if (c->kind == EIDOS_UI_TOGGLE || c->kind == EIDOS_UI_RADIO || c->kind == EIDOS_UI_CHECKBOX)
    g_signal_connect(n->widget, "toggled", G_CALLBACK(changed), n);
  else if (c->kind == EIDOS_UI_SWITCH)
    g_signal_connect(n->widget, "notify::active", G_CALLBACK(switch_changed), n);
}
static void remove_node(EidosHost *h, uint32_t id) {
  Node *n = lookup(h, id);
  overlay_remove(n);
  transfers_remove(h->transfers,id);
  interactions_remove(h->interactions,id);
  menus_remove_node(h->menus,n);
  shortcuts_remove_node(h->shortcuts, id);
  g_object_set_data(G_OBJECT(n->widget), "eidos-focus-owner", NULL);
  if (n->composition_delegate) {
    g_signal_handlers_disconnect_by_data(n->composition_delegate, n);
    g_clear_object(&n->composition_delegate);
  }
  g_signal_handlers_disconnect_by_data(n->widget, n);
  if (n->hover || n->context_menu || n->middle_click || n->kind == EIDOS_UI_SCRIM ||
      n->kind == EIDOS_UI_CANVAS || n->kind == EIDOS_UI_VIRTUAL_LIST) {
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
static void sync_placeholder(Node *n) {
  const char *hint = g_object_get_data(G_OBJECT(n->widget), "eidos-explicit-placeholder");
  if (!hint) hint = n->secondary_placeholder || n->custom_placeholder
      ? g_object_get_data(G_OBJECT(n->widget), "eidos-input-label") : NULL;
  if (g_strcmp0(gtk_entry_get_placeholder_text(GTK_ENTRY(n->widget)), hint))
    gtk_entry_set_placeholder_text(GTK_ENTRY(n->widget), hint);
}
static void placeholder_theme(GtkSettings *settings, GParamSpec *property,
                              GtkCssProvider *provider) {
  (void)property;
  g_autofree char *name = current_theme_name(settings);
  GString *css = g_string_new("placeholder {opacity:1;");
  if (high_contrast_theme(name))
    g_string_append(css, "color:@theme_fg_color;");
  else
    append_color(css, "color", GPOINTER_TO_UINT(
        g_object_get_data(G_OBJECT(provider), "eidos-rgba")));
  g_string_append_c(css, '}');
  gtk_css_provider_load_from_data(provider, css->str, css->len);
  g_string_free(css, TRUE);
}
static void placeholder_color(Node *n, gboolean enabled, uint32_t rgba) {
  n->custom_placeholder = enabled;
  if (enabled) sync_placeholder(n);
  // Scope the provider to GtkText's placeholder child. Leave the editor,
  // its selection and all other entries on the display untouched.
  GtkEditable *delegate = gtk_editable_get_delegate(GTK_EDITABLE(n->widget));
  for (GtkWidget *child = delegate ? gtk_widget_get_first_child(GTK_WIDGET(delegate)) : NULL;
       child; child = gtk_widget_get_next_sibling(child)) {
    if (!g_str_equal(gtk_widget_get_css_name(child), "placeholder")) continue;
    const char *key = "eidos-placeholder-css";
    GtkCssProvider *provider = g_object_get_data(G_OBJECT(child), key);
    GtkStyleContext *context = gtk_widget_get_style_context(child);
    if (enabled) {
      GtkSettings *settings = gtk_widget_get_settings(child);
      if (!provider) {
        provider = gtk_css_provider_new();
        g_object_set_data_full(G_OBJECT(child), key, provider, g_object_unref);
        gtk_style_context_add_provider(context, GTK_STYLE_PROVIDER(provider),
                                       GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
        g_signal_connect_object(settings, "notify::gtk-theme-name",
                                G_CALLBACK(placeholder_theme), provider, 0);
      }
      g_object_set_data(G_OBJECT(provider), "eidos-rgba", GUINT_TO_POINTER(rgba));
      placeholder_theme(settings, NULL, provider);
    } else if (provider) {
      gtk_style_context_remove_provider(context, GTK_STYLE_PROVIDER(provider));
      g_object_set_data(G_OBJECT(child), key, NULL);
    }
    break;
  }
  if (!enabled) sync_placeholder(n);
}
static void font_attributes(GtkWidget *widget, PangoAttrList *attributes) {
  if (GTK_IS_LABEL(widget))
    gtk_label_set_attributes(GTK_LABEL(widget), attributes);
  else if (GTK_IS_ENTRY(widget))
    gtk_entry_set_attributes(GTK_ENTRY(widget), attributes);
  else if (GTK_IS_TEXT(widget))
    gtk_text_set_attributes(GTK_TEXT(widget), attributes);
  else
    for (GtkWidget *child = gtk_widget_get_first_child(widget); child;
         child = gtk_widget_get_next_sibling(child))
      font_attributes(child, attributes);
}
static void plain_input(GtkWidget *entry, uint32_t insets) {
  gtk_entry_set_has_frame(GTK_ENTRY(entry), FALSE);
  // Install below explicit appearance so later style changes keep the insets.
  GtkCssProvider *provider = gtk_css_provider_new();
  char *css = g_strdup_printf(
      "entry {background:none; border:none; outline:none; box-shadow:none;"
      " min-height:0; padding:%upx %upx;}", insets >> 16, insets & 0xffffu);
  gtk_css_provider_load_from_data(provider, css, -1);
  gtk_style_context_add_provider(gtk_widget_get_style_context(entry),
                                 GTK_STYLE_PROVIDER(provider),
                                 GTK_STYLE_PROVIDER_PRIORITY_APPLICATION - 1);
  g_free(css);
  g_object_unref(provider);
}
static void appearance(Node *n, const EidosAppearance *a) {
  if (!n->css) {
    n->css = gtk_css_provider_new();
    gtk_style_context_add_provider(gtk_widget_get_style_context(n->widget),
                                   GTK_STYLE_PROVIDER(n->css),
                                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  }
  // Keep the scroll background off GTK's overshoot and undershoot nodes.
  GString *css = g_string_new(GTK_IS_SCROLLED_WINDOW(n->widget) ? "scrolledwindow{" : "*{");
  if (n->kind == EIDOS_UI_BADGE) {
    g_string_append(css, "padding:2px 7px;font-size:smaller;font-weight:600;");
    if (!(a->mask & 32)) g_string_append(css, "border-radius:999px;");
    if (!(a->mask & 1)) g_string_append(css, "background-color:alpha(currentColor,0.12);");
  }
  if (a->mask & 1) {
    g_string_append(css, "background-image:none;");
    append_color(css, "background-color", a->background_rgba);
  }
  if (a->mask & 2)
    append_color(css, "color", a->foreground_rgba);
  if (n->kind == EIDOS_UI_INPUT) {
    n->secondary_placeholder = (a->mask & (1u << 25)) != 0;
    sync_placeholder(n);
  }
  gboolean inset_free = n->kind == EIDOS_UI_TEXT && (a->mask & (1u << 26));
  if (n->kind == EIDOS_UI_TEXT) {
    GtkLabel *label = GTK_LABEL(n->widget);
    gboolean ellipsis = !!(a->mask & (1u << 24));
    if (inset_free)
      g_string_append(css, "padding:0;");
    gtk_label_set_wrap(label, !(ellipsis || inset_free));
    gtk_label_set_single_line_mode(label, ellipsis || inset_free);
    PangoEllipsizeMode mode =
        (a->mask & (1u << 31)) ? PANGO_ELLIPSIZE_MIDDLE : PANGO_ELLIPSIZE_END;
    gtk_label_set_ellipsize(label, ellipsis ? mode : PANGO_ELLIPSIZE_NONE);
    if ((a->mask & (1u << 20)) && !(a->mask & 2))
      gtk_widget_add_css_class(n->widget, "error");
    else
      gtk_widget_remove_css_class(n->widget, "error");
    if ((a->mask & (1u << 22)) && !(a->mask & (2 | (1u << 20))))
      gtk_widget_add_css_class(n->widget, "dim-label");
    else
      gtk_widget_remove_css_class(n->widget, "dim-label");
  }
  if (a->mask & 4)
    append_color(css, "border-color", a->border_rgba);
  else if ((a->mask & 16) && (n->kind == EIDOS_UI_COLUMN ||
           n->kind == EIDOS_UI_ROW || n->kind == EIDOS_UI_STACK))
    g_string_append(css, (a->mask & (1u << 23))
        ? "border-color:@theme_selected_bg_color;" : "border-color:transparent;");
  if (a->mask & 8)
    append_number(css, "font-size", a->font_size, "px");
  char *family = a->mask & 1024
                     ? g_strndup((const char *)a->font_family.data, a->font_family.len)
                     : NULL;
  if (family) {
    g_string_append(css, "font-family:'");
    for (const char *p = family; *p; p = g_utf8_next_char(p))
      g_string_append_printf(css, "\\%x ", g_utf8_get_char(p));
    g_string_append(css, "';");
  }
  if (a->mask & 2048)
    g_string_append_printf(css, "font-weight:%u;", CLAMP((a->font_weight + 50) / 100, 1u, 9u) * 100);
  if (a->mask & 4096)
    g_string_append(css, a->font_italic ? "font-style:italic;" : "font-style:normal;");
  if (a->mask & 16) {
    g_string_append(css, "border-style:solid;");
    append_number(css, "border-width", a->border_width, "px");
  }
  if (a->mask & 32)
    append_number(css, "border-radius", a->corner_radius, "px");
  if (n->kind == EIDOS_UI_BUTTON || n->kind == EIDOS_UI_CONTENT_BUTTON) {
    const char *roles[] = {"suggested-action", "flat", "destructive-action"};
    for (unsigned i = 0; i < G_N_ELEMENTS(roles); i++) {
      if (a->mask & (1u << (15 + i)))
        gtk_widget_add_css_class(n->widget, roles[i]);
      else
        gtk_widget_remove_css_class(n->widget, roles[i]);
    }
    gboolean leading = n->kind == EIDOS_UI_BUTTON && (a->mask & 16384);
    gboolean trailing = n->kind == EIDOS_UI_BUTTON && (a->mask & (1u << 19));
    GtkWidget *label = gtk_button_get_child(GTK_BUTTON(n->widget));
    gtk_widget_set_halign(label, trailing ? GTK_ALIGN_END :
                                 leading ? GTK_ALIGN_START : n->button_alignment);
    if (leading || trailing)
      g_string_append(css, "padding-left:12px;padding-right:12px;");
    if (!(a->mask & 1))
      g_string_append(css, "}button.list-item:selected{background-color:alpha(@theme_selected_bg_color,0.22);");
    if (a->mask & 8192) {
      g_string_append(css, "}button:hover:not(:disabled):not(:active){background-image:none;");
      append_color(css, "background-color", a->hover_background_rgba);
    }
  }
  g_string_append(css, "}");
  gtk_css_provider_load_from_data(n->css, css->str, css->len);
  g_string_free(css, TRUE);
  if ((n->kind >= EIDOS_UI_TEXT && n->kind <= EIDOS_UI_TOGGLE) ||
      n->kind == EIDOS_UI_SEARCH_FIELD || n->kind == EIDOS_UI_NUMBER_FIELD ||
      n->kind == EIDOS_UI_BADGE || n->kind == EIDOS_UI_SECURE_INPUT) {
    PangoAttrList *attributes = NULL;
    gboolean tabular = n->kind == EIDOS_UI_TEXT && (a->mask & (1u << 21));
    if (tabular || (a->mask & (8 | 1024 | 2048 | 4096)))
      attributes = pango_attr_list_new();
    if (tabular)
      pango_attr_list_insert(attributes, pango_attr_font_features_new("tnum=1"));
    if (family)
      pango_attr_list_insert(attributes, pango_attr_family_new(family));
    if (a->mask & 2048)
      pango_attr_list_insert(attributes, pango_attr_weight_new((PangoWeight)a->font_weight));
    if (a->mask & 4096)
      pango_attr_list_insert(attributes, pango_attr_style_new(
          a->font_italic ? PANGO_STYLE_ITALIC : PANGO_STYLE_NORMAL));
    if (a->mask & 8) {
      pango_attr_list_insert(
          attributes, pango_attr_size_new_absolute((int)MIN(
                          (double)a->font_size * PANGO_SCALE, G_MAXINT)));
    }
    font_attributes(n->widget, attributes);
    if (attributes)
      pango_attr_list_unref(attributes);
  }
  g_free(family);
  gtk_widget_set_opacity(n->widget, a->mask & 64 ? a->opacity : 1);
  n->disabled = (a->mask & 128) && !a->enabled;
  gtk_widget_set_sensitive(n->widget, !n->disabled && !n->blocked);
  gtk_widget_set_overflow(n->widget,
                          (a->mask & 32) || inset_free ? GTK_OVERFLOW_HIDDEN : n->overflow);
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
  g_free(n->spoken_label);
  g_clear_object(&n->css);
  g_free(n);
}
// GtkSettings is shared by windows on a display. The last managed window
// to request an override owns it until it closes or returns to system mode.
static void set_color_scheme(EidosHost *h, guint scheme) {
  if (!h->managed || h->color_scheme == scheme)
    return;
  GtkSettings *settings = gtk_widget_get_settings(h->root);
  const char *key = "eidos-color-scheme-owners";
  GList *owners = g_object_get_data(G_OBJECT(settings), key);
  owners = g_list_remove(owners, h);
  h->color_scheme = scheme;
  if (scheme)
    owners = g_list_prepend(owners, h);
  g_object_set_data(G_OBJECT(settings), key, owners);
  // gtk-interface-color-scheme reports the desktop preference. GTK chooses
  // the controls' stylesheet from the theme name and its dark variant.
  const char *property = "gtk-application-prefer-dark-theme";
  if (!owners) {
    gtk_settings_reset_property(settings, property);
    if (g_object_get_data(G_OBJECT(settings), "eidos-base-theme")) {
      g_object_set_data(G_OBJECT(settings), "eidos-base-theme", NULL);
      gtk_settings_reset_property(settings, "gtk-theme-name");
    }
    return;
  }
  gboolean dark = ((EidosHost *)owners->data)->color_scheme == 2;
  // Some desktops pin a variant such as Yaru-dark as the theme itself.
  char *name = NULL;
  g_object_get(settings, "gtk-theme-name", &name, NULL);
  if (name && (g_str_has_suffix(name, "-dark") ||
               g_str_has_suffix(name, "-light"))) {
    *strrchr(name, '-') = '\0';
    g_object_set_data(G_OBJECT(settings), "eidos-base-theme", GINT_TO_POINTER(1));
    g_object_set(settings, "gtk-theme-name", name, NULL);
  }
  g_free(name);
  g_object_set(settings, property, dark, NULL);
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
    guint scheme = h->color_scheme;
    for (size_t i = 0; i < batch.len; i++) {
      const EidosCommand *c = &batch.data[i];
      if (c->op == EIDOS_SET_COLOR_SCHEME) {
        scheme = c->kind;
        continue;
      }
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
        if (h->modal && GTK_IS_WINDOW(h->modal->surface->container))
          overlay_inline(h->modal);
        if (!h->shortcuts) h->shortcuts = shortcuts_create(h);
        shortcuts_command(h->shortcuts, c); continue;
      }
      if (c->op == EIDOS_CANCEL_PENDING_FOCUS) {
        if (h->focus && h->focus->request == c->id)
          h->focus->request = 0;
        continue;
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
        if (h->modal && c->parent == 0) overlay_block(lookup(h, c->id));
        continue;
      }
      if (c->op == EIDOS_REMOVE) {
        remove_node(h, c->id);
        continue;
      }
      Node *n = lookup(h, c->id);
      if (c->op == EIDOS_OBSERVE_HOVER) {
        if (!n->hover) {
          GtkEventController *controller = gtk_event_controller_motion_new();
          n->hover = GTK_EVENT_CONTROLLER_MOTION(controller);
          gtk_event_controller_set_propagation_phase(controller, GTK_PHASE_CAPTURE);
          g_signal_connect(controller, "notify::contains-pointer", G_CALLBACK(hover_changed), n);
          gtk_widget_add_controller(n->widget, controller);
        }
        continue;
      }
      if (c->op == EIDOS_SCROLL_INTO_VIEW) {
        Node *scroll = lookup(h, c->index);
        if (scroll->kind == EIDOS_UI_SCROLL)
          scroll->reveal_target = n->id;
        continue;
      }
      if (c->op == EIDOS_OBSERVE_COMPOSITION) {
        if (!n->composition_delegate) {
          GtkEditable *delegate = GTK_EDITABLE(n->widget);
          while (delegate && !GTK_IS_TEXT(delegate))
            delegate = gtk_editable_get_delegate(delegate);
          if (delegate) {
            n->composition_delegate = g_object_ref(delegate);
            g_signal_connect(delegate, "preedit-changed", G_CALLBACK(input_preedit), n);
          }
        }
        continue;
      }
      if (c->op == EIDOS_INPUT_PLACEHOLDER) {
        g_object_set_data_full(G_OBJECT(n->widget), "eidos-explicit-placeholder",
                               c->text.len ? text(c->text) : g_strdup(""), g_free);
        sync_placeholder(n);
        continue;
      }
      if (c->op == EIDOS_SET_PLACEHOLDER_COLOR) {
        placeholder_color(n, c->checked, c->index);
        continue;
      }
      if (c->op == EIDOS_DECORATIVE_TEXT) {
        gtk_widget_set_focusable(n->widget, FALSE);
        gtk_widget_set_can_target(n->widget, FALSE);
        g_signal_connect_after(n->widget, "map", G_CALLBACK(hide_decoration), NULL);
        hide_decoration_idle(n->widget);
        continue;
      }
      if (c->op == EIDOS_PLAIN_INPUT) {
        plain_input(n->widget, c->index);
        continue;
      }
      if (c->op == EIDOS_SET_TEXT_LABEL) {
        g_free(n->spoken_label);
        n->spoken_label = c->text.len ? text(c->text) : NULL;
        const char *name = n->spoken_label;
        if (!name && GTK_IS_LABEL(n->widget))
          name = gtk_label_get_text(GTK_LABEL(n->widget));
        if (name)
          gtk_accessible_update_property(GTK_ACCESSIBLE(n->widget),
                                         GTK_ACCESSIBLE_PROPERTY_LABEL, name, -1);
        else
          gtk_accessible_reset_property(GTK_ACCESSIBLE(n->widget), GTK_ACCESSIBLE_PROPERTY_LABEL);
        continue;
      }
      if (c->op == EIDOS_SET_AUTOMATION_ID) {
        char *identifier = text(c->text);
        gtk_widget_set_name(n->widget, identifier);
        g_free(identifier);
        continue;
      }
      if (c->op == EIDOS_PRESENT_OVERLAY) { overlay_present(n, c); continue; }
      if (c->op == EIDOS_BIND_CONTEXT_MENU) { overlay_bind(n); continue; }
      if (c->op == EIDOS_SET_VISIBLE) {
        if (!c->checked) focus_hidden(h->focus, n->widget);
        gtk_widget_set_visible(n->widget, c->checked);
        continue;
      }
      if (c->op == EIDOS_NAVIGATION_BACK) {
        n->navigation_back = TRUE;
        continue;
      }
      if (c->op == EIDOS_SET_ACTION_STATE) {
        if (c->index == 2) {
          if (n->disclosure)
            gtk_image_set_from_icon_name(GTK_IMAGE(n->disclosure),
                                         c->checked ? "pan-down-symbolic" : "pan-end-symbolic");
          gtk_accessible_update_state(GTK_ACCESSIBLE(n->widget),
                                      GTK_ACCESSIBLE_STATE_EXPANDED, !!c->checked, -1);
        } else if (GTK_IS_TOGGLE_BUTTON(n->widget))
          gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(n->widget), c->checked);
        else if (GTK_IS_LINK_BUTTON(n->widget))
          gtk_link_button_set_visited(GTK_LINK_BUTTON(n->widget), c->checked);
        else if (c->index == 0)
          gtk_accessible_update_state(GTK_ACCESSIBLE(n->widget), GTK_ACCESSIBLE_STATE_PRESSED,
                                      c->checked ? GTK_ACCESSIBLE_TRISTATE_TRUE : GTK_ACCESSIBLE_TRISTATE_FALSE, -1);
        else
          gtk_accessible_update_property(GTK_ACCESSIBLE(n->widget), GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,
                                         c->checked ? "Visited link" : "Link", -1);
        continue;
      }
      if (c->op == EIDOS_SET_MARK) {
        gtk_check_button_set_inconsistent(GTK_CHECK_BUTTON(n->widget), c->index == 2);
        gtk_check_button_set_active(GTK_CHECK_BUTTON(n->widget), c->index == 1);
        continue;
      }
      if (c->op == EIDOS_BIND_NAVIGATION_KEYS) {
        if (h->modal && GTK_IS_WINDOW(h->modal->surface->container))
          overlay_inline(h->modal);
        if (!h->shortcuts) h->shortcuts = shortcuts_create(h);
        n->navigation_keys = c->index;
        continue;
      }
      if (c->op == EIDOS_SET_ITEM_INFO) {
        char *name = text(c->label);
        GtkAccessible *item = GTK_ACCESSIBLE(n->widget);
        gtk_accessible_update_property(item, GTK_ACCESSIBLE_PROPERTY_LABEL, name, -1);
        g_free(name);
        if (c->index == 2)
          gtk_accessible_update_state(item, GTK_ACCESSIBLE_STATE_EXPANDED, !!c->checked, -1);
        else
          gtk_accessible_reset_state(item, GTK_ACCESSIBLE_STATE_EXPANDED);
        continue;
      }
      if (c->op == EIDOS_SET_LIST_ITEM) {
        gtk_widget_add_css_class(n->widget, "flat");
        gtk_widget_add_css_class(n->widget, "list-item");
        if (c->checked)
          gtk_widget_set_state_flags(n->widget, GTK_STATE_FLAG_SELECTED, FALSE);
        else
          gtk_widget_unset_state_flags(n->widget, GTK_STATE_FLAG_SELECTED);
        gtk_accessible_update_state(GTK_ACCESSIBLE(n->widget), GTK_ACCESSIBLE_STATE_SELECTED, !!c->checked, -1);
        continue;
      }
      if (c->op == EIDOS_CENTER_TEXT) {
        gtk_label_set_xalign(GTK_LABEL(n->widget), 0.5f);
        gtk_label_set_justify(GTK_LABEL(n->widget), GTK_JUSTIFY_CENTER);
        continue;
      }
      if (c->op == EIDOS_SET_HEADING) {
        GtkAccessible *target = GTK_ACCESSIBLE(n->widget);
        if (!gtk_widget_get_realized(n->widget) &&
            gtk_accessible_get_accessible_role(target) != GTK_ACCESSIBLE_ROLE_HEADING)
          g_object_set(n->widget, "accessible-role", GTK_ACCESSIBLE_ROLE_HEADING, NULL);
        gtk_accessible_update_property(target, GTK_ACCESSIBLE_PROPERTY_LEVEL, (int)c->index, -1);
        continue;
      }
      if (c->op == EIDOS_SET_BUTTON_HINT || c->op == EIDOS_SET_ACCESSIBLE_DETAILS) {
        GtkAccessible *target = GTK_ACCESSIBLE(n->widget);
        EidosBytes description = c->op == EIDOS_SET_ACCESSIBLE_DETAILS && c->label.len
                                     ? c->label : c->text;
        if (description.len) {
          char *detail = text(description);
          gtk_accessible_update_property(target, GTK_ACCESSIBLE_PROPERTY_DESCRIPTION, detail, -1);
          g_free(detail);
        } else {
          gtk_accessible_reset_property(target, GTK_ACCESSIBLE_PROPERTY_DESCRIPTION);
        }
        continue;
      }
      if (c->op == EIDOS_SET_TOOLTIP) {
        char *tip = text(c->text);
        gtk_widget_set_tooltip_text(n->widget, c->text.len ? tip : NULL);
        g_free(tip);
        continue;
      }
      if (c->op == EIDOS_SET_FIELD_INFO) {
        char *label = text(c->label), *help = text(c->text);
        gtk_accessible_update_property(GTK_ACCESSIBLE(n->widget),
            GTK_ACCESSIBLE_PROPERTY_LABEL, label, GTK_ACCESSIBLE_PROPERTY_DESCRIPTION, help ? help : "",
            GTK_ACCESSIBLE_PROPERTY_REQUIRED, c->index != 0, -1);
        gtk_accessible_update_state(GTK_ACCESSIBLE(n->widget), GTK_ACCESSIBLE_STATE_INVALID,
            c->checked ? GTK_ACCESSIBLE_INVALID_TRUE : GTK_ACCESSIBLE_INVALID_FALSE, -1);
        if (c->checked) gtk_widget_add_css_class(n->widget, "error");
        else gtk_widget_remove_css_class(n->widget, "error");
        g_free(label);
        g_free(help);
        continue;
      }
      if (c->op == EIDOS_ENABLE_MIDDLE_CLICK) {
        if (!n->middle_click &&
            (n->kind == EIDOS_UI_BUTTON || n->kind == EIDOS_UI_CONTENT_BUTTON)) {
          n->middle_click = TRUE;
          GtkGesture *click = gtk_gesture_click_new();
          gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_MIDDLE);
          gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(click),
                                                     GTK_PHASE_CAPTURE);
          g_signal_connect(click, "released", G_CALLBACK(middle_released), n);
          gtk_widget_add_controller(n->widget, GTK_EVENT_CONTROLLER(click));
        }
        continue;
      }
      if (c->op == EIDOS_OBSERVE_BUTTON) {
        if (!n->observes_button) {
          n->observes_button = TRUE;
          n->button_state = UINT8_MAX;
          g_signal_connect(n->widget, "state-flags-changed",
                           G_CALLBACK(button_flags_changed), n);
          schedule(h);
        }
        continue;
      }
      if (c->op == EIDOS_ENABLE_SUBMIT) {
        g_signal_handlers_disconnect_by_func(n->widget, G_CALLBACK(submitted), n);
        g_signal_connect(n->widget, "activate", G_CALLBACK(submitted), n);
        continue;
      }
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
      if (c->op == EIDOS_SET_BOOL) {
        if (n->kind == EIDOS_UI_SWITCH)
          gtk_switch_set_active(GTK_SWITCH(n->widget), c->checked);
        else
          gtk_check_button_set_active(GTK_CHECK_BUTTON(n->widget), c->checked);
      } else if (c->op == EIDOS_SET_TEXT) {
        char *value = text(c->text);
        switch (n->kind) {
        case EIDOS_UI_BADGE:
        case EIDOS_UI_TEXT:
          // Resetting a selectable label's text can clear its native selection.
          if (!gtk_label_get_selectable(GTK_LABEL(n->widget)) ||
              !g_str_equal(gtk_label_get_text(GTK_LABEL(n->widget)), value))
            gtk_label_set_text(GTK_LABEL(n->widget), value);
          if (n->spoken_label)
            gtk_accessible_update_property(GTK_ACCESSIBLE(n->widget),
                                           GTK_ACCESSIBLE_PROPERTY_LABEL, n->spoken_label, -1);
          break;
        case EIDOS_UI_BUTTON:
          if (n->caption) {
            gtk_label_set_text(GTK_LABEL(n->caption), value);
            gtk_widget_set_visible(n->caption, *value != 0);
          } else
            gtk_button_set_label(GTK_BUTTON(n->widget), value);
          break;
        case EIDOS_UI_OTP_DISPLAY:
          otp_display_update(n->widget, value);
          break;
        case EIDOS_UI_SEARCH_FIELD:
        case EIDOS_UI_NUMBER_FIELD:
        case EIDOS_UI_INPUT:
        case EIDOS_UI_SECURE_INPUT:
        case EIDOS_UI_OTP_INPUT:
          if (n->composition_delegate && focus_composing(GTK_WIDGET(n->composition_delegate)))
            break;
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
    // Changing GtkSettings can synchronously invalidate Rust measurements.
    // Finish reading the borrowed command batch first.
    set_color_scheme(h, scheme);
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
    if (n->hover) {
      gboolean hovered = gtk_widget_get_mapped(n->widget) &&
                         gtk_widget_is_sensitive(n->widget) &&
                         gtk_event_controller_motion_contains_pointer(n->hover);
      if (hovered != n->hovered) {
        n->hovered = hovered;
        check(h, eidos_ui_event(h->app, n->id, EIDOS_HOVER, (EidosBytes){0}, hovered));
      }
    }
    if (n->observes_button) {
      GtkStateFlags flags = gtk_widget_get_state_flags(n->widget);
      uint8_t state = flags & GTK_STATE_FLAG_INSENSITIVE ? 4 :
                      ((flags & GTK_STATE_FLAG_PRELIGHT ? 1 : 0) |
                       (flags & GTK_STATE_FLAG_ACTIVE ? 2 : 0));
      if (state != n->button_state) {
        n->button_state = state;
        check(h, eidos_ui_event(h->app, n->id, EIDOS_BUTTON_STATE,
                                (EidosBytes){0}, state));
      }
    }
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
#ifdef EIDOS_STORY_WATCH
static gint descending_ids(gconstpointer a, gconstpointer b);
static void story_scroll(EidosHost *host, double offsets[2], gboolean restore) {
  GList *ids = g_list_sort(g_hash_table_get_keys(host->nodes), descending_ids);
  unsigned index = 0;
  for (GList *item = g_list_last(ids); item && index < 2; item = item->prev) {
    Node *node = g_hash_table_lookup(host->nodes, item->data);
    if (node->kind != EIDOS_UI_SCROLL)
      continue;
    GtkAdjustment *adjustment =
        gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(node->widget));
    if (restore)
      gtk_adjustment_set_value(adjustment, offsets[index]); // GTK clamps to page bounds.
    else
      offsets[index] = gtk_adjustment_get_value(adjustment);
    ++index;
  }
  g_list_free(ids);
}
#endif
static void root_allocate(GtkWidget *widget, int width, int height,
                          int baseline) {
  (void)width;
  (void)height;
  (void)baseline;
  EidosRoot *r = (EidosRoot *)widget;
  if (r->host)
    layout(r->host);
#ifdef EIDOS_STORY_WATCH
  if (r->host && r->host->restore_story && width > 0 && height > 0) {
    r->host->restore_story = FALSE;
    story_scroll(r->host, r->host->story_offsets, TRUE);
  }
#endif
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
static gboolean navigation_key(GtkEventControllerKey *controller, guint keyval, guint code,
                               GdkModifierType state, gpointer data) {
  (void)controller; (void)code;
  EidosHost *h = ((EidosRoot *)data)->host;
  if (h && h->modal && (keyval == GDK_KEY_Escape ||
      (keyval == GDK_KEY_Left && (state & GDK_ALT_MASK)))) {
    overlay_emit(h->modal, EIDOS_DISMISS_OVERLAY);
    return TRUE;
  }
  if (!h || keyval != GDK_KEY_Left ||
      (state & gtk_accelerator_get_default_mod_mask()) != GDK_ALT_MASK) return FALSE;
  GHashTableIter it;
  gpointer item;
  GtkWidget *target = NULL;
  int deepest = -1;
  g_hash_table_iter_init(&it, h->nodes);
  while (g_hash_table_iter_next(&it, NULL, &item)) {
    Node *n = item;
    if (!n->navigation_back || !gtk_widget_get_mapped(n->widget) ||
        !gtk_widget_is_sensitive(n->widget)) continue;
    int depth = 0;
    for (GtkWidget *v = n->widget; v; v = gtk_widget_get_parent(v)) ++depth;
    if (depth > deepest) { deepest = depth; target = n->widget; }
  }
  if (!target) return FALSE;
  g_signal_emit_by_name(target, "clicked");
  return TRUE;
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
  g_signal_handlers_disconnect_by_func(gtk_widget_get_settings(h->root),
                                       metrics_changed, h->root);
  set_color_scheme(h, 0);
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
EidosHorizontalOverflow eidos_host_horizontal_overflow(EidosHost *h) {
  g_assert(h->owner == g_thread_self());
  EidosHorizontalOverflow overflow;
  if (h->closed || h->applying || h->settling ||
      !eidos_ui_horizontal_overflow(h->app, &overflow))
    return (EidosHorizontalOverflow){-1, -1};
  return overflow;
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
  GtkEventController *navigation = gtk_event_controller_key_new();
  g_signal_connect(navigation, "key-pressed", G_CALLBACK(navigation_key), h->root);
  gtk_widget_add_controller(h->root, navigation);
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
#ifdef EIDOS_STORY_WATCH
static gboolean story_poll(gpointer context) {
  GList *windows = gtk_application_get_windows(GTK_APPLICATION(context));
  if (!windows || windows->next || window_source || g_main_depth() > 1)
    return G_SOURCE_CONTINUE;
  GtkWindow *window = windows->data;
  EidosHost *old = g_object_get_data(G_OBJECT(window), "eidos");
  if (!old || old->closed || old->applying || old->settling || old->pumping ||
      eidos_ui_window_token(old->app))
    return G_SOURCE_CONTINUE;
  EidosUi *app = eidos_story_poll();
  if (!app)
    return G_SOURCE_CONTINUE;

  EidosNativeRegistry *registry = eidos_native_registry_create();
  eidos_register_application_extensions(registry);
  EidosHost *host = host_create_internal(app, registry, TRUE);
  story_scroll(old, host->story_offsets, FALSE);
  host->restore_story = TRUE;
  // Release the managed host while its root is attached so it disconnects
  // window handlers, but relinquish ownership of the window first.
  g_object_steal_data(G_OBJECT(window), "eidos");
  eidos_host_destroy(old);
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_widget_set_vexpand(host->root, TRUE);
  gtk_box_append(GTK_BOX(box), host->root);
  gtk_window_set_child(window, box);
  g_signal_connect(window, "notify::is-active", G_CALLBACK(active_changed), host);
  g_object_set_data_full(G_OBJECT(window), "eidos", host, dispose);
  eidos_host_lifecycle(host, EIDOS_LAUNCH);
  if (gtk_window_is_active(window))
    eidos_host_lifecycle(host, EIDOS_ACTIVATE);
  return G_SOURCE_CONTINUE;
}
#endif
static void prefer_parallels_renderer(void) {
  const char *display = g_getenv("WAYLAND_DISPLAY");
  const char *backend = g_getenv("GDK_BACKEND");
  if (g_getenv("GSK_RENDERER") || !display || !*display ||
      (backend && !g_str_equal(backend, "wayland") &&
       !g_str_has_prefix(backend, "wayland,")))
    return;

  // On Parallels ARM, virgl can stall presentation of transient Wayland surfaces.
  char *product;
  if (g_file_get_contents("/sys/class/dmi/id/product_name", &product, NULL, NULL)) {
    if (g_str_equal(g_strstrip(product), "Parallels ARM Virtual Machine"))
      g_setenv("GSK_RENDERER", "cairo", FALSE);
    g_free(product);
  }
}

int main(int argc, char **argv) {
  prefer_parallels_renderer();
  gtk_init();
  EidosUi *application = eidos_app_create();
  if (!application)
    return 1;
  char *identifier = text(eidos_ui_identifier(application));
  GtkApplication *app = gtk_application_new(identifier, (GApplicationFlags)0);
  g_free(identifier);
  application_manager=app;
  g_signal_connect(app,"activate",G_CALLBACK(activate),&application);
#ifdef EIDOS_STORY_WATCH
  guint watch = g_timeout_add(200, story_poll, app);
#endif
  int result=g_application_run(G_APPLICATION(app),argc,argv);
#ifdef EIDOS_STORY_WATCH
  g_source_remove(watch);
#endif
  if(application) eidos_ui_destroy(application);
  eidos_windows_shutdown();
  application_manager=NULL;
  g_object_unref(app);
  return result;
}

#endif
