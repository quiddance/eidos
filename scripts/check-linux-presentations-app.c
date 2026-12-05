#define EIDOS_EXTERNAL_HOST
#include EIDOS_LINUX_MAIN
#include <assert.h>
#include <stdio.h>
#include <gdk/x11/gdkx.h>
#include <X11/Xlib.h>
#include <stdlib.h>
static void events(void) { for(unsigned i=0;i<500 && g_main_context_pending(NULL);++i) g_main_context_iteration(NULL,FALSE); }
static GtkWidget *named(EidosHost *host,const char *label) {
  GHashTableIter iter; gpointer item; g_hash_table_iter_init(&iter,host->nodes);
  while(g_hash_table_iter_next(&iter,NULL,&item)) {
    GtkWidget *w=((Node *)item)->widget;
    const char *text=GTK_IS_BUTTON(w)?gtk_button_get_label(GTK_BUTTON(w)):GTK_IS_LABEL(w)?gtk_label_get_text(GTK_LABEL(w)):GTK_IS_CHECK_BUTTON(w)?gtk_check_button_get_label(GTK_CHECK_BUTTON(w)):NULL;
    if(text && !strcmp(text,label)) return w;
  }
  return NULL;
}
static void click(EidosHost *host,const char *label) {
  GtkWidget *w=named(host,label); assert(w);
  if(GTK_IS_CHECK_BUTTON(w)) gtk_check_button_set_active(GTK_CHECK_BUTTON(w),!gtk_check_button_get_active(GTK_CHECK_BUTTON(w)));
  else g_signal_emit_by_name(w,"clicked"); events();
}
static void private_display_focus(GtkWindow *window) {
  if(!g_getenv("EIDOS_PRIVATE_DISPLAY")) return;
  const char *normal=g_getenv("EIDOS_DESKTOP_DISPLAY");
  GdkDisplay *display=gtk_widget_get_display(GTK_WIDGET(window));
  const char *name=gdk_display_get_name(display);
  const char *authority=g_getenv("XAUTHORITY");
  assert(normal && strcmp(name,normal) && authority && strstr(authority,"/xvfb-run.") && GDK_IS_X11_DISPLAY(display));
  GdkSurface *surface=gtk_native_get_surface(GTK_NATIVE(window)); assert(surface);
  Display *connection=gdk_x11_display_get_xdisplay(display);
  XSetInputFocus(connection,gdk_x11_surface_get_xid(surface),RevertToParent,CurrentTime);
  XSync(connection,False);
}
static void dialog_diagnostics(EidosHost *host,GtkWindow *window,const char *stage) {
  GtkWidget *focus=gtk_window_get_focus(window);
  fprintf(stderr,"dialog stage=%s active=%d mapped=%d focus=%s requests=%u\n",stage,
    gtk_window_is_active(window),gtk_widget_get_mapped(GTK_WIDGET(window)),focus?G_OBJECT_TYPE_NAME(focus):"none",g_hash_table_size(host->services->requests));
  GHashTableIter iter; gpointer value; g_hash_table_iter_init(&iter,host->nodes);
  while(g_hash_table_iter_next(&iter,NULL,&value)) {
    GtkWidget *widget=((Node *)value)->widget;
    if(GTK_IS_LABEL(widget)) { const char *text=gtk_label_get_text(GTK_LABEL(widget)); if(g_str_has_prefix(text,"Status:")) fprintf(stderr,"%s\n",text); }
  }
  fflush(stderr);
}
static EidosServiceRequest *active_prompt(EidosHost *host) {
  GHashTableIter iter; gpointer value; g_hash_table_iter_init(&iter,host->services->requests);
  while(g_hash_table_iter_next(&iter,NULL,&value)) if(((EidosServiceRequest *)value)->prompt) return value;
  return NULL;
}
int main(int argc,char **argv) {
  assert(argc==2); gtk_init();
  application_manager=gtk_application_new("dev.eidos.presentationfixture",G_APPLICATION_NON_UNIQUE);
  GError *error=NULL; assert(g_application_register(G_APPLICATION(application_manager),NULL,&error));
  window_attach(eidos_app_create()); events();
  GList *initial_windows=gtk_application_get_windows(application_manager); assert(initial_windows);
  GtkWindow *window=initial_windows->data; private_display_focus(window); events();
  gint64 deadline=g_get_monotonic_time()+3000000;
  while(!gtk_window_is_active(window) && g_get_monotonic_time()<deadline) { events(); g_usleep(1000); }
  if(!gtk_window_is_active(window)) { gtk_window_destroy(window); puts("BLOCKED: owned activation refused"); return 2; }
  EidosHost *host=g_object_get_data(G_OBJECT(window),"eidos"); assert(host);
  if(!strcmp(argv[1],"windows")) {
    click(host,"Open window"); GList *windows=gtk_application_get_windows(application_manager); assert(g_list_length(windows)==2);
    GtkWindow *child=windows->data==window?windows->next->data:windows->data;
    EidosHost *child_host=g_object_get_data(G_OBJECT(child),"eidos"); assert(child_host);
    for(unsigned i=0;i<500 && !named(host,"Children: [Open]");++i) events();
    assert(named(host,"Children: [Open]"));
    click(host,"Increment shared count"); assert(named(host,"Shared count: 1") && named(child_host,"Shared count: 1"));
    click(host,"Close this window"); host=NULL;
    assert(g_list_length(gtk_application_get_windows(application_manager))==1);
    click(child_host,"Increment shared count"); assert(named(child_host,"Shared count: 2"));
    click(child_host,"Open child and close this window"); child_host=NULL;
    GList *survivors=gtk_application_get_windows(application_manager); assert(g_list_length(survivors)==1);
    EidosHost *survivor=g_object_get_data(G_OBJECT(survivors->data),"eidos"); assert(named(survivor,"Shared count: 2"));
    click(survivor,"Close this window"); survivor=NULL;
    assert(!gtk_application_get_windows(application_manager));
    puts("PASS GTK Window Lab: real Rust open, shared signals, opener close and independent survivor");
  } else if(!strcmp(argv[1],"menus")) {
    assert(host->menus && host->menus->bar);
    EidosMenu *bar=g_hash_table_lookup(host->menus->menus,GUINT_TO_POINTER(host->menus->bar_id)); assert(bar);
    g_action_group_activate_action(G_ACTION_GROUP(bar->actions),"a1",NULL); events(); assert(named(host,"Action count: 1"));
    uint64_t serial=bar->action_serial; click(host,"Checked option");
    bar=g_hash_table_lookup(host->menus->menus,GUINT_TO_POINTER(host->menus->bar_id)); assert(bar->action_serial==serial);
    g_action_group_activate_action(G_ACTION_GROUP(bar->actions),"a1",NULL); events(); assert(named(host,"Action count: 2"));
    click(host,"Show anchored menu");
    EidosMenu *popup=NULL; GHashTableIter iter; gpointer value; g_hash_table_iter_init(&iter,host->menus->menus);
    while(g_hash_table_iter_next(&iter,NULL,&value)) if(!((EidosMenu *)value)->mode) popup=value;
    assert(popup && popup->popover); gtk_popover_popdown(GTK_POPOVER(popup->popover)); events(); assert(!popup->popover);
    bar=g_hash_table_lookup(host->menus->menus,GUINT_TO_POINTER(host->menus->bar_id));
    g_action_group_activate_action(G_ACTION_GROUP(bar->actions),"a1",NULL);
    assert(eidos_host_destroy(host)); host=NULL; events();
    assert(!gtk_application_get_windows(application_manager));
    puts("PASS GTK Menu Lab: native GAction routing, reactive model serial, popup dismissal and queued close");
  } else {
    click(host,"Show confirmation"); EidosServiceRequest *r=active_prompt(host); assert(r);
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    gtk_dialog_response(GTK_DIALOG(r->prompt),GTK_RESPONSE_ACCEPT); events(); assert(named(host,"Status: Confirmed"));
    dialog_diagnostics(host,window,"after-confirmation");
    private_display_focus(window); events();
    deadline=g_get_monotonic_time()+3000000;
    while(!gtk_window_is_active(window) && g_get_monotonic_time()<deadline) { events(); g_usleep(1000); }
    dialog_diagnostics(host,window,"before-alert");
    assert(gtk_window_is_active(window));
    click(host,"Show alert"); r=active_prompt(host);
    if(!r) dialog_diagnostics(host,window,"missing-alert");
    assert(r);
    gtk_dialog_response(GTK_DIALOG(r->prompt),GTK_RESPONSE_ACCEPT); events(); assert(named(host,"Status: Alert dismissed"));
    G_GNUC_END_IGNORE_DEPRECATIONS
    gtk_window_destroy(window); host=NULL; events();
    puts("PASS GTK Dialog Lab: real Rust native response injection");
  }
  eidos_windows_shutdown(); g_object_unref(application_manager); application_manager=NULL; return 0;
}
