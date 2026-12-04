#include "host.h"
#include <stdlib.h>
typedef struct EidosHost EidosHost;
typedef struct {
  GtkWidget *widget;
  uint32_t id, kind;
  int32_t parent;
  EidosFrame frame;
  EidosHost *host;
  GtkCssProvider *css;
  GtkOverflow overflow;
} Node;
struct EidosHost {
  EidosUi *app;
  GtkWidget *root;
  GHashTable *nodes;
  Node *tree;
  int applying;
};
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
  GtkWidget *widget = lookup(h, id)->widget;
  int min, minw, minh, w, v, rw, rh;
  gtk_widget_get_size_request(widget, &rw, &rh);
  gtk_widget_set_size_request(widget, -1, -1);
  gtk_widget_measure(widget, GTK_ORIENTATION_HORIZONTAL, -1, &minw, &w, NULL,
                     NULL);
  gtk_widget_measure(widget, GTK_ORIENTATION_VERTICAL, -1, &minh, &v, NULL,
                     NULL);
  gtk_widget_measure(widget, GTK_ORIENTATION_HORIZONTAL,
                     height < 0 ? -1 : MAX((int)height, minh), &min, &w, NULL,
                     NULL);
  gtk_widget_measure(widget, GTK_ORIENTATION_VERTICAL,
                     width < 0 ? -1 : MAX((int)width, minw), &min, &v, NULL,
                     NULL);
  gtk_widget_set_size_request(widget, rw, rh);
  return (EidosUiSize){w, v};
}
static void layout(EidosHost *h) {
  int width = gtk_widget_get_width(h->root),
      height = gtk_widget_get_height(h->root);
  if (width <= 0 || height <= 0)
    return;
  EidosFrames frames = {0};
  check(h, eidos_ui_layout(h->app, width, height, measure, h, &frames));
  for (size_t i = 0; i < frames.len; i++)
    lookup(h, frames.data[i].id)->frame = frames.data[i];
  for (size_t i = 0; i < frames.len; i++) {
    const EidosFrame *r = &frames.data[i];
    Node *n = lookup(h, r->id);
    if (n->parent >= 0) {
      Node *p = lookup(h, n->parent);
      if (p->kind != EIDOS_UI_SCROLL)
        gtk_fixed_move(GTK_FIXED(p->widget), n->widget, r->x - p->frame.x,
                       r->y - p->frame.y);
    }
    gtk_widget_set_size_request(n->widget, (int)r->width, (int)r->height);
  }
  if (h->tree)
    gtk_widget_allocate(h->tree->widget, (int)h->tree->frame.width,
                        (int)h->tree->frame.height, -1, NULL);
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
static void create(EidosHost *h, const EidosCommand *c) {
  g_assert(!g_hash_table_contains(h->nodes, GUINT_TO_POINTER(c->id)));
  Node *n = g_new0(Node, 1);
  n->id = c->id;
  n->kind = c->kind;
  n->parent = c->parent;
  n->host = h;
  char *value = text(c->text), *label = text(c->label);
  switch (c->kind) {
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
  case EIDOS_UI_SCROLL:
    n->widget = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(n->widget),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    break;
  default:
    n->widget = gtk_fixed_new();
  }
  n->overflow = gtk_widget_get_overflow(n->widget);
  g_free(value);
  g_free(label);
  char *name = g_strdup_printf("eidos-%u", c->id);
  gtk_widget_set_name(n->widget, name);
  g_free(name);
  g_hash_table_insert(h->nodes, GUINT_TO_POINTER(c->id), n);
  if (c->parent < 0) {
    h->tree = n;
    gtk_widget_set_parent(n->widget, h->root);
  } else {
    Node *parent = lookup(h, c->parent);
    if (parent->kind == EIDOS_UI_SCROLL)
      gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(parent->widget),
                                    n->widget);
    else
      gtk_fixed_put(GTK_FIXED(parent->widget), n->widget, 0, 0);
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
  g_signal_handlers_disconnect_by_data(n->widget, n);
  if (n->parent < 0) {
    gtk_widget_unparent(n->widget);
    h->tree = NULL;
  } else {
    Node *p = lookup(h, n->parent);
    if (p->kind == EIDOS_UI_SCROLL)
      gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(p->widget), NULL);
    else
      gtk_fixed_remove(GTK_FIXED(p->widget), n->widget);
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
      pango_attr_list_insert(attributes, pango_attr_size_new_absolute(
          (int)MIN((double)a->font_size * PANGO_SCALE, G_MAXINT)));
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
  g_clear_object(&n->css);
  g_free(n);
}
static void flush(EidosHost *h) {
  h->applying = 1;
  EidosCommands batch = {0};
  check(h, eidos_ui_updates(h->app, &batch));
  for (size_t i = 0; i < batch.len; i++) {
    const EidosCommand *c = &batch.data[i];
    if (c->op == EIDOS_CREATE) {
      create(h, c);
      continue;
    }
    if (c->op == EIDOS_REMOVE) {
      remove_node(h, c->id);
      continue;
    }
    Node *n = lookup(h, c->id);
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
        if (!g_str_equal(gtk_editable_get_text(GTK_EDITABLE(n->widget)), value))
          gtk_editable_set_text(GTK_EDITABLE(n->widget), value);
        break;
      case EIDOS_UI_TOGGLE:
        gtk_check_button_set_label(GTK_CHECK_BUTTON(n->widget), value);
        break;
      }
      g_free(value);
    }
  }
  h->applying = 0;
  layout(h);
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
  (void)widget;
  (void)orientation;
  (void)size;
  *min = *natural = 0;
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
  layout(root->host);
}
static void dispose(gpointer context) {
  EidosHost *h = context;
  eidos_ui_destroy(h->app);
  g_hash_table_destroy(h->nodes);
  g_free(h);
}
static void activate(GtkApplication *application, gpointer context) {
  GtkWindow *existing = gtk_application_get_active_window(application);
  if (existing) {
    gtk_window_present(existing);
    return;
  }
  EidosHost *h = context;
  h->root = g_object_new(eidos_root_get_type(), NULL);
  ((EidosRoot *)h->root)->host = h;
  g_signal_connect(h->root, "notify::scale-factor", G_CALLBACK(metrics_changed),
                   h->root);
  GtkSettings *settings = gtk_widget_get_settings(h->root);
  g_signal_connect_object(settings, "notify::gtk-font-name",
                          G_CALLBACK(metrics_changed), h->root, 0);
  g_signal_connect_object(settings, "notify::gtk-xft-dpi",
                          G_CALLBACK(metrics_changed), h->root, 0);
  flush(h);
  GtkWidget *window = gtk_application_window_new(application);
  char *title = text(eidos_ui_title(h->app));
  gtk_window_set_title(GTK_WINDOW(window), title);
  g_free(title);
  EidosUiSize size = eidos_ui_initial_size(h->app);
  gtk_window_set_default_size(GTK_WINDOW(window), size.width, size.height);
  gtk_window_set_child(GTK_WINDOW(window), h->root);
  g_object_set_data_full(G_OBJECT(window), "eidos", h, dispose);
  gtk_window_present(GTK_WINDOW(window));
}
int main(int argc, char **argv) {
  EidosHost *h = g_new0(EidosHost, 1);
  h->app = eidos_app_create();
  if (!h->app)
    return 1;
  h->nodes =
      g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, node_free);
  char *identifier = text(eidos_ui_identifier(h->app));
  GtkApplication *app =
      gtk_application_new(identifier, G_APPLICATION_DEFAULT_FLAGS);
  g_free(identifier);
  g_signal_connect(app, "activate", G_CALLBACK(activate), h);
  int result = g_application_run(G_APPLICATION(app), argc, argv);
  g_object_unref(app);
  return result;
}
