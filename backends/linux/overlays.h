#ifndef EIDOS_GTK_OVERLAYS_H
#define EIDOS_GTK_OVERLAYS_H
// The surface is an ordinary measured column. Its shield never enters Taffy.
typedef struct OverlaySurface {
  guint kind, timeout, focus;
  gint anchor;
  GtkWidget *shield, *container;
  gboolean outside;
  GWeakRef previous;
} OverlaySurface;

static gboolean overlay_event(gpointer data) {
  Node *n = data;
  EidosHost *h = n->host;
  if (h->applying || h->pumping || h->settling)
    return G_SOURCE_CONTINUE;
  n->overlay_event = 0;
  if (h->closed || (n->surface && n->surface->kind != 4 && h->modal != n))
    return G_SOURCE_REMOVE;
  check(h,
        eidos_ui_event(h->app, n->id, n->overlay_action, (EidosBytes){0}, 0));
  flush(h);
  return G_SOURCE_REMOVE;
}
static void overlay_emit(Node *n, guint action) {
  if (n->overlay_event)
    return;
  n->overlay_action = action;
  n->overlay_event = g_idle_add(overlay_event, n);
}
static gboolean overlay_timeout(gpointer data) {
  Node *n = data;
  n->surface->timeout = 0;
  overlay_emit(n, EIDOS_DISMISS_OVERLAY);
  return G_SOURCE_REMOVE;
}
static void overlay_press(GtkGestureClick *click, int count, double x, double y,
                          gpointer data) {
  (void)count;
  (void)x;
  (void)y;
  Node *n = data;
  gtk_gesture_set_state(GTK_GESTURE(click), GTK_EVENT_SEQUENCE_CLAIMED);
  if (n->surface) {
    if (n->surface->outside)
      overlay_emit(n, EIDOS_DISMISS_OVERLAY);
  } else
    overlay_emit(n, EIDOS_CONTEXT_MENU);
}
static gboolean overlay_context_key(GtkEventControllerKey *controller,
                                    guint key, guint code,
                                    GdkModifierType state, gpointer data) {
  (void)controller;
  (void)code;
  if (key != GDK_KEY_Menu && !(key == GDK_KEY_F10 && (state & GDK_SHIFT_MASK)))
    return FALSE;
  overlay_emit(data, EIDOS_CONTEXT_MENU);
  return TRUE;
}
static void overlay_bind(Node *n) {
  if (n->context_menu)
    return;
  n->context_menu = TRUE;
  GtkGesture *click = gtk_gesture_click_new();
  gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click),
                                GDK_BUTTON_SECONDARY);
  gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(click),
                                             GTK_PHASE_CAPTURE);
  g_signal_connect(click, "pressed", G_CALLBACK(overlay_press), n);
  gtk_widget_add_controller(n->widget, GTK_EVENT_CONTROLLER(click));
  GtkEventController *keys = gtk_event_controller_key_new();
  g_signal_connect(keys, "key-pressed", G_CALLBACK(overlay_context_key), n);
  gtk_widget_add_controller(n->widget, keys);
}
static void overlay_css(GtkWidget *widget, const char *css) {
  GtkCssProvider *provider = gtk_css_provider_new();
  gtk_css_provider_load_from_data(provider, css, -1);
  gtk_style_context_add_provider(gtk_widget_get_style_context(widget),
                                 GTK_STYLE_PROVIDER(provider),
                                 GTK_STYLE_PROVIDER_PRIORITY_APPLICATION - 1);
  g_object_unref(provider);
}
static gboolean overlay_focus_child(GtkWidget *view) {
  for (GtkWidget *child = gtk_widget_get_first_child(view); child;
       child = gtk_widget_get_next_sibling(child)) {
    if (!gtk_widget_get_visible(child) || !gtk_widget_is_sensitive(child))
      continue;
    if (!GTK_IS_SCROLLED_WINDOW(child) && gtk_widget_get_focusable(child) &&
        gtk_widget_grab_focus(child))
      return TRUE;
    if (overlay_focus_child(child))
      return TRUE;
  }
  return FALSE;
}
static gboolean overlay_focus(gpointer data) {
  Node *n = data;
  n->surface->focus = 0;
  if (n->host->modal == n && !overlay_focus_child(n->widget))
    gtk_widget_grab_focus(n->widget);
  return G_SOURCE_REMOVE;
}
static void overlay_block(Node *node) {
  if (node->parent != 0)
    return;
  gboolean blocked = node->host->modal && node->host->modal != node &&
                     !(node->surface && node->surface->kind == 4);
  if (blocked == node->blocked)
    return;
  node->blocked = blocked;
  gtk_widget_set_sensitive(node->widget, !blocked && !node->disabled);
  if (blocked)
    gtk_accessible_update_state(GTK_ACCESSIBLE(node->widget),
                                GTK_ACCESSIBLE_STATE_HIDDEN, TRUE, -1);
  else
    gtk_accessible_reset_state(GTK_ACCESSIBLE(node->widget),
                               GTK_ACCESSIBLE_STATE_HIDDEN);
}
static void overlay_sync(EidosHost *h) {
  h->modal = NULL;
  for (GList *it = h->surfaces; it; it = it->next) {
    Node *n = it->data;
    if (n->surface->kind != 4) {
      h->modal = n;
      break;
    }
  }
  GHashTableIter iter;
  gpointer item;
  g_hash_table_iter_init(&iter, h->nodes);
  while (g_hash_table_iter_next(&iter, NULL, &item))
    overlay_block(item);
}
static void popover_closed(GtkPopover *popover, Node *n) {
  (void)popover;
  overlay_emit(n, EIDOS_DISMISS_OVERLAY);
}
static gboolean dialog_close(GtkWindow *window, Node *n) {
  (void)window;
  overlay_emit(n, EIDOS_DISMISS_OVERLAY);
  return TRUE;
}
static gboolean dialog_key(GtkEventControllerKey *controller, guint key,
                           guint code, GdkModifierType mods, Node *n) {
  (void)controller;
  (void)code;
  (void)mods;
  if (key != GDK_KEY_Escape)
    return FALSE;
  overlay_emit(n, EIDOS_DISMISS_OVERLAY);
  return TRUE;
}
static void overlay_detach(Node *n) {
  g_object_ref(n->widget);
  gtk_widget_unparent(n->widget);
}
// Nested presentations and root-scoped keyboard handlers need the original
// widget ancestry. Keep the measured subtree intact when changing its owner.
static void overlay_inline(Node *n) {
  EidosHost *h = n->host;
  OverlaySurface *s = n->surface;
  if (s->container) {
    g_signal_handlers_disconnect_by_data(s->container, n);
    g_object_ref(n->widget);
    if (GTK_IS_POPOVER(s->container)) {
      gtk_popover_set_child(GTK_POPOVER(s->container), NULL);
      gtk_popover_popdown(GTK_POPOVER(s->container));
      gtk_widget_unparent(s->container);
    } else {
      gtk_window_set_child(GTK_WINDOW(s->container), NULL);
      gtk_window_destroy(GTK_WINDOW(s->container));
    }
    gtk_widget_insert_after(n->widget, h->tree->widget, s->shield);
    s->container = NULL;
    g_object_unref(n->widget);
  }
}
static void overlay_present(Node *n, const EidosCommand *c) {
  EidosHost *h = n->host;
  OverlaySurface *s = n->surface = g_new0(OverlaySurface, 1);
  s->kind = c->kind;
  s->anchor = c->parent;
  s->outside = c->checked;
  if (h->modal && s->kind != 4)
    overlay_inline(h->modal);
  h->surfaces = g_list_prepend(h->surfaces, n);
  GtkRoot *root = gtk_widget_get_root(n->widget);
  g_weak_ref_init(&s->previous, root ? gtk_root_get_focus(root) : NULL);
  char *label = text(c->label);
  gtk_accessible_update_property(GTK_ACCESSIBLE(n->widget),
                                 GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
  overlay_css(n->widget, "*{background-color:@theme_bg_color;border-radius:"
                         "12px;box-shadow:0 4px 14px alpha(black,0.24);}");
  if (s->kind == 4) {
    gtk_widget_set_can_target(n->widget, FALSE);
#if GTK_CHECK_VERSION(4, 14, 0)
    gtk_accessible_announce(GTK_ACCESSIBLE(n->widget), label,
                            GTK_ACCESSIBLE_ANNOUNCEMENT_PRIORITY_MEDIUM);
#endif
    if (c->index)
      s->timeout = g_timeout_add(c->index, overlay_timeout, n);
  } else {
    s->shield = native_fixed_new();
    gtk_widget_insert_before(s->shield, h->tree->widget, n->widget);
    if (s->kind != 1)
      overlay_css(s->shield, "*{background-color:alpha(black,0.32);}");
    GtkGesture *click = gtk_gesture_click_new();
    g_signal_connect(click, "pressed", G_CALLBACK(overlay_press), n);
    gtk_widget_add_controller(s->shield, GTK_EVENT_CONTROLLER(click));
    gtk_widget_set_focusable(n->widget, TRUE);
    gtk_accessible_update_property(GTK_ACCESSIBLE(n->widget),
                                   GTK_ACCESSIBLE_PROPERTY_MODAL, TRUE, -1);
    // Keep embedded presentations in the host's coordinate space. A sheet
    // needs bottom placement, which Wayland cannot guarantee for a window.
    if (h->managed && GTK_IS_WINDOW(root) && !h->modal && !n->css) {
      if (s->kind == 1 && s->outside && s->anchor >= 0) {
        s->container = gtk_popover_new();
        gtk_widget_set_parent(s->container, h->tree->widget);
        gtk_popover_set_position(GTK_POPOVER(s->container), GTK_POS_BOTTOM);
        overlay_detach(n);
        gtk_popover_set_child(GTK_POPOVER(s->container), n->widget);
        g_object_unref(n->widget);
        g_signal_connect(s->container, "closed", G_CALLBACK(popover_closed), n);
      } else if (s->kind == 2 && !s->outside && !h->shortcuts) {
        s->container = gtk_window_new();
        GtkWindow *dialog = GTK_WINDOW(s->container);
        gtk_window_set_transient_for(dialog, GTK_WINDOW(root));
        gtk_window_set_title(dialog, label);
        gtk_window_set_modal(dialog, TRUE);
        gtk_window_set_resizable(dialog, FALSE);
        overlay_detach(n);
        gtk_window_set_child(dialog, n->widget);
        g_object_unref(n->widget);
        g_signal_connect(dialog, "close-request", G_CALLBACK(dialog_close), n);
        GtkEventController *keys = gtk_event_controller_key_new();
        g_signal_connect(keys, "key-pressed", G_CALLBACK(dialog_key), n);
        gtk_widget_add_controller(s->container, keys);
      }
    }
    s->focus = g_idle_add(overlay_focus, n);
  }
  g_free(label);
  overlay_sync(h);
}
static void overlay_layout(EidosHost *h) {
  for (GList *it = h->surfaces; it; it = it->next) {
    Node *n = it->data;
    OverlaySurface *s = n->surface;
    if (!s->shield)
      continue;
    EidosFrame root = h->tree->frame;
    native_place(s->shield, 0, 0, root.width, root.height);
    if (GTK_IS_WINDOW(s->container)) {
      if (!gtk_widget_get_visible(s->container))
        gtk_window_present(GTK_WINDOW(s->container));
      continue;
    }
    if (s->kind != 1)
      continue;
    Node *anchor = g_hash_table_lookup(h->nodes, GUINT_TO_POINTER(s->anchor));
    if (!anchor)
      continue;
    double offset = 0;
    // Virtual rows already include the physical scroll offset in their
    // placement.
    for (Node *p = anchor; p->parent >= 0;) {
      p = lookup(h, p->parent);
      if (p->kind == EIDOS_UI_SCROLL)
        offset += gtk_adjustment_get_value(gtk_scrolled_window_get_vadjustment(
            GTK_SCROLLED_WINDOW(p->widget)));
    }
    if (GTK_IS_POPOVER(s->container)) {
      GtkPopover *popover = GTK_POPOVER(s->container);
      GdkRectangle point = {anchor->frame.x, anchor->frame.y - offset,
                            anchor->frame.width, anchor->frame.height};
      gtk_popover_set_pointing_to(popover, &point);
      if (!gtk_widget_get_visible(s->container) && !n->overlay_event)
        gtk_popover_popup(popover);
      else
        gtk_popover_present(popover);
      continue;
    }
    if (!offset) {
      native_place(n->widget, n->frame.x, n->frame.y, n->frame.width,
                   n->frame.height);
      continue;
    }
    double y = anchor->frame.y - offset, below = y + anchor->frame.height + 8;
    if (below + n->frame.height > root.height && y > root.height - below)
      y -= n->frame.height + 8;
    else
      y = below;
    double extent = MAX(0, root.height - n->frame.height);
    double inset = MIN(8, extent / 2);
    native_place(n->widget, n->frame.x, CLAMP(y, inset, extent - inset),
                 n->frame.width, n->frame.height);
  }
}
static void overlay_remove(Node *n) {
  if (n->overlay_event)
    g_source_remove(n->overlay_event);
  OverlaySurface *s = n->surface;
  if (!s)
    return;
  EidosHost *h = n->host;
  gboolean restore = h->modal == n && !h->closed;
  if (s->focus)
    g_source_remove(s->focus);
  if (s->timeout)
    g_source_remove(s->timeout);
  overlay_inline(n);
  if (s->shield)
    gtk_widget_unparent(s->shield);
  h->surfaces = g_list_remove(h->surfaces, n);
  n->surface = NULL;
  overlay_sync(h);
  if (restore) {
    GtkWidget *previous = g_weak_ref_get(&s->previous);
    Node *opener = g_hash_table_lookup(h->nodes, GUINT_TO_POINTER(s->anchor));
    if (!opener || !gtk_widget_grab_focus(opener->widget)) {
      if (previous)
        gtk_widget_grab_focus(previous);
    }
    g_clear_object(&previous);
  }
  g_weak_ref_clear(&s->previous);
  g_free(s);
}
#endif
