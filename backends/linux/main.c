#include "generated_app.h"
#include "host.h"
#include <stdlib.h>
typedef struct {
  GtkWidget *widget;
  uint32_t id, kind;
  int32_t parent, action;
  const char *binding, *state, *argument;
  struct EidosHost *host;
} Node;
struct EidosHost {
  EidosApp *app;
  GtkWidget *root;
  Node nodes[EIDOS_NODE_COUNT];
  int count, applying;
};
static void check(EidosHost *h, int ok) {
  if (!ok)
    g_error("Eidos: %s", eidos_last_error(h->app));
}
static Node *lookup(EidosHost *h, uint32_t id) {
  g_assert(id < (uint32_t)h->count && h->nodes[id].id == id);
  return &h->nodes[id];
}
static EidosSize measure(void *context, uint32_t id, float width,
                         float height) {
  EidosHost *h = context;
  GtkWidget *widget = lookup(h, id)->widget;
  int min, min_width, min_height, natural, vertical, requested_width, requested_height;
  gtk_widget_get_size_request(widget, &requested_width, &requested_height);
  // Measure intrinsic size without feeding the previous Taffy frame back into layout.
  gtk_widget_set_size_request(widget, -1, -1);
  gtk_widget_measure(widget, GTK_ORIENTATION_HORIZONTAL, -1,
                     &min_width, &natural, NULL, NULL);
  gtk_widget_measure(widget, GTK_ORIENTATION_VERTICAL, -1,
                     &min_height, &vertical, NULL, NULL);
  gtk_widget_measure(widget, GTK_ORIENTATION_HORIZONTAL,
                     height < 0 ? -1 : MAX((int)height, min_height),
                     &min, &natural, NULL, NULL);
  gtk_widget_measure(widget, GTK_ORIENTATION_VERTICAL,
                     width < 0 ? -1 : MAX((int)width, min_width),
                     &min, &vertical, NULL, NULL);
  gtk_widget_set_size_request(widget, requested_width, requested_height);
  return (EidosSize){natural, vertical};
}
static void layout(EidosHost *h) {
  int width = gtk_widget_get_width(h->root),
      height = gtk_widget_get_height(h->root);
  if (width <= 0 || height <= 0)
    return;
  check(h, eidos_layout(h->app, width, height, measure, h));
  for (int i = 0; i < h->count; i++) {
    Node *n = &h->nodes[i];
    EidosRect r;
    check(h, eidos_rect(h->app, n->id, &r));
    GtkWidget *parent = n->parent < 0 ? h->root : lookup(h, n->parent)->widget;
    if (n->parent >= 0)
      gtk_fixed_move(GTK_FIXED(parent), n->widget, r.x, r.y);
    gtk_widget_set_size_request(n->widget, (int)r.width, (int)r.height);
  }
}
static void flush(EidosHost *h) {
  h->applying = 1;
  uint32_t id;
  while (eidos_poll_dirty(h->app, &id)) {
    Node *n = lookup(h, id);
    const char *text = eidos_text(h->app, id);
    switch (n->kind) {
    case EIDOS_TEXT:
      gtk_label_set_text(GTK_LABEL(n->widget), text);
      break;
    case EIDOS_BUTTON:
      gtk_button_set_label(GTK_BUTTON(n->widget), text);
      break;
    case EIDOS_INPUT:
      if (!g_str_equal(gtk_editable_get_text(GTK_EDITABLE(n->widget)), text))
        gtk_editable_set_text(GTK_EDITABLE(n->widget), text);
      break;
    case EIDOS_TOGGLE:
      gtk_check_button_set_active(GTK_CHECK_BUTTON(n->widget),
                                  g_str_equal(text, "true"));
      break;
    }
  }
  h->applying = 0;
  layout(h);
}
static void changed(GtkWidget *widget, gpointer context) {
  Node *n = context;
  EidosHost *h = n->host;
  if (h->applying)
    return;
  if (*n->binding) {
    const char *value =
        n->kind == EIDOS_INPUT
            ? gtk_editable_get_text(GTK_EDITABLE(widget))
            : (gtk_check_button_get_active(GTK_CHECK_BUTTON(widget)) ? "true"
                                                                     : "false");
    check(h, eidos_set(h->app, n->binding, value));
  } else if (n->action >= 0)
    check(h, eidos_action(h->app, n->action, n->state, n->argument));
  flush(h);
}
void eidos_host_node(EidosHost *h, uint32_t id, int32_t parent, uint32_t kind,
                     const char *text, const char *binding, int32_t action,
                     const char *state, const char *argument) {
  g_assert(h->count < EIDOS_NODE_COUNT);
  Node *n = &h->nodes[h->count++];
  *n = (Node){.id = id,
              .parent = parent,
              .kind = kind,
              .binding = binding,
              .action = action,
              .state = state,
              .argument = argument,
              .host = h};
  switch (kind) {
  case EIDOS_TEXT:
    n->widget = gtk_label_new(text);
    gtk_label_set_wrap(GTK_LABEL(n->widget), TRUE);
    break;
  case EIDOS_BUTTON:
    n->widget = gtk_button_new_with_label(text);
    break;
  case EIDOS_INPUT:
    n->widget = gtk_entry_new();
    gtk_accessible_update_property(GTK_ACCESSIBLE(n->widget),
                                    GTK_ACCESSIBLE_PROPERTY_LABEL,
                                    *text ? text : binding, -1);
    break;
  case EIDOS_TOGGLE:
    n->widget = gtk_check_button_new_with_label(text);
    break;
  default:
    n->widget = gtk_fixed_new();
  }
  char *name = g_strdup_printf("eidos-%u", id);
  gtk_widget_set_name(n->widget, name);
  g_free(name);
  if (parent < 0)
    gtk_widget_set_parent(n->widget, h->root);
  else
    gtk_fixed_put(GTK_FIXED(lookup(h, parent)->widget), n->widget, 0, 0);
  if (kind == EIDOS_BUTTON || kind == EIDOS_INPUT || kind == EIDOS_TOGGLE)
    g_signal_connect(n->widget,
                     kind == EIDOS_BUTTON  ? "clicked"
                     : kind == EIDOS_INPUT ? "changed"
                                           : "toggled",
                     G_CALLBACK(changed), n);
}
typedef struct {
  GtkWidget parent;
  EidosHost *host;
} EidosRoot;
typedef struct {
  GtkWidgetClass parent;
} EidosRootClass;
G_DEFINE_TYPE(EidosRoot, eidos_root, GTK_TYPE_WIDGET)
static void root_allocate(GtkWidget *widget, int width, int height,
                          int baseline) {
  (void)baseline;
  EidosRoot *root = (EidosRoot *)widget;
  if (root->host) {
    (void)width;
    (void)height;
    layout(root->host);
    GtkWidget *child = gtk_widget_get_first_child(widget);
    if (child) {
      EidosRect r;
      check(root->host, eidos_rect(root->host->app, 0, &r));
      gtk_widget_allocate(child, (int)r.width, (int)r.height, -1, NULL);
    }
  }
}
static void root_measure(GtkWidget *widget, GtkOrientation orientation,
                          int for_size, int *minimum, int *natural,
                          int *minimum_baseline, int *natural_baseline) {
  (void)widget; (void)orientation; (void)for_size;
  *minimum = *natural = 0;
  if (minimum_baseline) *minimum_baseline = -1;
  if (natural_baseline) *natural_baseline = -1;
}
static void root_dispose(GObject *object) {
  GtkWidget *child;
  while ((child = gtk_widget_get_first_child(GTK_WIDGET(object))))
    gtk_widget_unparent(child);
  G_OBJECT_CLASS(eidos_root_parent_class)->dispose(object);
}
static void root_snapshot(GtkWidget *widget, GtkSnapshot *snapshot) {
  GtkWidget *child = gtk_widget_get_first_child(widget);
  if (child) gtk_widget_snapshot_child(widget, child, snapshot);
}
static void eidos_root_class_init(EidosRootClass *cls) {
  GTK_WIDGET_CLASS(cls)->size_allocate = root_allocate;
  GTK_WIDGET_CLASS(cls)->measure = root_measure;
  GTK_WIDGET_CLASS(cls)->snapshot = root_snapshot;
  G_OBJECT_CLASS(cls)->dispose = root_dispose;
}
static void eidos_root_init(EidosRoot *root) {
  (void)root;
}
static void metrics_changed(GObject *object, GParamSpec *property,
                            gpointer context) {
  (void)object;
  (void)property;
  EidosRoot *root = context;
  check(root->host, eidos_invalidate_measurements(root->host->app));
  layout(root->host);
}
static void dispose(gpointer context) {
  EidosHost *h = context;
  eidos_destroy(h->app);
  g_free(h);
}
static void activate(GtkApplication *application, gpointer unused) {
  (void)unused;
  EidosHost *h = g_new0(EidosHost, 1);
  h->app = eidos_create();
  check(h, eidos_configure(h->app));
  h->root = g_object_new(eidos_root_get_type(), NULL);
  ((EidosRoot *)h->root)->host = h;
  g_signal_connect(h->root, "notify::scale-factor", G_CALLBACK(metrics_changed),
                   h->root);
  GtkSettings *settings = gtk_widget_get_settings(h->root);
  g_signal_connect_object(settings, "notify::gtk-font-name",
                          G_CALLBACK(metrics_changed), h->root, 0);
  g_signal_connect_object(settings, "notify::gtk-xft-dpi",
                          G_CALLBACK(metrics_changed), h->root, 0);
  build_ui(h);
  flush(h);
  GtkWidget *window = gtk_application_window_new(application);
  gtk_window_set_title(GTK_WINDOW(window), EIDOS_TITLE);
  gtk_window_set_default_size(GTK_WINDOW(window), EIDOS_WIDTH, EIDOS_HEIGHT);
  gtk_window_set_child(GTK_WINDOW(window), h->root);
  g_object_set_data_full(G_OBJECT(window), "eidos", h, dispose);
  gtk_window_present(GTK_WINDOW(window));
}
int main(int argc, char **argv) {
  GtkApplication *app =
      gtk_application_new(EIDOS_APP_IDENTIFIER, G_APPLICATION_DEFAULT_FLAGS);
  g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);
  int result = g_application_run(G_APPLICATION(app), argc, argv);
  g_object_unref(app);
  return result;
}
