#pragma once
typedef struct { uint32_t op; uint64_t token; WakeToken *origin; gboolean managed; } WindowCommand;
static GtkApplication *application_manager;
static GQueue window_commands;
static guint window_source;
static void window_attach(EidosUi *app);
static gboolean window_commands_drain(gpointer unused) {
  (void)unused;
  for(GList *entry=window_commands.head;entry;entry=entry->next) {
    WindowCommand *c=entry->data; EidosHost *host=c->origin->host;
    if(host && (host->applying || host->settling || host->pumping)) return G_SOURCE_CONTINUE;
  }
  while(!g_queue_is_empty(&window_commands)) {
    WindowCommand *c=g_queue_pop_head(&window_commands);
    if(!c->managed || !application_manager) {
      if(c->op==21) eidos_window_event(c->token,3);
      else g_warning("Window management unsupported by embedded host");
    } else if(c->op==21) {
      EidosUi *app=eidos_window_claim(c->token);
      if(app) window_attach(app);
    } else if(c->origin->host) {
      EidosHost *host=c->origin->host;
      if(eidos_ui_window_token(host->app)!=c->token) g_error("Window token owner mismatch");
      GtkRoot *root=gtk_widget_get_root(host->root);
      if(root && GTK_IS_WINDOW(root)) {
        if(c->op==23) gtk_window_destroy(GTK_WINDOW(root));
        else gtk_window_present(GTK_WINDOW(root));
      }
    }
    wake_unref(c->origin); g_free(c);
    if(application_manager) g_application_release(G_APPLICATION(application_manager));
  }
  window_source=0;
  return G_SOURCE_REMOVE;
}
static void window_command(EidosHost *host,const EidosCommand *command) {
  if(command->id || command->index!=1 || command->text.len!=8 || !command->text.data || g_queue_get_length(&window_commands)>=96)
    g_error("Invalid native window command");
  uint64_t token=0; for(unsigned i=0;i<8;++i) token|=(uint64_t)command->text.data[i]<<(8*i);
  if(command->op==21 && !token) g_error("Invalid native window token");
  WindowCommand *c=g_new0(WindowCommand,1); c->op=command->op; c->token=token;
  c->origin=wake_ref(host->wake); c->managed=host->managed;
  g_queue_push_tail(&window_commands,c);
  if(application_manager) g_application_hold(G_APPLICATION(application_manager));
  if(!window_source) {
    GSource *source=g_idle_source_new(); g_source_set_callback(source,window_commands_drain,NULL,NULL);
    window_source=g_source_attach(source,host->wake->context); g_source_unref(source);
  }
}
