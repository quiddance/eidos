#pragma once
/* Included after the host/node definitions. All callbacks run on the UI thread. */
typedef struct EidosFocus {
  EidosHost *host;
  guint references;
  GSource *source;
  GtkWindow *window;
  gulong root_signal, focus_signal;
  uint32_t request, last;
  gboolean dirty, draining, select_all;
} EidosFocus;
static void focus_drain(EidosFocus *focus);
static void focus_unref(gpointer pointer) {
  EidosFocus *focus = pointer;
  if (!--focus->references) g_free(focus);
}
static gboolean focus_dispatch(gpointer pointer) {
  EidosFocus *focus = pointer;
  GSource *source = focus->source;
  focus->source = NULL;
  if (source) g_source_unref(source);
  focus_drain(focus);
  return G_SOURCE_REMOVE;
}
static void focus_schedule(EidosFocus *focus) {
  if (!focus || !focus->host || focus->source || (!focus->dirty && !focus->request)) return;
  focus->source = g_idle_source_new();
  ++focus->references;
  g_source_set_callback(focus->source, focus_dispatch, focus, focus_unref);
  g_source_attach(focus->source, focus->host->wake->context);
}
static void focus_mark(EidosFocus *focus) {
  focus->dirty = TRUE;
  focus_schedule(focus);
}
static void focus_changed(GObject *object, GParamSpec *property, gpointer context) {
  (void)object; (void)property;
  focus_mark(context);
}
static void focus_bind(EidosFocus *focus) {
  Node *modal = focus->host->modal;
  GtkRoot *root = gtk_widget_get_root(modal ? modal->widget : focus->host->root);
  GtkWindow *window = root && GTK_IS_WINDOW(root) ? GTK_WINDOW(root) : NULL;
  if (window == focus->window) return;
  if (focus->window) {
    g_signal_handler_disconnect(focus->window, focus->focus_signal);
    g_object_remove_weak_pointer(G_OBJECT(focus->window), (gpointer *)&focus->window);
  }
  focus->window = window;
  if (window) g_object_add_weak_pointer(G_OBJECT(window), (gpointer *)&focus->window);
  focus->focus_signal = window ? g_signal_connect(window, "notify::focus-widget",
                                                  G_CALLBACK(focus_changed), focus) : 0;
  focus->dirty = TRUE;
}
static EidosFocus *focus_create(EidosHost *host) {
  EidosFocus *focus = g_new0(EidosFocus, 1);
  focus->host = host;
  focus->references = 1;
  GHashTableIter iter; gpointer item;
  g_hash_table_iter_init(&iter, host->nodes);
  while (g_hash_table_iter_next(&iter, NULL, &item)) {
    Node *node = item;
    g_object_set_data(G_OBJECT(node->widget), "eidos-focus-owner", node);
  }
  focus->last = UINT32_MAX;
  focus->dirty = TRUE;
  focus->root_signal = g_signal_connect(host->root, "notify::root", G_CALLBACK(focus_changed), focus);
  focus_bind(focus);
  return focus;
}
static gboolean focus_owner_kind(uint32_t kind) {
  return kind != EIDOS_UI_COLUMN && kind != EIDOS_UI_ROW && kind != EIDOS_UI_STACK &&
         kind != EIDOS_UI_SCROLL && kind != EIDOS_UI_VIRTUAL_LIST;
}
static uint32_t focus_owner(EidosFocus *focus, GtkWidget *widget) {
  while (widget && widget != focus->host->root) {
    Node *node = g_object_get_data(G_OBJECT(widget), "eidos-focus-owner");
    if (node && node->host == focus->host && focus_owner_kind(node->kind)) return node->id;
    widget = gtk_widget_get_parent(widget);
  }
  return 0;
}
/* Query the actual focused text widget, including an editor in a sibling host.
 * GTK entries delegate input to GtkText. Do not require shortcut registration. */
static gboolean focus_composing(GtkWidget *widget) {
  if (!widget || (!GTK_IS_TEXT(widget) && !GTK_IS_TEXT_VIEW(widget))) return FALSE;
  GListModel *controllers = gtk_widget_observe_controllers(widget);
  gboolean composing = FALSE;
  for (guint i = 0; !composing && i < g_list_model_get_n_items(controllers); ++i) {
    GObject *controller = g_list_model_get_item(controllers, i);
    if (GTK_IS_EVENT_CONTROLLER_KEY(controller)) {
      GtkIMContext *im = gtk_event_controller_key_get_im_context(GTK_EVENT_CONTROLLER_KEY(controller));
      if (im) {
        char *preedit = NULL;
        gtk_im_context_get_preedit_string(im, &preedit, NULL, NULL);
        composing = preedit && *preedit;
        g_free(preedit);
      }
    }
    g_object_unref(controller);
  }
  g_object_unref(controllers);
  return composing;
}
static void focus_hidden(EidosFocus *focus, GtkWidget *subtree) {
  if (!focus) return;
  Node *target = g_hash_table_lookup(focus->host->nodes, GUINT_TO_POINTER(focus->request));
  if (target && (target->widget == subtree || gtk_widget_is_ancestor(target->widget, subtree)))
    focus->request = 0;
  focus_mark(focus);
}
static void focus_command(EidosFocus *focus, const EidosCommand *command) {
  if (command->op == EIDOS_REQUEST_FOCUS) {
    focus->request = command->id;
    focus->select_all = command->index == 1;
    if (focus->select_all && focus->window && focus_composing(gtk_window_get_focus(focus->window)))
      focus->request = 0;
  }
  focus->dirty = TRUE;
}
static void focus_drain(EidosFocus *focus) {
  if (!focus || !focus->host || focus->draining || focus->host->closed || focus->host->applying || focus->host->settling || focus->host->pumping) return;
  focus->draining = TRUE;
  focus_bind(focus);
  if (focus->request) {
    uint32_t id = focus->request;
    focus->request = 0;
    Node *node = g_hash_table_lookup(focus->host->nodes, GUINT_TO_POINTER(id));
    if (focus->window && gtk_window_is_active(focus->window) && node && focus_owner_kind(node->kind) && gtk_widget_is_sensitive(node->widget) &&
        gtk_widget_get_mapped(node->widget) && gtk_widget_is_ancestor(node->widget, focus->host->modal ? focus->host->modal->widget : focus->host->root)) {
      if (focus->select_all) {
        GtkWidget *current = gtk_window_get_focus(focus->window);
        if ((node->kind == EIDOS_UI_INPUT || node->kind == EIDOS_UI_SEARCH_FIELD) &&
            !focus_composing(current) &&
            (focus_owner(focus, current) == id || gtk_widget_grab_focus(node->widget)) &&
            focus->host && focus->window &&
            g_hash_table_lookup(focus->host->nodes, GUINT_TO_POINTER(id)) == node) {
          current = gtk_window_get_focus(focus->window);
          if (focus_owner(focus, current) == id && gtk_widget_get_mapped(node->widget) &&
              !focus_composing(current))
            gtk_editable_select_region(GTK_EDITABLE(node->widget), 0, -1);
        }
      } else if (node->extension.request_focus) node->extension.request_focus(node->extension.context);
      else gtk_widget_grab_focus(node->widget);
    }
    if (!focus->host) { focus->draining = FALSE; return; }
    focus->dirty = TRUE;
  }
  if (focus->dirty) {
    focus->dirty = FALSE;
    uint32_t value = focus_owner(focus, focus->window ? gtk_window_get_focus(focus->window) : NULL);
    if (value != focus->last) {
      focus->last = value;
      uint8_t bytes[12] = {1};
      for (unsigned i = 0; i < 4; ++i) bytes[4 + i] = (uint8_t)(value >> (i * 8));
      int result = eidos_ui_focus(focus->host->app, (EidosBytes){bytes, sizeof bytes});
      if (focus->host) { check(focus->host, result); schedule(focus->host); }
    }
  }
  focus->draining = FALSE;
}
static void focus_close(EidosFocus *focus) {
  if (!focus || !focus->host) return;
  g_signal_handler_disconnect(focus->host->root, focus->root_signal);
  if (focus->window) {
    g_signal_handler_disconnect(focus->window, focus->focus_signal);
    g_object_remove_weak_pointer(G_OBJECT(focus->window), (gpointer *)&focus->window);
  }
  focus->host = NULL;
  if (focus->source) {
    g_source_destroy(focus->source);
    g_source_unref(focus->source);
    focus->source = NULL;
  }
  focus_unref(focus);
}
