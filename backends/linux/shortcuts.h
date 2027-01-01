#pragma once
/* Host-local capture and deferred delivery; no global accelerator registration. */
typedef struct { uint32_t id, scope, kind, key, modifiers, enabled, editing; uint64_t revision; } ShortcutBinding;
typedef struct { uint32_t id, owner; guint8 direction; uint64_t revision, epoch; GWeakRef origin; } ShortcutInvocation;
typedef struct EidosShortcuts {
  EidosHost *host;
  guint references;
  GtkEventController *controller;
  GHashTable *bindings;
  GQueue pending;
  GSource *source;
  GHashTable *editors;
  gboolean draining;
  uint64_t epoch;
} EidosShortcuts;
static void shortcuts_schedule(EidosShortcuts *shortcuts);
static EidosShortcuts *shortcuts_ref(EidosShortcuts *s) { ++s->references; return s; }
static void shortcuts_unref(gpointer context) { EidosShortcuts *s = context; if (!--s->references) g_free(s); }
static void shortcut_invocation_free(gpointer context) {
  ShortcutInvocation *call = context; g_weak_ref_clear(&call->origin); g_free(call);
}
static uint64_t shortcut_integer(const uint8_t *p, unsigned count) {
  uint64_t value = 0; for (unsigned i=0;i<count;i++) value |= (uint64_t)p[i] << (8*i); return value;
}
static Node *shortcuts_owner(EidosShortcuts *s, GtkWidget *widget) {
  if (!s->host || !widget || (widget != s->host->root && !gtk_widget_is_ancestor(widget,s->host->root))) return NULL;
  for (; widget && widget != s->host->root; widget = gtk_widget_get_parent(widget)) {
    Node *node = g_object_get_data(G_OBJECT(widget), "eidos-focus-owner");
    if (node && node->host == s->host) return node;
  }
  return s->host->tree;
}
static gboolean shortcuts_active(EidosShortcuts *s, GtkWidget *origin) {
  if (!s->host || s->host->closed || !origin) return FALSE;
  GtkRoot *root = gtk_widget_get_root(s->host->root);
  return root && GTK_IS_WINDOW(root) && gtk_window_is_active(GTK_WINDOW(root)) &&
         gtk_root_get_focus(root) == origin && gtk_widget_is_sensitive(origin) && gtk_widget_get_mapped(origin) &&
         (origin == s->host->root || gtk_widget_is_ancestor(origin,s->host->root));
}
typedef struct { EidosShortcuts *owner; GtkWidget *widget; GtkIMContext *im; gulong start, end, changed; uint32_t state; } ShortcutEditor;
static void shortcut_editor_gone(gpointer context, GObject *object);
static void shortcut_editor_free(gpointer context) {
  ShortcutEditor *editor = context;
  if (editor->widget) {
    g_object_weak_unref(G_OBJECT(editor->widget),shortcut_editor_gone,editor);
    if (editor->changed) g_signal_handler_disconnect(editor->widget,editor->changed);
  }
  if (editor->im) {
    if (editor->start) g_signal_handler_disconnect(editor->im,editor->start);
    if (editor->end) g_signal_handler_disconnect(editor->im,editor->end);
    g_object_remove_weak_pointer(G_OBJECT(editor->im),(gpointer *)&editor->im);
  }
  g_free(editor);
}
static void shortcut_editor_gone(gpointer context, GObject *object) {
  ShortcutEditor *editor = context; editor->widget = NULL; ++editor->owner->epoch;
  g_hash_table_remove(editor->owner->editors,object);
}
static void shortcuts_preedit(GtkWidget *widget, const char *text, gpointer context) {
  (void)widget; ShortcutEditor *editor = context;
  if (text && *text) editor->state = 2;
  ++editor->owner->epoch;
}
static void shortcuts_preedit_start(GtkIMContext *im, gpointer context) {
  (void)im; ShortcutEditor *editor = context; editor->state = 2; ++editor->owner->epoch;
}
static void shortcuts_preedit_end(GtkIMContext *im, gpointer context) {
  (void)im; ShortcutEditor *editor = context; editor->state = 1; ++editor->owner->epoch;
}
static void shortcuts_track(EidosShortcuts *s, GtkWidget *widget) {
  if ((!GTK_IS_TEXT(widget) && !GTK_IS_TEXT_VIEW(widget)) || g_hash_table_contains(s->editors,widget)) return;
  ShortcutEditor *editor = g_new0(ShortcutEditor,1); editor->owner = s; editor->widget = widget;
  g_hash_table_insert(s->editors,widget,editor);
  g_object_weak_ref(G_OBJECT(widget),shortcut_editor_gone,editor);
  editor->changed = g_signal_connect(widget,"preedit-changed",G_CALLBACK(shortcuts_preedit),editor);
  GListModel *controllers = gtk_widget_observe_controllers(widget);
  for (guint i=0;i<g_list_model_get_n_items(controllers);i++) {
    GObject *controller = g_list_model_get_item(controllers,i);
    if (GTK_IS_EVENT_CONTROLLER_KEY(controller)) {
      GtkIMContext *im = gtk_event_controller_key_get_im_context(GTK_EVENT_CONTROLLER_KEY(controller));
      if (im) { editor->im = im; g_object_unref(controller); break; }
    }
    g_object_unref(controller);
  }
  g_object_unref(controllers);
  if (editor->im) {
    g_object_add_weak_pointer(G_OBJECT(editor->im),(gpointer *)&editor->im);
    editor->start = g_signal_connect(editor->im,"preedit-start",G_CALLBACK(shortcuts_preedit_start),editor);
    editor->end = g_signal_connect(editor->im,"preedit-end",G_CALLBACK(shortcuts_preedit_end),editor);
    GtkRoot *root = gtk_widget_get_root(widget);
    if (!root || gtk_root_get_focus(root) != widget) editor->state = 1;
    char *preedit = NULL; gtk_im_context_get_preedit_string(editor->im,&preedit,NULL,NULL);
    if (preedit && *preedit) editor->state = 2;
    g_free(preedit);
  }
}
static void shortcuts_track_tree(EidosShortcuts *s, GtkWidget *widget) {
  shortcuts_track(s,widget);
  for (GtkWidget *child=gtk_widget_get_first_child(widget);child;child=gtk_widget_get_next_sibling(child)) shortcuts_track_tree(s,child);
}
static uint32_t shortcuts_keyboard(EidosShortcuts *s, GtkWidget *origin, Node *node) {
  if (GTK_IS_TEXT(origin) || GTK_IS_TEXT_VIEW(origin)) {
    shortcuts_track(s,origin);
    ShortcutEditor *editor = g_hash_table_lookup(s->editors,origin);
    if (!editor || !editor->im) return EIDOS_KEYBOARD_UNKNOWN;
    char *preedit = NULL; gtk_im_context_get_preedit_string(editor->im,&preedit,NULL,NULL);
    gboolean composing = preedit && *preedit; g_free(preedit);
    if (composing || editor->state == 2) return EIDOS_KEYBOARD_COMPOSING;
    return editor->state == 1 ? EIDOS_KEYBOARD_TEXT_INPUT : EIDOS_KEYBOARD_UNKNOWN;
  }
  if (GTK_IS_LABEL(origin) && gtk_label_get_selectable(GTK_LABEL(origin)))
    return EIDOS_KEYBOARD_TEXT_INPUT;
  if (GTK_IS_EDITABLE(origin)) return EIDOS_KEYBOARD_UNKNOWN;
  if (node->kind == EIDOS_UI_EXTENSION) {
    if (node->extension.keyboard_state) return node->extension.keyboard_state(node->extension.context);
    if (node->extension.update == control_update) return EIDOS_KEYBOARD_NAVIGATION;
    return EIDOS_KEYBOARD_UNKNOWN;
  }
  return EIDOS_KEYBOARD_NAVIGATION;
}
typedef struct { GtkWidget *origin; uint32_t owner, state; GArray *scopes; } ShortcutContext;
static void shortcut_context_clear(ShortcutContext *context) {
  g_clear_object(&context->origin);
  if (context->scopes) g_array_unref(context->scopes);
  memset(context,0,sizeof *context);
}
static ShortcutContext shortcuts_context(EidosShortcuts *s, GtkWidget *origin) {
  ShortcutContext result = {0};
  if (!shortcuts_active(s,origin)) return result;
  Node *node = shortcuts_owner(s,origin); if (!node) return result;
  result.owner = node->id; result.origin = g_object_ref(origin);
  result.state = shortcuts_keyboard(s,origin,node);
  if (!s->host || !shortcuts_active(s,origin) || result.state == EIDOS_KEYBOARD_UNKNOWN || result.state >= EIDOS_KEYBOARD_COMPOSING) goto invalid;
  node = shortcuts_owner(s,origin); if (!node || node->id != result.owner) goto invalid;
  result.scopes = g_array_new(FALSE,FALSE,sizeof(uint32_t));
  while (node) {
    if (!gtk_widget_get_mapped(node->widget) || !gtk_widget_is_sensitive(node->widget)) goto invalid;
    g_array_append_val(result.scopes,node->id);
    if (node->parent < 0) break;
    node = g_hash_table_lookup(s->host->nodes,GUINT_TO_POINTER((uint32_t)node->parent));
    if (!node) goto invalid;
  }
  return result;
invalid:
  shortcut_context_clear(&result); return result;
}
static ShortcutBinding shortcuts_winner(EidosShortcuts *s, const ShortcutContext *context, uint32_t kind, uint32_t key, uint32_t modifiers) {
  ShortcutBinding best = {0};
  for (guint i=0;i<context->scopes->len;i++) {
    uint32_t scope = g_array_index(context->scopes,uint32_t,i);
    GHashTableIter iter; gpointer value; g_hash_table_iter_init(&iter,s->bindings);
    while (g_hash_table_iter_next(&iter,NULL,&value)) {
      ShortcutBinding b = *(ShortcutBinding *)value;
      if (b.scope == scope && b.kind == kind && b.key == key && b.modifiers == modifiers && b.enabled &&
          (b.editing || context->state != EIDOS_KEYBOARD_TEXT_INPUT) && (!best.id || b.id < best.id)) best = b;
    }
    if (best.id) break;
  }
  return best;
}
static void shortcuts_drain(EidosShortcuts *s) {
  if (!s->host || s->draining || s->host->applying || s->host->settling || s->host->pumping) return;
  s->draining = TRUE;
  while (s->host && !g_queue_is_empty(&s->pending)) {
    ShortcutInvocation *call = g_queue_pop_head(&s->pending);
    ShortcutBinding *current = g_hash_table_lookup(s->bindings,GUINT_TO_POINTER(call->id));
    GtkWidget *origin = g_weak_ref_get(&call->origin);
    if (call->direction) {
      Node *node = shortcuts_owner(s, origin);
      if (node && node->id == call->owner && (node->navigation_keys & call->direction) &&
          shortcuts_active(s, origin) && call->epoch == s->epoch &&
          shortcuts_keyboard(s, origin, node) != EIDOS_KEYBOARD_COMPOSING) {
        int result = eidos_ui_event(s->host->app, node->id, EIDOS_NAVIGATION_KEY,
                                    (EidosBytes){0}, call->direction);
        if (s->host) { check(s->host, result); schedule(s->host); }
      }
    } else if (current && current->revision == call->revision && call->epoch == s->epoch) {
      ShortcutBinding b = *current;
      ShortcutContext context = shortcuts_context(s,origin);
      ShortcutBinding selected = {0};
      if (s->host && context.origin && context.owner == call->owner && call->epoch == s->epoch)
        selected = shortcuts_winner(s,&context,b.kind,b.key,b.modifiers);
      shortcut_context_clear(&context);
      if (s->host && selected.id == call->id && selected.revision == call->revision) {
        uint8_t bytes[16] = {1};
        for (unsigned i=0;i<4;i++) bytes[4+i] = (uint8_t)(call->id >> (8*i));
        for (unsigned i=0;i<8;i++) bytes[8+i] = (uint8_t)(call->revision >> (8*i));
        int result = eidos_ui_shortcut(s->host->app,(EidosBytes){bytes,sizeof bytes});
        if (s->host) { check(s->host,result); schedule(s->host); }
      }
    }
    g_clear_object(&origin); shortcut_invocation_free(call);
  }
  s->draining = FALSE;
}
static gboolean shortcuts_dispatch(gpointer context) {
  EidosShortcuts *s = context; GSource *source = s->source; s->source = NULL;
  if (source) g_source_unref(source);
  shortcuts_drain(s); return G_SOURCE_REMOVE;
}
static void shortcuts_schedule(EidosShortcuts *s) {
  if (!s || !s->host || s->source || g_queue_is_empty(&s->pending)) return;
  s->source = g_idle_source_new();
  g_source_set_callback(s->source,shortcuts_dispatch,shortcuts_ref(s),shortcuts_unref);
  g_source_attach(s->source,s->host->wake->context);
}
static gboolean shortcuts_match(EidosShortcuts *s, uint32_t kind, uint32_t key, uint32_t modifiers, GtkWidget *origin) {
  if (!s->host || s->host->applying || s->host->settling || g_queue_get_length(&s->pending) >= 64) return FALSE;
  ShortcutContext context = shortcuts_context(s,origin);
  ShortcutBinding b = {0};
  if (s->host && context.origin && g_queue_get_length(&s->pending) < 64)
    b = shortcuts_winner(s,&context,kind,key,modifiers);
  if (b.id) {
    ShortcutInvocation *call = g_new0(ShortcutInvocation,1);
    call->id = b.id; call->revision = b.revision; call->epoch = s->epoch; call->owner = context.owner;
    g_weak_ref_init(&call->origin,origin); g_queue_push_tail(&s->pending,call); shortcuts_schedule(s);
  }
  shortcut_context_clear(&context); return b.id != 0;
}
static gboolean shortcuts_key(GtkEventControllerKey *controller, guint keyval, guint keycode, GdkModifierType state, gpointer context) {
  EidosShortcuts *s = shortcuts_ref(context); gboolean handled = FALSE;
  if (!s->host) goto done;
  GdkModifierType allowed = GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_LOCK_MASK;
  if (state & ~allowed) goto done;
  GtkRoot *root = gtk_widget_get_root(s->host->root);
  GtkWidget *origin = root ? gtk_root_get_focus(root) : NULL;
  if (!(state & (GDK_CONTROL_MASK | GDK_SHIFT_MASK)) &&
      !s->host->applying && !s->host->settling && g_queue_get_length(&s->pending) < 64) {
    guint8 direction = keyval == GDK_KEY_Up ? 1 : keyval == GDK_KEY_Down ? 2 :
                       keyval == GDK_KEY_Left ? 4 : keyval == GDK_KEY_Right ? 8 : 0;
    Node *node = direction ? shortcuts_owner(s, origin) : NULL;
    if (node && (node->navigation_keys & direction) && shortcuts_active(s, origin)) {
      uint32_t mode = shortcuts_keyboard(s, origin, node);
      if (mode == EIDOS_KEYBOARD_NAVIGATION || mode == EIDOS_KEYBOARD_TEXT_INPUT) {
        ShortcutInvocation *call = g_new0(ShortcutInvocation, 1);
        call->direction = direction;
        call->owner = node->id;
        call->epoch = s->epoch;
        g_weak_ref_init(&call->origin, origin);
        g_queue_push_tail(&s->pending, call);
        shortcuts_schedule(s);
        handled = TRUE;
      }
      goto done;
    }
  }
  if (keyval == GDK_KEY_Escape) {
    if (!(state & (GDK_CONTROL_MASK | GDK_SHIFT_MASK))) handled = shortcuts_match(s,1,0,0,origin);
    goto done;
  }
  if (!(state & GDK_CONTROL_MASK) || (keyval >= GDK_KEY_dead_grave && keyval <= GDK_KEY_dead_greek)) goto done;
  guint base = 0;
  if (!gdk_display_translate_key(gtk_widget_get_display(s->host->root),keycode,0,
      gtk_event_controller_key_get_group(controller),&base,NULL,NULL,NULL)) goto done;
  base = gdk_keyval_to_lower(base);
  if (base == GDK_KEY_u && (state & GDK_SHIFT_MASK)) goto done;
  if (base >= 32 && base <= 126)
    handled = shortcuts_match(s,0,base,(state & GDK_SHIFT_MASK) ? 2 : 1,origin);
done:
  shortcuts_unref(s); return handled;
}
static EidosShortcuts *shortcuts_create(EidosHost *host) {
  EidosShortcuts *s = g_new0(EidosShortcuts,1); s->host = host; s->references = 1;
  s->editors = g_hash_table_new_full(g_direct_hash,g_direct_equal,NULL,shortcut_editor_free);
  shortcuts_track_tree(s,host->root);
  s->bindings = g_hash_table_new_full(g_direct_hash,g_direct_equal,NULL,g_free); g_queue_init(&s->pending);
  GHashTableIter iter; gpointer item; g_hash_table_iter_init(&iter,host->nodes);
  while (g_hash_table_iter_next(&iter,NULL,&item)) {
    Node *node = item; g_object_set_data(G_OBJECT(node->widget),"eidos-focus-owner",node);
  }
  s->controller = gtk_event_controller_key_new();
  gtk_event_controller_set_propagation_phase(s->controller,GTK_PHASE_CAPTURE);
  g_signal_connect(s->controller,"key-pressed",G_CALLBACK(shortcuts_key),s);
  gtk_widget_add_controller(host->root,s->controller);
  return s;
}
static void shortcuts_command(EidosShortcuts *s, const EidosCommand *command) {
  if (!command->id) g_error("Invalid shortcut registration");
  if (command->op == EIDOS_SHORTCUT_REMOVE) {
    if (command->text.len || command->label.len) g_error("Invalid shortcut removal");
    g_hash_table_remove(s->bindings,GUINT_TO_POINTER(command->id)); return;
  }
  if (command->index != 1 || command->parent < 0 || command->text.len != 28 || !command->text.data ||
      !command->label.data || !command->label.len || command->label.len > 256 ||
      !g_utf8_validate((const char *)command->label.data,command->label.len,NULL)) g_error("Invalid shortcut payload");
  const char *end = (const char *)command->label.data + command->label.len;
  for (const char *p=(const char *)command->label.data;p<end;p=g_utf8_next_char(p))
    if (g_unichar_iscntrl(g_utf8_get_char(p)) || g_utf8_get_char(p) == 0x2028 || g_utf8_get_char(p) == 0x2029) g_error("Invalid shortcut label");
  const uint8_t *p = command->text.data;
  ShortcutBinding b = {command->id,(uint32_t)command->parent,shortcut_integer(p+8,4),shortcut_integer(p+12,4),shortcut_integer(p+16,4),shortcut_integer(p+20,4),shortcut_integer(p+24,4),shortcut_integer(p,8)};
  gboolean character = b.kind == 0 && (b.key >= 32 && b.key <= 126 && !(b.key >= 'A' && b.key <= 'Z')) && (b.modifiers == 1 || b.modifiers == 2);
  if (!b.revision || b.enabled > 1 || b.editing > 1 || (!character && !(b.kind == 1 && !b.key && !b.modifiers)) ||
      (!g_hash_table_contains(s->bindings,GUINT_TO_POINTER(b.id)) && g_hash_table_size(s->bindings) >= 1024)) g_error("Invalid shortcut descriptor");
  ShortcutBinding *owned = g_new(ShortcutBinding,1); *owned = b;
  g_hash_table_replace(s->bindings,GUINT_TO_POINTER(b.id),owned);
}
static void shortcuts_remove_node(EidosShortcuts *s, uint32_t id) {
  if (!s) return;
  GHashTableIter iter; gpointer value; g_hash_table_iter_init(&iter,s->bindings);
  while (g_hash_table_iter_next(&iter,NULL,&value))
    if (((ShortcutBinding *)value)->scope == id) g_hash_table_iter_remove(&iter);
}
static void shortcuts_close(EidosShortcuts *s) {
  if (!s || !s->host) return;
  gtk_widget_remove_controller(s->host->root,s->controller); s->controller = NULL;
  g_hash_table_destroy(s->editors); s->editors = NULL; s->host = NULL;
  if (s->source) { g_source_destroy(s->source); g_source_unref(s->source); s->source = NULL; }
  g_queue_clear_full(&s->pending,shortcut_invocation_free); g_hash_table_destroy(s->bindings); s->bindings = NULL;
  shortcuts_unref(s);
}
