#define eidos_ui_shortcut fixture_shortcut_bridge
#define main eidos_native_main
#include EIDOS_LINUX_MAIN
#undef main
#undef eidos_ui_shortcut
#include <assert.h>
#include <stdio.h>
#include <gdk/x11/gdkx.h>
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <X11/extensions/XTest.h>
extern int32_t eidos_ui_shortcut(EidosUi *, EidosBytes);
static EidosHost *close_on_query, *close_on_delivery;
int32_t fixture_shortcut_bridge(EidosUi *app,EidosBytes bytes) {
  if (close_on_delivery) { EidosHost *host=close_on_delivery; close_on_delivery=NULL; eidos_host_destroy(host); return 1; }
  return eidos_ui_shortcut(app,bytes);
}
static uint32_t query_close(void *context) {
  (void)context; EidosHost *host=close_on_query; close_on_query=NULL; eidos_host_destroy(host); return EIDOS_KEYBOARD_NAVIGATION;
}
static void events(void) { for (unsigned i=0;i<200 && g_main_context_pending(NULL);i++) g_main_context_iteration(NULL,FALSE); }
static void settle(EidosHost *host) { events(); eidos_host_drain(host); events(); }
static GtkWidget *named(EidosHost *host,const char *label) {
  GHashTableIter iter; gpointer value; g_hash_table_iter_init(&iter,host->nodes);
  while (g_hash_table_iter_next(&iter,NULL,&value)) {
    GtkWidget *widget=((Node *)value)->widget;
    const char *text=GTK_IS_LABEL(widget)?gtk_label_get_text(GTK_LABEL(widget)):GTK_IS_BUTTON(widget)?gtk_button_get_label(GTK_BUTTON(widget)):GTK_IS_CHECK_BUTTON(widget)?gtk_check_button_get_label(GTK_CHECK_BUTTON(widget)):NULL;
    if (text && !strcmp(text,label)) return widget;
  }
  return NULL;
}
static void click(EidosHost *host,const char *label) {
  GtkWidget *widget=named(host,label); assert(widget);
  if (GTK_IS_CHECK_BUTTON(widget)) gtk_check_button_set_active(GTK_CHECK_BUTTON(widget),!gtk_check_button_get_active(GTK_CHECK_BUTTON(widget)));
  else g_signal_emit_by_name(widget,"clicked");
  settle(host);
}
static gboolean observed_key, observed_handled;
static guint expected_keycode;
static gboolean observe_key(GtkEventControllerKey *controller,guint keyval,guint keycode,GdkModifierType state,gpointer context) {
  EidosShortcuts *s=context;
  GdkEvent *event=gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(controller));
  guint base=0; guint group=gtk_event_controller_key_get_group(controller);
  gboolean translated=gdk_display_translate_key(gtk_widget_get_display(s->host->root),keycode,0,group,&base,NULL,NULL,NULL);
  GtkRoot *root=gtk_widget_get_root(s->host->root);
  GtkWidget *focused=root?gtk_root_get_focus(root):NULL;
  Node *owner=shortcuts_owner(s,focused);
  fprintf(stderr,"capture keyval=%u keycode=%u state=%u group=%u event=%d translated=%d base=%u active=%d focused=%s mapped=%d sensitive=%d owner=%u scopes=",
      keyval,keycode,(unsigned)state,group,event?(int)gdk_event_get_event_type(event):-1,translated,base,
      root&&GTK_IS_WINDOW(root)?gtk_window_is_active(GTK_WINDOW(root)):0,
      focused?G_OBJECT_TYPE_NAME(focused):"none",focused?gtk_widget_get_mapped(focused):0,
      focused?gtk_widget_is_sensitive(focused):0,owner?owner->id:UINT32_MAX);
  for (Node *node=owner;node;node=node->parent<0?NULL:g_hash_table_lookup(s->host->nodes,GUINT_TO_POINTER((uint32_t)node->parent))) fprintf(stderr,"%u,",node->id);
  fputc('\n',stderr);
  gboolean result=shortcuts_key(controller,keyval,keycode,state,context);
  fprintf(stderr,"capture handled=%d\n",result);
  if (keycode==expected_keycode) { observed_handled=result; observed_key=TRUE; }
  return result;
}
static gboolean key(EidosHost *host,guint keyval,GdkModifierType modifiers) {
  GdkDisplay *display=gtk_widget_get_display(host->root); assert(GDK_IS_X11_DISPLAY(display));
  GtkRoot *root=gtk_widget_get_root(host->root); assert(GTK_IS_WINDOW(root));
  Display *xdisplay=gdk_x11_display_get_xdisplay(display);
  Window window=gdk_x11_surface_get_xid(gtk_native_get_surface(GTK_NATIVE(root)));
  (void)window;
  const char *private_display=g_getenv("EIDOS_PRIVATE_X11_DISPLAY");
  const char *desktop_display=g_getenv("EIDOS_DESKTOP_DISPLAY");
  assert(private_display && desktop_display && !strcmp(DisplayString(xdisplay),private_display));
  assert(strcmp(private_display,desktop_display) && atoi(private_display+1)!=atoi(desktop_display+1));
  expected_keycode=XKeysymToKeycode(xdisplay,keyval); assert(expected_keycode);
  KeyCode control=XKeysymToKeycode(xdisplay,XK_Control_L), shift=XKeysymToKeycode(xdisplay,XK_Shift_L), alt=XKeysymToKeycode(xdisplay,XK_Alt_L);
  observed_key=FALSE; observed_handled=FALSE;
  if (modifiers&GDK_CONTROL_MASK) assert(XTestFakeKeyEvent(xdisplay,control,True,CurrentTime));
  if (modifiers&GDK_SHIFT_MASK) assert(XTestFakeKeyEvent(xdisplay,shift,True,CurrentTime));
  if (modifiers&GDK_ALT_MASK) assert(XTestFakeKeyEvent(xdisplay,alt,True,CurrentTime));
  assert(XTestFakeKeyEvent(xdisplay,expected_keycode,True,CurrentTime));
  assert(XTestFakeKeyEvent(xdisplay,expected_keycode,False,CurrentTime));
  if (modifiers&GDK_ALT_MASK) assert(XTestFakeKeyEvent(xdisplay,alt,False,CurrentTime));
  if (modifiers&GDK_SHIFT_MASK) assert(XTestFakeKeyEvent(xdisplay,shift,False,CurrentTime));
  if (modifiers&GDK_CONTROL_MASK) assert(XTestFakeKeyEvent(xdisplay,control,False,CurrentTime));
  XFlush(xdisplay);
  gint64 deadline=g_get_monotonic_time()+200000;
  while (!observed_key && g_get_monotonic_time()<deadline) {
    g_main_context_iteration(NULL,FALSE); g_usleep(1000);
  }
  fprintf(stderr,"dispatch observed=%d handled=%d keyval=%u\n",observed_key,observed_handled,keyval);
  if (!observed_key) {
    GtkWidget *focused=gtk_root_get_focus(root);
    Node *owner=shortcuts_owner(host->shortcuts,focused);
    fprintf(stderr,"context active=%d focused=%s owner=%u mapped=%d sensitive=%d bindings=%u queued=%u\n",
      gtk_window_is_active(GTK_WINDOW(root)),focused?G_OBJECT_TYPE_NAME(focused):"none",owner?owner->id:UINT32_MAX,
      focused?gtk_widget_get_mapped(focused):0,focused?gtk_widget_is_sensitive(focused):0,
      g_hash_table_size(host->shortcuts->bindings),g_queue_get_length(&host->shortcuts->pending));
  }
  return observed_handled;
}
static GtkWidget *outside;
static EidosHost *create_fixture_host(GtkWindow *window) {
  EidosHost *host=eidos_host_create(eidos_app_create(),eidos_native_registry_create()); assert(host->shortcuts);
  GtkWidget *box=gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
  gtk_widget_set_vexpand(host->root,TRUE); gtk_box_append(GTK_BOX(box),host->root);
  outside=gtk_button_new_with_label("Outside host"); gtk_box_append(GTK_BOX(box),outside);
  gtk_window_set_child(window,box);
  gtk_widget_realize(GTK_WIDGET(window));
  g_signal_handlers_disconnect_by_func(host->shortcuts->controller,G_CALLBACK(shortcuts_key),host->shortcuts);
  g_signal_connect(host->shortcuts->controller,"key-pressed",G_CALLBACK(observe_key),host->shortcuts);
  settle(host); return host;
}
int main(void) {
  const char *private_display=g_getenv("EIDOS_PRIVATE_X11_DISPLAY"), *desktop_display=g_getenv("EIDOS_DESKTOP_DISPLAY");
  assert(private_display && desktop_display && g_getenv("DISPLAY") && !strcmp(private_display,g_getenv("DISPLAY")));
  assert(private_display[0]==':' && desktop_display[0]==':' && atoi(private_display+1)!=atoi(desktop_display+1));
  gtk_init(); GtkWidget *window=gtk_window_new(); gtk_window_set_default_size(GTK_WINDOW(window),560,1000);
  EidosHost *host=create_fixture_host(GTK_WINDOW(window)); assert(!key(host,GDK_KEY_k,GDK_CONTROL_MASK));
  gtk_window_present(GTK_WINDOW(window)); events();
  Display *private_connection=gdk_x11_display_get_xdisplay(gtk_widget_get_display(window));
  Window own_xid=gdk_x11_surface_get_xid(gtk_native_get_surface(GTK_NATIVE(window)));
  XSetInputFocus(private_connection,own_xid,RevertToParent,CurrentTime); XFlush(private_connection);
  gint64 deadline=g_get_monotonic_time()+2000000;
  while (!gtk_window_is_active(GTK_WINDOW(window)) && g_get_monotonic_time()<deadline) { settle(host); g_usleep(1000); }
  if (!gtk_window_is_active(GTK_WINDOW(window))) { eidos_host_destroy(host); gtk_window_destroy(GTK_WINDOW(window)); puts("BLOCKED: owned activation refused"); return 2; }
  click(host,"Focus root target"); assert(key(host,GDK_KEY_k,GDK_CONTROL_MASK)); settle(host); assert(named(host,"Root actions: 1"));
  assert(key(host,GDK_KEY_k,GDK_CONTROL_MASK)); settle(host); assert(named(host,"Root actions: 2"));
  assert(key(host,GDK_KEY_comma,GDK_CONTROL_MASK)); settle(host); assert(named(host,"Comma actions: 1"));
  assert(!key(host,GDK_KEY_k,GDK_CONTROL_MASK|GDK_ALT_MASK));
  click(host,"Focus root editor"); assert(!key(host,GDK_KEY_k,GDK_CONTROL_MASK));
  click(host,"Allow shortcut in text input"); click(host,"Focus root editor"); assert(key(host,GDK_KEY_k,GDK_CONTROL_MASK)); settle(host); assert(named(host,"Root actions: 3"));
  GtkWidget *editor=gtk_root_get_focus(GTK_ROOT(window)); ShortcutEditor *tracking=g_hash_table_lookup(host->shortcuts->editors,editor); assert(tracking && tracking->im);
  g_signal_emit_by_name(tracking->im,"preedit-start");
  g_signal_emit_by_name(editor,"preedit-changed","");
  assert(!key(host,GDK_KEY_k,GDK_CONTROL_MASK)); assert(!key(host,GDK_KEY_Escape,0));
  g_signal_emit_by_name(tracking->im,"preedit-end");
  assert(!key(host,GDK_KEY_u,GDK_CONTROL_MASK|GDK_SHIFT_MASK));
  assert(!key(host,GDK_KEY_Escape,0)); settle(host);
  assert(tracking->state==1);
  assert(key(host,GDK_KEY_k,GDK_CONTROL_MASK));
  gtk_check_button_set_active(GTK_CHECK_BUTTON(named(host,"Use L instead of K")),TRUE); settle(host); assert(named(host,"Root actions: 3"));
  assert(!key(host,GDK_KEY_k,GDK_CONTROL_MASK)); assert(key(host,GDK_KEY_l,GDK_CONTROL_MASK)); settle(host); assert(named(host,"Root actions: 4"));
  click(host,"Focus nested editor"); assert(key(host,GDK_KEY_k,GDK_CONTROL_MASK)); settle(host); assert(named(host,"Nested actions: 1"));
  assert(key(host,GDK_KEY_Escape,0)); settle(host); assert(!named(host,"Nested actions: 1"));
  click(host,"Focus root target"); GtkWidget *origin=gtk_root_get_focus(GTK_ROOT(window)); GtkWidget *parent=gtk_widget_get_parent(origin);
  gtk_widget_set_sensitive(parent,FALSE); assert(!key(host,GDK_KEY_l,GDK_CONTROL_MASK)); gtk_widget_set_sensitive(parent,TRUE);
  assert(gtk_widget_grab_focus(outside)); assert(!key(host,GDK_KEY_l,GDK_CONTROL_MASK));
  click(host,"Focus root target");
  GtkWidget *focused=gtk_root_get_focus(GTK_ROOT(window));
  for (unsigned i=0;i<64;i++) assert(shortcuts_match(host->shortcuts,0,'l',1,focused));
  assert(!shortcuts_match(host->shortcuts,0,'l',1,focused));
  g_queue_clear_full(&host->shortcuts->pending,shortcut_invocation_free);
  assert(key(host,GDK_KEY_l,GDK_CONTROL_MASK));
  Node *owner=shortcuts_owner(host->shortcuts,focused); assert(owner && owner->parent >= 0);
  ShortcutBinding nearer={0}; GHashTableIter bindings; gpointer binding;
  g_hash_table_iter_init(&bindings,host->shortcuts->bindings);
  while (g_hash_table_iter_next(&bindings,NULL,&binding)) if (((ShortcutBinding *)binding)->key=='l') nearer=*(ShortcutBinding *)binding;
  assert(nearer.id); nearer.id=0xfffffffe; nearer.scope=(uint32_t)owner->parent;
  ShortcutBinding *inserted=g_new(ShortcutBinding,1); *inserted=nearer;
  g_hash_table_insert(host->shortcuts->bindings,GUINT_TO_POINTER(nearer.id),inserted);
  settle(host); assert(named(host,"Root actions: 4"));
  g_hash_table_remove(host->shortcuts->bindings,GUINT_TO_POINTER(nearer.id));
  Node *node=shortcuts_owner(host->shortcuts,gtk_root_get_focus(GTK_ROOT(window))); assert(node);
  node->kind=EIDOS_UI_EXTENSION; node->extension.keyboard_state=query_close;
  close_on_query=host; assert(!key(host,GDK_KEY_l,GDK_CONTROL_MASK)); assert(!close_on_query); events();
  gtk_window_set_child(GTK_WINDOW(window),NULL);
  host=create_fixture_host(GTK_WINDOW(window)); click(host,"Focus root target"); close_on_delivery=host;
  assert(key(host,GDK_KEY_k,GDK_CONTROL_MASK)); events(); assert(!close_on_delivery);
  gtk_window_destroy(GTK_WINDOW(window)); events();
  puts("PASS GTK Keyboard Lab: private-Xvfb XI2 key routing, repeats, punctuation, scopes, editing, injected empty preedit, Unicode-compose chord, stale rebind, disabled ancestor, wrong host, query-close and bridge-close");
  return 0;
}
