#pragma once
/* Canvas input uses only per-widget controllers. Delivery is deferred so a Rust
 * callback can remove its own canvas or close the host. */
typedef struct EidosInteractions EidosInteractions;
typedef struct {
  EidosInteractions *owner;
  uint32_t id, kinds, flags;
  uint64_t revision, next_contact;
  GtkWidget *widget;
  GHashTable *contacts, *delivered;
  uint32_t delivered_gestures;
  gboolean cancel_pending, capabilities_pending;
  GPtrArray *controllers;
  double pan_x, pan_y, scale, angle, hold_x, hold_y;
  double pointer_x, pointer_y;
  GtkWindow *window;
  gboolean gestures[4], has_last[4];
  uint8_t last[4][16], last_delivered[4][16];
} InteractionCanvas;
typedef struct {
  uint32_t id, type;
  uint64_t revision;
  size_t size;
  uint8_t bytes[72];
} InteractionEvent;
struct EidosInteractions {
  EidosHost *host;
  guint references;
  GHashTable *canvases;
  GQueue events;
  GSource *source;
  gboolean overflow;
};
static void interactions_schedule(EidosInteractions *s);
static void interaction_put(uint8_t *p, uint64_t value, unsigned n) {
  for (unsigned i = 0; i < n; i++)
    p[i] = (uint8_t)(value >> (8 * i));
}
static uint64_t interaction_get(const uint8_t *p, unsigned n) {
  uint64_t value = 0;
  for (unsigned i = 0; i < n; i++)
    value |= (uint64_t)p[i] << (8 * i);
  return value;
}
static void interaction_float(uint8_t *p, float value) {
  uint32_t bits;
  memcpy(&bits, &value, 4);
  interaction_put(p, bits, 4);
}
static void interaction_double(uint8_t *p, double value) {
  uint64_t bits;
  memcpy(&bits, &value, 8);
  interaction_put(p, bits, 8);
}
static EidosInteractions *interactions_ref(EidosInteractions *s) {
  ++s->references;
  return s;
}
static void interactions_unref(gpointer context) {
  EidosInteractions *s = context;
  if (!--s->references)
    g_free(s);
}
static void interaction_queue(InteractionCanvas *c, InteractionEvent *event) {
  EidosInteractions *s = c->owner;
  if (!s->host || s->host->closed) {
    g_free(event);
    return;
  }
  if (event->type == 1 && !interaction_get(event->bytes + 16, 4)) {
    c->capabilities_pending = TRUE;
    g_free(event);
    interactions_schedule(s);
    return;
  }
  if (s->overflow) {
    g_free(event);
    return;
  }
  /* Coalesce movement by contact, even when several contacts interleave. */
  gboolean replaceable = event->type == 0
                             ? interaction_get(event->bytes + 8, 4) == 1
                             : interaction_get(event->bytes + 20, 4) == 1;
  if (replaceable)
    for (GList *link = s->events.tail; link; link = link->prev) {
      InteractionEvent *old = link->data;
      if (old->id != event->id || old->type != event->type)
        continue;
      if (event->type == 0 && interaction_get(old->bytes + 16, 8) !=
                                  interaction_get(event->bytes + 16, 8))
        continue;
      if (event->type == 1 && interaction_get(old->bytes + 16, 4) !=
                                  interaction_get(event->bytes + 16, 4))
        continue;
      if ((event->type == 0 ? interaction_get(old->bytes + 8, 4)
                            : interaction_get(old->bytes + 20, 4)) == 1) {
        memcpy(old, event, sizeof(*event));
        g_free(event);
        return;
      }
      break;
    }
  if (s->events.length >= 256) {
    /* Retain cancellation state per registered canvas, not in an unbounded
     * queue. */
    s->overflow = TRUE;
    g_queue_clear_full(&s->events, g_free);
    g_free(event);
    GHashTableIter iter;
    gpointer value;
    g_hash_table_iter_init(&iter, s->canvases);
    while (g_hash_table_iter_next(&iter, NULL, &value)) {
      InteractionCanvas *canvas = value;
      canvas->cancel_pending = TRUE;
      g_hash_table_remove_all(canvas->contacts);
      for (guint i = 0; i < canvas->controllers->len; i++)
        gtk_event_controller_reset(g_ptr_array_index(canvas->controllers, i));
      memset(canvas->gestures, 0, sizeof(canvas->gestures));
    }
  } else
    g_queue_push_tail(&s->events, event);
  interactions_schedule(s);
}
static void interaction_pointer(InteractionCanvas *c, GdkEvent *native,
                                uint32_t phase, uint64_t contact, double x,
                                double y, double dx, double dy) {
  if (!isfinite((float)dx) || !isfinite((float)dy))
    return;
  if (!isfinite((float)x) || !isfinite((float)y)) {
    /* Always finish active contacts, even if the position was lost. */
    if (phase != 2 && phase != 3 && phase != 6)
      return;
    x = c->pointer_x;
    y = c->pointer_y;
  }
  InteractionEvent *e = g_new0(InteractionEvent, 1);
  e->id = c->id;
  e->size = 72;
  interaction_put(e->bytes, 1, 4);
  interaction_put(e->bytes + 4, c->id, 4);
  interaction_put(e->bytes + 8, phase, 4);
  GdkDevice *device = native ? gdk_event_get_device(native) : NULL;
  GdkInputSource source =
      device ? gdk_device_get_source(device) : GDK_SOURCE_MOUSE;
  uint32_t kind = source == GDK_SOURCE_TOUCHSCREEN ? 2
                  : source == GDK_SOURCE_PEN       ? 3
                                                   : 1;
  interaction_put(e->bytes + 12, kind, 4);
  interaction_put(e->bytes + 16, contact, 8);
  interaction_double(e->bytes + 24, g_get_monotonic_time() / 1000000.0);
  interaction_float(e->bytes + 32, (float)x);
  interaction_float(e->bytes + 36, (float)y);
  GdkModifierType state = native ? gdk_event_get_modifier_state(native) : 0;
  uint32_t buttons = (state & GDK_BUTTON1_MASK ? 1 : 0) |
                     (state & GDK_BUTTON3_MASK ? 2 : 0) |
                     (state & GDK_BUTTON2_MASK ? 4 : 0);
  if (kind == 2 && (phase == 0 || phase == 1))
    buttons = 1;
  if (native && (gdk_event_get_event_type(native) == GDK_BUTTON_PRESS ||
                 gdk_event_get_event_type(native) == GDK_BUTTON_RELEASE)) {
    guint button = gdk_button_event_get_button(native);
    uint32_t bit = button == 1 ? 1 : button == 3 ? 2 : button == 2 ? 4 : 0;
    if (phase == 0)
      buttons |= bit;
    else if (phase == 2)
      buttons &= ~bit;
  }
  interaction_put(e->bytes + 40, buttons, 4);
  interaction_put(
      e->bytes + 44,
      (state & GDK_SHIFT_MASK ? 1 : 0) | (state & GDK_CONTROL_MASK ? 2 : 0) |
          (state & GDK_ALT_MASK ? 4 : 0) | (state & GDK_META_MASK ? 8 : 0),
      4);
  double pressure = 0;
  if (native && gdk_event_get_axis(native, GDK_AXIS_PRESSURE, &pressure) &&
      isfinite(pressure)) {
    interaction_put(e->bytes + 48, 1, 4);
    interaction_float(e->bytes + 52, (float)CLAMP(pressure, 0, 1));
  }
  interaction_float(e->bytes + 56, (float)dx);
  interaction_float(e->bytes + 60, (float)dy);
  interaction_queue(c, e);
}
static void interaction_gesture(InteractionCanvas *c, unsigned kind,
                                unsigned phase, double x, double y,
                                double scale, double rotation) {
  if (!c->revision || (kind && !(c->kinds & (1u << (kind - 1)))))
    return;
  InteractionEvent *e = g_new0(InteractionEvent, 1);
  e->id = c->id;
  e->type = 1;
  e->revision = c->revision;
  e->size = 56;
  interaction_put(e->bytes, 1, 4);
  interaction_put(e->bytes + 4, c->id, 4);
  interaction_put(e->bytes + 8, c->revision, 8);
  interaction_put(e->bytes + 16, kind, 4);
  interaction_put(e->bytes + 20, phase, 4);
  if (kind) {
    interaction_double(e->bytes + 24, g_get_monotonic_time() / 1000000.0);
    Node *n = c->owner->host ? g_hash_table_lookup(c->owner->host->nodes,
                                                   GUINT_TO_POINTER(c->id))
                             : NULL;
    double factor =
        n ? MIN(gtk_widget_get_width(c->widget) / n->drawing.width,
                gtk_widget_get_height(c->widget) / n->drawing.height)
          : 1;
    if (!isfinite(factor) || factor <= 0)
      factor = 1;
    if (kind == 4 && n) {
      x -= (gtk_widget_get_width(c->widget) - n->drawing.width * factor) / 2;
      y -= (gtk_widget_get_height(c->widget) - n->drawing.height * factor) / 2;
    }
    interaction_float(e->bytes + 32, (float)(x / factor));
    interaction_float(e->bytes + 36, (float)(y / factor));
    interaction_float(e->bytes + 40, (float)scale);
    interaction_float(e->bytes + 44, (float)rotation);
    if (phase == 3 && c->has_last[kind - 1])
      memcpy(e->bytes + 32, c->last[kind - 1], 16);
    else {
      memcpy(c->last[kind - 1], e->bytes + 32, 16);
      c->has_last[kind - 1] = TRUE;
    }
  }
  interaction_put(e->bytes + 48, 15, 4);
  interaction_queue(c, e);
}
static void interaction_cancel(InteractionCanvas *c) {
  GHashTableIter iter;
  gpointer value;
  g_hash_table_iter_init(&iter, c->contacts);
  while (g_hash_table_iter_next(&iter, NULL, &value))
    interaction_pointer(c, NULL, 3, *(uint64_t *)value, 0, 0, 0, 0);
  g_hash_table_remove_all(c->contacts);
  for (unsigned i = 0; i < 4; i++)
    if (c->gestures[i]) {
      c->gestures[i] = FALSE;
      interaction_gesture(c, i + 1, 3, 0, 0, 1, 0);
    }
}
static void interaction_state(GtkWidget *widget, gpointer context) {
  InteractionCanvas *c = context;
  if (!gtk_widget_get_mapped(widget) || !gtk_widget_is_sensitive(widget))
    interaction_cancel(c);
}
static void interaction_window_changed(GObject *object, GParamSpec *property,
                                       gpointer context) {
  (void)property;
  InteractionCanvas *c = context;
  if (!gtk_window_is_active(GTK_WINDOW(object)))
    interaction_cancel(c);
}
static void interaction_root_changed(GObject *object, GParamSpec *property,
                                     gpointer context) {
  (void)object;
  (void)property;
  InteractionCanvas *c = context;
  if (c->window) {
    g_signal_handlers_disconnect_by_data(c->window, c);
    g_object_remove_weak_pointer(G_OBJECT(c->window), (gpointer *)&c->window);
    c->window = NULL;
  }
  GtkRoot *root = gtk_widget_get_root(c->widget);
  if (root && GTK_IS_WINDOW(root)) {
    c->window = GTK_WINDOW(root);
    g_object_add_weak_pointer(G_OBJECT(root), (gpointer *)&c->window);
    g_signal_connect(root, "notify::is-active",
                     G_CALLBACK(interaction_window_changed), c);
  } else
    interaction_cancel(c);
}
static void interaction_sensitive(GObject *object, GParamSpec *property,
                                  gpointer context) {
  (void)property;
  interaction_state(GTK_WIDGET(object), context);
}
static gboolean interaction_raw(GtkEventControllerLegacy *controller,
                                GdkEvent *event, gpointer context) {
  InteractionCanvas *c = context;
  if (!c->owner->host || !gtk_widget_is_sensitive(c->widget))
    return FALSE;
  GdkEventType type = gdk_event_get_event_type(event);
  if (type != GDK_TOUCH_BEGIN && type != GDK_TOUCH_UPDATE &&
      type != GDK_TOUCH_END && type != GDK_TOUCH_CANCEL)
    return FALSE;
  GdkEventSequence *sequence = gdk_event_get_event_sequence(event);
  uint64_t *contact = g_hash_table_lookup(c->contacts, sequence);
  if (type == GDK_TOUCH_BEGIN && !contact) {
    if (g_hash_table_size(c->contacts) >= 32)
      return FALSE;
    contact = g_new(uint64_t, 1);
    *contact = ++c->next_contact;
    g_hash_table_insert(c->contacts, sequence, contact);
  }
  if (!contact)
    return FALSE;
  double x = 0, y = 0;
  gdk_event_get_position(event, &x, &y);
  /* Event positions are surface-local, not widget-local. */
  GtkNative *native = gtk_widget_get_native(c->widget);
  graphene_point_t from = GRAPHENE_POINT_INIT((float)x, (float)y), to;
  if (native &&
      gtk_widget_compute_point(GTK_WIDGET(native), c->widget, &from, &to)) {
    x = to.x;
    y = to.y;
  }
  unsigned phase = type == GDK_TOUCH_BEGIN    ? 0
                   : type == GDK_TOUCH_UPDATE ? 1
                   : type == GDK_TOUCH_END    ? 2
                                              : 3;
  interaction_pointer(c, event, phase, *contact, x, y, 0, 0);
  if (phase >= 2)
    g_hash_table_remove(c->contacts, sequence);
  (void)controller;
  return FALSE; /* Native recognizers arbitrate; raw observation never starves
                   them. */
}
static void interaction_enter(GtkEventControllerMotion *controller, double x,
                              double y, gpointer context) {
  (void)controller;
  InteractionCanvas *c = context;
  if (isfinite((float)x) && isfinite((float)y)) {
    c->pointer_x = x;
    c->pointer_y = y;
  }
}
static void interaction_motion(GtkEventControllerMotion *controller, double x,
                               double y, gpointer context) {
  InteractionCanvas *c = context;
  GdkEvent *event =
      gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(controller));
  if (event && gdk_event_get_pointer_emulated(event))
    return;
  interaction_enter(controller, x, y, c);
  uint64_t *mouse = g_hash_table_lookup(c->contacts, c);
  interaction_pointer(c, event, mouse ? 1 : 4, 0, x, y, 0, 0);
}
static void interaction_leave(GtkEventControllerMotion *controller,
                              gpointer context) {
  InteractionCanvas *c = context;
  c->pointer_x = c->pointer_y = 0;
  interaction_pointer(
      context,
      gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(controller)),
      5, 0, 0, 0, 0, 0);
}
static void interaction_click(GtkGestureClick *gesture, int count, double x,
                              double y, gpointer context) {
  (void)count;
  InteractionCanvas *c = context;
  GdkEvent *event =
      gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(gesture));
  if (event && (gdk_event_get_pointer_emulated(event) ||
                gdk_event_get_event_type(event) == GDK_TOUCH_BEGIN ||
                gdk_event_get_event_type(event) == GDK_TOUCH_END))
    return;
  gboolean down = event && gdk_event_get_event_type(event) == GDK_BUTTON_PRESS;
  if (down) {
    uint64_t *id = g_new0(uint64_t, 1);
    g_hash_table_replace(c->contacts, c, id);
  }
  interaction_pointer(c, event, down ? 0 : 2, 0, x, y, 0, 0);
  if (!down)
    g_hash_table_remove(c->contacts, c);
}
static gboolean interaction_wheel(GtkEventControllerScroll *controller,
                                  double dx, double dy, gpointer context) {
  InteractionCanvas *c = context;
  GdkEvent *event =
      gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(controller));
  /* Momentum events can lack a surface position. Keep the local anchor. */
  double x = c->pointer_x, y = c->pointer_y, sx, sy;
  if (event && gdk_event_get_position(event, &sx, &sy) &&
      isfinite((float)sx) && isfinite((float)sy)) {
    GtkNative *native = gtk_widget_get_native(c->widget);
    graphene_point_t from = GRAPHENE_POINT_INIT((float)sx, (float)sy), to;
    if (native &&
        gtk_widget_compute_point(GTK_WIDGET(native), c->widget, &from, &to)) {
      x = to.x;
      y = to.y;
    }
  }
  /* GTK wheel units are steps unless the backend supplies surface pixels. */
  if (event && gdk_scroll_event_get_unit(event) == GDK_SCROLL_UNIT_WHEEL) {
    dx *= 48;
    dy *= 48;
  }
  interaction_pointer(c, event, 6, 0, x, y, dx, dy);
  return (c->flags & 1) != 0;
}
static unsigned interaction_gesture_kind(GtkGesture *g) {
  return GTK_IS_GESTURE_DRAG(g)     ? 1
         : GTK_IS_GESTURE_ZOOM(g)   ? 2
         : GTK_IS_GESTURE_ROTATE(g) ? 3
                                    : 4;
}
static void interaction_begin(GtkGesture *g, GdkEventSequence *sequence,
                              gpointer context) {
  InteractionCanvas *c = context;
  unsigned kind = interaction_gesture_kind(g);
  if (kind == 4 || !(c->kinds & (1u << (kind - 1))))
    return;
  if (c->flags & 2)
    gtk_gesture_set_sequence_state(g, sequence, GTK_EVENT_SEQUENCE_CLAIMED);
  if (kind == 1) {
    c->pan_x = 0;
    c->pan_y = 0;
  }
  if (kind == 2)
    c->scale = 1;
  if (kind == 3)
    c->angle = 0;
  c->gestures[kind - 1] = TRUE;
  interaction_gesture(c, kind, 0, 0, 0, 1, 0);
}
static void interaction_end(GtkGesture *g, GdkEventSequence *sequence,
                            gpointer context) {
  (void)sequence;
  InteractionCanvas *c = context;
  unsigned kind = interaction_gesture_kind(g);
  if (!c->gestures[kind - 1])
    return;
  c->gestures[kind - 1] = FALSE;
  interaction_gesture(c, kind, 2,
                      kind == 1   ? c->pan_x
                      : kind == 4 ? c->hold_x
                                  : 0,
                      kind == 1   ? c->pan_y
                      : kind == 4 ? c->hold_y
                                  : 0,
                      kind == 2 ? c->scale : 1, kind == 3 ? c->angle : 0);
}
static void interaction_denied(GtkGesture *g, GdkEventSequence *sequence,
                               gpointer context) {
  InteractionCanvas *c = context;
  unsigned kind = interaction_gesture_kind(g);
  if (c->gestures[kind - 1]) {
    c->gestures[kind - 1] = FALSE;
    interaction_gesture(c, kind, 3, 0, 0, 1, 0);
  }
  /* A cardinality change in our pan recognizer does not end another contact. */
  if (gtk_gesture_get_sequence_state(g, sequence) ==
      GTK_EVENT_SEQUENCE_DENIED) {
    gboolean parent_claimed = FALSE;
    for (GtkWidget *parent = gtk_widget_get_parent(c->widget); parent;
         parent = gtk_widget_get_parent(parent)) {
      GListModel *controllers = gtk_widget_observe_controllers(parent);
      for (guint i = 0; i < g_list_model_get_n_items(controllers); i++) {
        GObject *controller = g_list_model_get_item(controllers, i);
        if (GTK_IS_GESTURE(controller) &&
            gtk_gesture_get_sequence_state(GTK_GESTURE(controller), sequence) ==
                GTK_EVENT_SEQUENCE_CLAIMED)
          parent_claimed = TRUE;
        g_object_unref(controller);
      }
      g_object_unref(controllers);
    }
    if (parent_claimed) {
      gpointer key = sequence ? (gpointer)sequence : (gpointer)c;
      uint64_t *id = g_hash_table_lookup(c->contacts, key);
      if (id) {
        interaction_pointer(c, NULL, 3, *id, 0, 0, 0, 0);
        g_hash_table_remove(c->contacts, key);
      }
    }
  }
}
static void interaction_pan(GtkGestureDrag *g, double x, double y,
                            gpointer context) {
  (void)g;
  InteractionCanvas *c = context;
  c->pan_x = x;
  c->pan_y = y;
  if (c->gestures[0])
    interaction_gesture(c, 1, 1, x, y, 1, 0);
}
static void interaction_zoom(GtkGestureZoom *g, double scale,
                             gpointer context) {
  (void)g;
  InteractionCanvas *c = context;
  c->scale = scale;
  if (c->gestures[1])
    interaction_gesture(c, 2, 1, 0, 0, scale, 0);
}
static void interaction_rotate(GtkGestureRotate *g, double angle, double delta,
                               gpointer context) {
  (void)g;
  (void)angle;
  InteractionCanvas *c = context;
  c->angle = delta;
  if (c->gestures[2])
    interaction_gesture(c, 3, 1, 0, 0, 1, delta);
}
static void interaction_long(GtkGestureLongPress *g, double x, double y,
                             gpointer context) {
  InteractionCanvas *c = context;
  if (!(c->kinds & 8))
    return;
  if (c->flags & 2)
    gtk_gesture_set_state(GTK_GESTURE(g), GTK_EVENT_SEQUENCE_CLAIMED);
  c->hold_x = x;
  c->hold_y = y;
  c->gestures[3] = TRUE;
  interaction_gesture(c, 4, 0, x, y, 1, 0);
}
static void interaction_add_controller(InteractionCanvas *c,
                                       GtkEventController *controller) {
  g_ptr_array_add(c->controllers, g_object_ref(controller));
  gtk_widget_add_controller(c->widget, controller);
}
static void interaction_canvas_free(gpointer context) {
  InteractionCanvas *c = context;
  g_signal_handlers_disconnect_by_data(c->widget, c);
  if (c->window) {
    g_signal_handlers_disconnect_by_data(c->window, c);
    g_object_remove_weak_pointer(G_OBJECT(c->window), (gpointer *)&c->window);
  }
  for (guint i = 0; i < c->controllers->len; i++) {
    GtkEventController *controller = g_ptr_array_index(c->controllers, i);
    g_signal_handlers_disconnect_by_data(controller, c);
    gtk_widget_remove_controller(c->widget, controller);
  }
  g_ptr_array_unref(c->controllers);
  g_hash_table_unref(c->contacts);
  g_hash_table_unref(c->delivered);
  g_object_unref(c->widget);
  g_free(c);
}
static gboolean interactions_deliver(gpointer context) {
  EidosInteractions *s = context;
  GSource *source = s->source;
  s->source = NULL;
  g_source_unref(source);
  if (!s->host || s->host->closed)
    return G_SOURCE_REMOVE;
  if (s->host->applying || s->host->settling)
    return G_SOURCE_REMOVE;
  while (s->host) {
    InteractionCanvas *canvas = NULL;
    GHashTableIter iter;
    gpointer value;
    g_hash_table_iter_init(&iter, s->canvases);
    while (g_hash_table_iter_next(&iter, NULL, &value))
      if (((InteractionCanvas *)value)->capabilities_pending) {
        canvas = value;
        break;
      }
    if (!canvas)
      break;
    canvas->capabilities_pending = FALSE;
    uint8_t bytes[56] = {0};
    interaction_put(bytes, 1, 4);
    interaction_put(bytes + 4, canvas->id, 4);
    interaction_put(bytes + 8, canvas->revision, 8);
    interaction_put(bytes + 48, 15, 4);
    int result =
        eidos_ui_gesture(s->host->app, (EidosBytes){bytes, sizeof(bytes)});
    if (s->host) {
      check(s->host, result);
      if (s->host)
        schedule(s->host);
    }
  }
  while (s->host && s->overflow) {
    InteractionCanvas *canvas = NULL;
    GHashTableIter iter;
    gpointer value;
    g_hash_table_iter_init(&iter, s->canvases);
    while (g_hash_table_iter_next(&iter, NULL, &value))
      if (((InteractionCanvas *)value)->cancel_pending) {
        canvas = value;
        break;
      }
    if (!canvas) {
      s->overflow = FALSE;
      break;
    }
    uint8_t bytes[72] = {0};
    interaction_put(bytes, 1, 4);
    interaction_put(bytes + 4, canvas->id, 4);
    size_t size = 72;
    gboolean gesture = FALSE;
    gpointer key = NULL;
    g_hash_table_iter_init(&iter, canvas->delivered);
    if (g_hash_table_iter_next(&iter, &key, NULL)) {
      uint64_t id = *(uint64_t *)key;
      g_hash_table_iter_remove(&iter);
      interaction_put(bytes + 8, 3, 4);
      interaction_put(bytes + 16, id, 8);
    } else if (canvas->delivered_gestures) {
      unsigned kind = 1;
      while (!(canvas->delivered_gestures & (1u << (kind - 1))))
        kind++;
      canvas->delivered_gestures &= ~(1u << (kind - 1));
      interaction_put(bytes + 8, canvas->revision, 8);
      interaction_put(bytes + 16, kind, 4);
      interaction_put(bytes + 20, 3, 4);
      memcpy(bytes + 32, canvas->last_delivered[kind - 1], 16);
      size = 56;
      gesture = TRUE;
    } else {
      canvas->cancel_pending = FALSE;
      continue;
    }
    int result =
        gesture ? eidos_ui_gesture(s->host->app, (EidosBytes){bytes, size})
                : eidos_ui_pointer_v2(s->host->app, (EidosBytes){bytes, size});
    if (s->host) {
      check(s->host, result);
      if (s->host)
        schedule(s->host);
    }
  }
  while (s->host && !g_queue_is_empty(&s->events)) {
    InteractionEvent *e = g_queue_pop_head(&s->events);
    InteractionCanvas *c =
        g_hash_table_lookup(s->canvases, GUINT_TO_POINTER(e->id));
    if (c && (!e->type || c->revision == e->revision)) {
      if (e->type) {
        uint32_t kind = (uint32_t)interaction_get(e->bytes + 16, 4),
                 phase = (uint32_t)interaction_get(e->bytes + 20, 4);
        if (kind) {
          memcpy(c->last_delivered[kind - 1], e->bytes + 32, 16);
          if (phase < 2)
            c->delivered_gestures |= 1u << (kind - 1);
          else
            c->delivered_gestures &= ~(1u << (kind - 1));
        }
      } else {
        uint32_t phase = (uint32_t)interaction_get(e->bytes + 8, 4);
        uint64_t id = interaction_get(e->bytes + 16, 8);
        if (phase == 0) {
          uint64_t *key = g_new(uint64_t, 1);
          *key = id;
          g_hash_table_add(c->delivered, key);
        } else if (phase == 2 || phase == 3)
          g_hash_table_remove(c->delivered, &id);
      }
      EidosHost *h = s->host;
      int result =
          e->type
              ? eidos_ui_gesture(h->app, (EidosBytes){e->bytes, e->size})
              : eidos_ui_pointer_v2(h->app, (EidosBytes){e->bytes, e->size});
      if (s->host) {
        check(s->host, result);
        if (s->host)
          schedule(s->host);
      }
    }
    g_free(e);
  }
  return G_SOURCE_REMOVE;
}
static void interactions_schedule(EidosInteractions *s) {
  if (!s || !s->host || s->source || s->host->applying || s->host->settling)
    return;
  gboolean pending = s->overflow || !g_queue_is_empty(&s->events);
  GHashTableIter iter;
  gpointer value;
  g_hash_table_iter_init(&iter, s->canvases);
  while (!pending && g_hash_table_iter_next(&iter, NULL, &value))
    pending = ((InteractionCanvas *)value)->capabilities_pending;
  if (!pending)
    return;
  s->source = g_idle_source_new();
  g_source_set_callback(s->source, interactions_deliver, interactions_ref(s),
                        interactions_unref);
  g_source_attach(s->source, s->host->wake->context);
}
static EidosInteractions *interactions_create(EidosHost *h) {
  EidosInteractions *s = g_new0(EidosInteractions, 1);
  s->host = h;
  s->references = 1;
  s->canvases = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL,
                                      interaction_canvas_free);
  return s;
}
static void interactions_canvas(EidosInteractions *s, Node *n) {
  InteractionCanvas *c = g_new0(InteractionCanvas, 1);
  c->owner = s;
  c->id = n->id;
  c->widget = g_object_ref(n->widget);
  c->contacts =
      g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, g_free);
  c->delivered =
      g_hash_table_new_full(g_int64_hash, g_int64_equal, g_free, NULL);
  c->controllers = g_ptr_array_new_with_free_func(g_object_unref);
  g_hash_table_insert(s->canvases, GUINT_TO_POINTER(n->id), c);
  GtkEventController *raw = gtk_event_controller_legacy_new();
  g_signal_connect(raw, "event", G_CALLBACK(interaction_raw), c);
  interaction_add_controller(c, raw);
  GtkEventController *motion = gtk_event_controller_motion_new();
  g_signal_connect(motion, "enter", G_CALLBACK(interaction_enter), c);
  g_signal_connect(motion, "motion", G_CALLBACK(interaction_motion), c);
  g_signal_connect(motion, "leave", G_CALLBACK(interaction_leave), c);
  interaction_add_controller(c, motion);
  GtkGesture *click = gtk_gesture_click_new();
  gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), 0);
  g_signal_connect(click, "pressed", G_CALLBACK(interaction_click), c);
  g_signal_connect(click, "released", G_CALLBACK(interaction_click), c);
  interaction_add_controller(c, GTK_EVENT_CONTROLLER(click));
  GtkEventController *wheel =
      gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_BOTH_AXES);
  g_signal_connect(wheel, "scroll", G_CALLBACK(interaction_wheel), c);
  interaction_add_controller(c, wheel);
  g_signal_connect(c->widget, "unmap", G_CALLBACK(interaction_state), c);
  g_signal_connect(c->widget, "notify::sensitive",
                   G_CALLBACK(interaction_sensitive), c);
  g_signal_connect(c->widget, "notify::root",
                   G_CALLBACK(interaction_root_changed), c);
  interaction_root_changed(G_OBJECT(c->widget), NULL, c);
}
static void interactions_command(EidosInteractions *s,
                                 const EidosCommand *command) {
  InteractionCanvas *c =
      g_hash_table_lookup(s->canvases, GUINT_TO_POINTER(command->id));
  if (!c)
    g_error("Gesture target is not a canvas");
  if (command->op == 25) {
    if (command->text.len)
      g_error("Invalid gesture removal");
    interaction_cancel(c);
    c->revision = 0;
    c->kinds = 0;
    c->flags = 0;
    c->capabilities_pending = FALSE;
    return;
  }
  if (command->index != 1 || command->text.len != 16 || !command->text.data)
    g_error("Invalid gesture registration");
  uint64_t revision = interaction_get(command->text.data, 8);
  uint32_t kinds = (uint32_t)interaction_get(command->text.data + 8, 4),
           flags = (uint32_t)interaction_get(command->text.data + 12, 4);
  if (!revision || revision <= c->revision || (kinds & ~15u) || (flags & ~3u))
    g_error("Invalid gesture options");
  interaction_cancel(c);
  c->revision = revision;
  c->kinds = kinds;
  c->flags = flags;
  /* Keep raw input controllers; rebuild only opt-in recognizers on revision
   * change. */
  while (c->controllers->len > 4) {
    GtkEventController *old =
        g_ptr_array_index(c->controllers, c->controllers->len - 1);
    g_signal_handlers_disconnect_by_data(old, c);
    gtk_widget_remove_controller(c->widget, old);
    g_ptr_array_remove_index(c->controllers, c->controllers->len - 1);
  }
  GtkGesture *group = NULL;
  for (unsigned i = 0; i < 4; i++)
    if (kinds & (1u << i)) {
      GtkGesture *g = i == 0   ? gtk_gesture_drag_new()
                      : i == 1 ? gtk_gesture_zoom_new()
                      : i == 2 ? gtk_gesture_rotate_new()
                               : gtk_gesture_long_press_new();
      interaction_add_controller(c, GTK_EVENT_CONTROLLER(g));
      if (group)
        gtk_gesture_group(group, g);
      else
        group = g;
      g_signal_connect(g, "begin", G_CALLBACK(interaction_begin), c);
      g_signal_connect(g, "end", G_CALLBACK(interaction_end), c);
      g_signal_connect(g, "cancel", G_CALLBACK(interaction_denied), c);
      if (i == 0)
        g_signal_connect(g, "drag-update", G_CALLBACK(interaction_pan), c);
      if (i == 1)
        g_signal_connect(g, "scale-changed", G_CALLBACK(interaction_zoom), c);
      if (i == 2)
        g_signal_connect(g, "angle-changed", G_CALLBACK(interaction_rotate), c);
      if (i == 3)
        g_signal_connect(g, "pressed", G_CALLBACK(interaction_long), c);
    }
  interaction_gesture(c, 0, 0, 0, 0, 0, 0);
}
static void interactions_remove(EidosInteractions *s, uint32_t id) {
  if (s)
    g_hash_table_remove(s->canvases, GUINT_TO_POINTER(id));
}
static void interactions_close(EidosInteractions *s) {
  if (!s)
    return;
  s->host = NULL;
  if (s->source) {
    g_source_destroy(s->source);
    g_source_unref(s->source);
    s->source = NULL;
  }
  g_queue_clear_full(&s->events, g_free);
  g_hash_table_unref(s->canvases);
  interactions_unref(s);
}
