#pragma once
typedef struct EidosMenus EidosMenus;
typedef struct {
  uint32_t id, scope, mode, anchor;
  uint64_t revision, serial, action_serial;
  gboolean installed;
  GMenu *model;
  GSimpleActionGroup *actions;
  GtkWidget *popover;
  GWeakRef owner;
  char *prefix;
} EidosMenu;
typedef struct { uint32_t op,id,parent,index,kind; GBytes *text; } MenuCommand;
struct EidosMenus {
  EidosHost *host;
  unsigned refs;
  GHashTable *menus;
  GQueue pending;
  GSource *source;
  GtkWidget *bar;
  uint32_t bar_id;
};
typedef struct { EidosMenus *owner; uint32_t id,action; uint64_t revision; } MenuAction;
static EidosMenus *menus_ref(EidosMenus *s) { ++s->refs; return s; }
static void menus_unref(gpointer data) { EidosMenus *s=data; if (!--s->refs) g_free(s); }
static uint64_t menu_integer(const uint8_t *p,unsigned count) {
  uint64_t n=0; for(unsigned i=0;i<count;++i) n|=(uint64_t)p[i]<<(8*i); return n;
}
static void menus_schedule(EidosMenus *s);
static void menu_command_free(MenuCommand *c) { g_bytes_unref(c->text); g_free(c); }
static void menu_release(EidosMenu *menu) {
  GObject *owner=g_weak_ref_get(&menu->owner);
  if(owner) { if(g_object_get_data(owner,"eidos-presentation")==menu) g_object_set_data(owner,"eidos-presentation",NULL); g_object_unref(owner); }
  g_weak_ref_set(&menu->owner,NULL);
}
static void menu_hide(EidosMenu *menu) {
  if(menu->popover) {
    GtkWidget *popover=menu->popover; menu->popover=NULL;
    g_signal_handlers_disconnect_by_data(popover,menu);
    gtk_popover_popdown(GTK_POPOVER(popover));
    if(gtk_widget_get_parent(popover)) gtk_widget_unparent(popover);
    g_object_unref(popover);
  }
  menu_release(menu);
}
static void menu_free(gpointer data) {
  EidosMenu *menu=data; menu_hide(menu); g_weak_ref_clear(&menu->owner);
  g_object_unref(menu->model); g_object_unref(menu->actions); g_free(menu->prefix); g_free(menu);
}
static void menu_report(EidosMenus *s,uint32_t id,uint64_t revision,uint64_t serial,uint32_t event,uint32_t value) {
  if(!s->host) return;
  uint8_t bytes[32]={0}; uint64_t values[]={1,id,revision,serial,event,value};
  unsigned offsets[]={0,4,8,16,24,28}, widths[]={4,4,8,8,4,4};
  for(unsigned j=0;j<6;++j) for(unsigned i=0;i<widths[j];++i) bytes[offsets[j]+i]=(uint8_t)(values[j]>>(8*i));
  int ok=eidos_ui_menu(s->host->app,(EidosBytes){bytes,sizeof bytes});
  if(s->host) { check(s->host,ok); wake_schedule(s->host->wake); }
}
static void menu_action_free(gpointer data,GClosure *closure) { (void)closure; MenuAction *a=data; menus_unref(a->owner); g_free(a); }
static void menu_action(GSimpleAction *action,GVariant *parameter,gpointer data) {
  (void)parameter; MenuAction *a=data; EidosMenus *s=a->owner;
  if(!s->host || !g_action_get_enabled(G_ACTION(action)) || g_queue_get_length(&s->pending)>=128) return;
  MenuCommand *c=g_new0(MenuCommand,1); c->op=24; c->id=a->id; c->parent=a->action;
  EidosMenu *menu=g_hash_table_lookup(s->menus,GUINT_TO_POINTER(a->id));
  uint64_t serial=menu ? menu->serial : 0;
  uint8_t bytes[16]; for(unsigned i=0;i<8;++i) { bytes[i]=(uint8_t)(a->revision>>(8*i)); bytes[i+8]=(uint8_t)(serial>>(8*i)); }
  c->text=g_bytes_new(bytes,16); g_queue_push_tail(&s->pending,c); menus_schedule(s);
}
static EidosMenu *menu_decode(EidosMenus *s,MenuCommand *c) {
  gsize size; const uint8_t *bytes=g_bytes_get_data(c->text,&size);
  if(!c->id || c->index!=1 || c->kind>1 || size<12) g_error("Invalid native menu model");
  uint64_t revision=menu_integer(bytes,8); uint32_t count=(uint32_t)menu_integer(bytes+8,4);
  if(!revision || count>256) g_error("Invalid native menu bounds");
  EidosMenu *menu=g_new0(EidosMenu,1); menu->id=c->id; menu->scope=c->parent; menu->mode=c->kind; menu->revision=revision;
  menu->model=g_menu_new(); menu->actions=g_simple_action_group_new(); menu->prefix=g_strdup_printf("eidosmenu%u",c->id); g_weak_ref_init(&menu->owner,NULL);
  GMenu *levels[10]={menu->model}, *sections[10]={0};
  if(!menu->mode) { sections[0]=g_menu_new(); g_menu_append_section(levels[0],NULL,G_MENU_MODEL(sections[0])); } uint32_t previous_depth=0, previous_kind=0; gboolean seen[257]={0}; size_t cursor=12;
  for(uint32_t i=0;i<count;++i) {
    if(size-cursor<20) g_error("Truncated native menu");
    const uint8_t *p=bytes+cursor;
    uint32_t kind=(uint32_t)menu_integer(p,4), action=(uint32_t)menu_integer(p+4,4), depth=(uint32_t)menu_integer(p+8,4), flags=(uint32_t)menu_integer(p+12,4), length=(uint32_t)menu_integer(p+16,4); cursor+=20;
    if(kind>2 || depth>8 || length>256 || length>size-cursor || (!i && depth) ||
       (i && depth>previous_depth && (depth!=previous_depth+1 || previous_kind!=2)) ||
       (c->kind==1 && depth==0 && kind!=2) || (kind==1 ? (length||action||flags) : !length) ||
       (kind==0 && (!action||action>256||seen[action]||(flags&~7u)||((flags&4)&&!(flags&2)))) ||
       (kind==2 && (action||flags!=1)) || memchr(bytes+cursor,0,length) || !g_utf8_validate((const char *)bytes+cursor,length,NULL)) g_error("Invalid native menu record");
    char *label=g_strndup((const char *)bytes+cursor,length); cursor+=length;
    for(const char *p2=label;*p2;p2=g_utf8_next_char(p2)) { gunichar v=g_utf8_get_char(p2); if(v<32||(v>=127&&v<=159)||v==0x2028||v==0x2029) g_error("Invalid native menu label"); }
    GString *literal=g_string_new(NULL);
    for(const char *lp=label;*lp;++lp) { g_string_append_c(literal,*lp); if(*lp=='_') g_string_append_c(literal,'_'); }
    g_free(label); label=g_string_free(literal,FALSE);
    if(kind==2) {
      GMenu *sub=g_menu_new(); g_menu_append_submenu(sections[depth]?sections[depth]:levels[depth],label,G_MENU_MODEL(sub));
      if(levels[depth+1]) g_object_unref(levels[depth+1]); levels[depth+1]=sub;
      if(sections[depth+1]) g_object_unref(sections[depth+1]);
      sections[depth+1]=g_menu_new(); g_menu_append_section(sub,NULL,G_MENU_MODEL(sections[depth+1]));
    } else if(kind==1) {
      if(sections[depth]) g_object_unref(sections[depth]);
      sections[depth]=g_menu_new(); g_menu_append_section(levels[depth],NULL,G_MENU_MODEL(sections[depth]));
    } else {
      seen[action]=TRUE; char *name=g_strdup_printf("a%u",action), *detailed=g_strdup_printf("%s.%s",menu->prefix,name);
      GSimpleAction *native=(flags&2)?g_simple_action_new_stateful(name,NULL,g_variant_new_boolean((flags&4)!=0)):g_simple_action_new(name,NULL);
      g_simple_action_set_enabled(native,(flags&1)!=0);
      MenuAction *context=g_new0(MenuAction,1); context->owner=menus_ref(s); context->id=c->id; context->action=action; context->revision=revision;
      g_signal_connect_data(native,"activate",G_CALLBACK(menu_action),context,menu_action_free,0);
      g_action_map_add_action(G_ACTION_MAP(menu->actions),G_ACTION(native)); g_object_unref(native);
      g_menu_append(sections[depth]?sections[depth]:levels[depth],label,detailed); g_free(name); g_free(detailed);
    }
    previous_depth=depth; previous_kind=kind; g_free(label);
  }
  for(unsigned i=1;i<10;++i) if(levels[i]) g_object_unref(levels[i]);
  for(unsigned i=0;i<10;++i) if(sections[i]) g_object_unref(sections[i]);
  if(cursor!=size) g_error("Trailing native menu bytes");
  return menu;
}
static void menu_closed(GtkPopover *popover,gpointer data) {
  (void)popover; EidosMenu *menu=data;
  // Delivery is queued by a private action, so no Rust callback runs in GTK dispatch.
  EidosMenus *s=g_object_get_data(G_OBJECT(menu->actions),"eidos-owner");
  if(!s || !s->host) return;
  MenuCommand *c=g_new0(MenuCommand,1); c->op=25; c->id=menu->id;
  uint8_t bytes[8]; for(unsigned i=0;i<8;++i) bytes[i]=(uint8_t)(menu->serial>>(8*i));
  c->text=g_bytes_new(bytes,8);
  g_queue_push_tail(&s->pending,c); menus_schedule(s);
}
static gboolean menu_eligible(EidosMenus *s,EidosMenu *menu) {
  if(!s->host || (menu->mode && !menu->installed)) return FALSE;
  GtkRoot *root=gtk_widget_get_root(s->host->root);
  Node *scope=g_hash_table_lookup(s->host->nodes,GUINT_TO_POINTER(menu->scope));
  return root && GTK_IS_WINDOW(root) && gtk_window_is_active(GTK_WINDOW(root)) && scope &&
    gtk_widget_get_mapped(scope->widget) && gtk_widget_is_sensitive(scope->widget);
}
static gboolean menus_drain(gpointer data) {
  EidosMenus *s=data;
  if(s->host && (s->host->applying || s->host->settling || s->host->pumping)) return G_SOURCE_CONTINUE;
  GSource *source=s->source; s->source=NULL; if(source) g_source_unref(source);
  while(s->host && !g_queue_is_empty(&s->pending)) {
    MenuCommand *c=g_queue_pop_head(&s->pending); EidosMenu *menu=g_hash_table_lookup(s->menus,GUINT_TO_POINTER(c->id));
    gsize length; const uint8_t *bytes=g_bytes_get_data(c->text,&length);
    if(c->op==17) {
      if(!menu && g_hash_table_size(s->menus)>=64) g_error("Native menu registration limit");
      EidosMenu *next=menu_decode(s,c);
      if(menu) { next->action_serial=menu->action_serial; gtk_widget_insert_action_group(s->host->root,menu->prefix,NULL); if(s->bar_id==menu->id && s->bar) { if(gtk_widget_get_parent(s->bar)) gtk_box_remove(GTK_BOX(gtk_widget_get_parent(s->bar)),s->bar); g_object_unref(s->bar); s->bar=NULL; s->bar_id=0; } }
      g_hash_table_replace(s->menus,GUINT_TO_POINTER(c->id),next); menu=next;
      g_object_set_data(G_OBJECT(menu->actions),"eidos-owner",s);
      gtk_widget_insert_action_group(s->host->root,menu->prefix,G_ACTION_GROUP(menu->actions));
      if(menu->mode) {
        GtkRoot *root=gtk_widget_get_root(s->host->root);
        GtkWidget *box=s->host->managed && root && GTK_IS_WINDOW(root) ? gtk_window_get_child(GTK_WINDOW(root)) : NULL;
        if(box && !GTK_IS_BOX(box)) box=NULL;
        if(!box || s->bar) menu_report(s,menu->id,menu->revision,0,0,2);
        else { s->bar=g_object_ref_sink(gtk_popover_menu_bar_new_from_model(G_MENU_MODEL(menu->model))); s->bar_id=menu->id; menu->installed=TRUE; gtk_widget_insert_action_group(s->bar,menu->prefix,G_ACTION_GROUP(menu->actions)); gtk_box_prepend(GTK_BOX(box),s->bar); menu_report(s,c->id,menu->revision,0,0,1); }
      }
    } else if(menu && c->op==20) {
      if(length) g_error("Invalid menu removal");
      gtk_widget_insert_action_group(s->host->root,menu->prefix,NULL);
      if(s->bar_id==menu->id && s->bar) { if(gtk_widget_get_parent(s->bar)) gtk_box_remove(GTK_BOX(gtk_widget_get_parent(s->bar)),s->bar); g_object_unref(s->bar); s->bar=NULL; s->bar_id=0; }
      g_hash_table_remove(s->menus,GUINT_TO_POINTER(c->id));
    } else if(menu && c->op==24) {
      if(length==16 && menu_integer(bytes,8)==menu->revision && (menu->mode || menu_integer(bytes+8,8)==menu->serial)) {
        char *name=g_strdup_printf("a%u",c->parent); GAction *action=g_action_map_lookup_action(G_ACTION_MAP(menu->actions),name); g_free(name);
        if(action && g_action_get_enabled(action) && menu_eligible(s,menu)) {
          uint64_t serial=menu->mode?++menu->action_serial:menu->serial;
          menu_hide(menu); menu_report(s,menu->id,menu->revision,serial,1,c->parent);
        }
      }
    } else if(menu && (c->op==19 || c->op==25)) {
      if(length==8 && (c->op==19 ? menu->serial<=menu_integer(bytes,8) : menu_integer(bytes,8)==menu->serial)) { menu_hide(menu); menu_report(s,menu->id,menu->revision,c->op==19?menu_integer(bytes,8):menu->serial,0,0); }
    } else if(menu && c->op==18) {
      if(c->index!=1 || length!=16) g_error("Invalid menu presentation");
      uint64_t revision=menu_integer(bytes,8), serial=menu_integer(bytes+8,8);
      if(revision==menu->revision && serial) {
        menu_hide(menu); menu->serial=serial; menu->anchor=c->parent;
        Node *anchor=g_hash_table_lookup(s->host->nodes,GUINT_TO_POINTER(c->parent));
        GtkRoot *root=gtk_widget_get_root(s->host->root);
        if(menu->mode) menu_report(s,c->id,revision,serial,0,2);
        else if(!anchor || !root || !GTK_IS_WINDOW(root) || !gtk_window_is_active(GTK_WINDOW(root)) || !gtk_widget_get_mapped(anchor->widget) || !gtk_widget_is_sensitive(anchor->widget)) menu_report(s,c->id,revision,serial,0,3);
        else if(g_object_get_data(G_OBJECT(root),"eidos-presentation")) menu_report(s,c->id,revision,serial,0,4);
        else {
          g_object_set_data(G_OBJECT(root),"eidos-presentation",menu); g_weak_ref_set(&menu->owner,G_OBJECT(root));
          menu->popover=g_object_ref_sink(gtk_popover_menu_new_from_model(G_MENU_MODEL(menu->model)));
          gtk_widget_insert_action_group(menu->popover,menu->prefix,G_ACTION_GROUP(menu->actions));
          gtk_widget_set_parent(menu->popover,anchor->widget);
          g_signal_connect(menu->popover,"closed",G_CALLBACK(menu_closed),menu);
          gtk_popover_popup(GTK_POPOVER(menu->popover)); menu_report(s,c->id,revision,serial,0,1);
        }
      }
    }
    menu_command_free(c);
  }
  return G_SOURCE_REMOVE;
}
static void menus_schedule(EidosMenus *s) {
  if(!s->host || s->source) return;
  s->source=g_idle_source_new(); g_source_set_callback(s->source,menus_drain,menus_ref(s),menus_unref);
  g_source_attach(s->source,s->host->wake->context);
}
static EidosMenus *menus_create(EidosHost *host) {
  EidosMenus *s=g_new0(EidosMenus,1); s->host=host; s->refs=1;
  s->menus=g_hash_table_new_full(g_direct_hash,g_direct_equal,NULL,menu_free); return s;
}
static void menus_command(EidosMenus *s,const EidosCommand *command) {
  if(command->text.len>65536 || (command->text.len&&!command->text.data) || g_queue_get_length(&s->pending)>=128) g_error("Invalid menu command");
  MenuCommand *c=g_new0(MenuCommand,1); c->op=command->op; c->id=command->id; c->parent=command->parent; c->index=command->index; c->kind=command->kind; c->text=g_bytes_new(command->text.data,command->text.len);
  if(c->op==19) {
    if(command->text.len!=8) g_error("Invalid menu dismissal");
    uint64_t through=menu_integer(command->text.data,8);
    for(GList *entry=s->pending.head;entry;) {
      GList *next=entry->next; MenuCommand *pending=entry->data;
      gsize size; const uint8_t *bytes=g_bytes_get_data(pending->text,&size);
      if(pending->id==c->id && pending->op==18 && size==16 && menu_integer(bytes+8,8)<=through) {
        g_queue_delete_link(&s->pending,entry); menu_command_free(pending);
      }
      entry=next;
    }
  }
  g_queue_push_tail(&s->pending,c); menus_schedule(s);
}
static void menus_close(EidosMenus *s) {
  if(!s) return;
  if(s->source) { g_source_destroy(s->source); g_source_unref(s->source); s->source=NULL; }
  if(s->bar) { if(gtk_widget_get_parent(s->bar)) gtk_box_remove(GTK_BOX(gtk_widget_get_parent(s->bar)),s->bar); g_object_unref(s->bar); s->bar=NULL; }
  GHashTableIter iter; gpointer value; g_hash_table_iter_init(&iter,s->menus);
  while(g_hash_table_iter_next(&iter,NULL,&value)) { EidosMenu *menu=value; gtk_widget_insert_action_group(s->host->root,menu->prefix,NULL); }
  s->host=NULL;
  g_hash_table_unref(s->menus); g_queue_clear_full(&s->pending,(GDestroyNotify)menu_command_free); menus_unref(s);
}

static void menus_remove_node(EidosMenus *s,Node *node) {
  if(!s) return;
  GHashTableIter iter; gpointer value; g_hash_table_iter_init(&iter,s->menus);
  while(g_hash_table_iter_next(&iter,NULL,&value)) {
    EidosMenu *menu=value;
    if(!menu->popover) continue;
    GtkWidget *anchor=gtk_widget_get_parent(menu->popover);
    if(anchor && (anchor==node->widget || gtk_widget_is_ancestor(anchor,node->widget))) {
      menu_closed(GTK_POPOVER(menu->popover),menu); menu_hide(menu);
    }
  }
}
