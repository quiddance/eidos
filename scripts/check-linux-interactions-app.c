#define _POSIX_C_SOURCE 200809L
#define EIDOS_EXTERNAL_HOST
#include EIDOS_LINUX_MAIN
#include <X11/Xlib.h>
#include <X11/extensions/XTest.h>
#include <assert.h>
#include <gdk/x11/gdkx.h>
#include <stdio.h>
static void events(void) {
  for (unsigned i = 0; i < 500 && g_main_context_pending(NULL); i++)
    g_main_context_iteration(NULL, FALSE);
}
static GtkWidget *named(EidosHost *host, const char *label) {
  GHashTableIter iter;
  gpointer item;
  g_hash_table_iter_init(&iter, host->nodes);
  while (g_hash_table_iter_next(&iter, NULL, &item)) {
    GtkWidget *w = ((Node *)item)->widget;
    const char *text = GTK_IS_BUTTON(w)  ? gtk_button_get_label(GTK_BUTTON(w))
                       : GTK_IS_LABEL(w) ? gtk_label_get_text(GTK_LABEL(w))
                       : GTK_IS_CHECK_BUTTON(w)
                           ? gtk_check_button_get_label(GTK_CHECK_BUTTON(w))
                           : NULL;
    if (text && !strcmp(text, label))
      return w;
  }
  return NULL;
}
static gboolean prefix(EidosHost *host, const char *label) {
  GHashTableIter iter;
  gpointer item;
  g_hash_table_iter_init(&iter, host->nodes);
  while (g_hash_table_iter_next(&iter, NULL, &item)) {
    GtkWidget *w = ((Node *)item)->widget;
    if (GTK_IS_LABEL(w) &&
        g_str_has_prefix(gtk_label_get_text(GTK_LABEL(w)), label))
      return TRUE;
  }
  return FALSE;
}
static void click(EidosHost *host, const char *label) {
  GtkWidget *w = named(host, label);
  assert(w);
  if (GTK_IS_CHECK_BUTTON(w))
    gtk_check_button_set_active(
        GTK_CHECK_BUTTON(w), !gtk_check_button_get_active(GTK_CHECK_BUTTON(w)));
  else
    g_signal_emit_by_name(w, "clicked");
  events();
}
static Display *connection;
static GtkWindow *fixture_window;
static void private_input_init(GtkWindow *window) {
  const char *marker = g_getenv("EIDOS_PRIVATE_DISPLAY"),
             *normal = g_getenv("EIDOS_DESKTOP_DISPLAY"),
             *authority = g_getenv("XAUTHORITY");
  GdkDisplay *display = gtk_widget_get_display(GTK_WIDGET(window));
  assert(marker && normal && strcmp(normal, gdk_display_get_name(display)) &&
         authority && strstr(authority, "/xvfb-run.") &&
         GDK_IS_X11_DISPLAY(display));
  connection = gdk_x11_display_get_xdisplay(display);
  fixture_window = window;
  GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(window));
  assert(surface);
  XSetInputFocus(connection, gdk_x11_surface_get_xid(surface), RevertToParent,
                 CurrentTime);
  XSync(connection, FALSE);
  events();
}
static void move_to(GtkWidget *widget) {
  graphene_point_t from =
                       GRAPHENE_POINT_INIT(gtk_widget_get_width(widget) / 2.f,
                                           gtk_widget_get_height(widget) / 2.f),
                   point;
  assert(gtk_widget_compute_point(widget, GTK_WIDGET(fixture_window), &from,
                                  &point));
  GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(fixture_window));
  Window child;
  int x, y;
  assert(XTranslateCoordinates(connection, gdk_x11_surface_get_xid(surface),
                               DefaultRootWindow(connection), 0, 0, &x, &y, &child));
  assert(point.x >= 0 && point.y >= 0 &&
         point.x < gtk_widget_get_width(GTK_WIDGET(fixture_window)) &&
         point.y < gtk_widget_get_height(GTK_WIDGET(fixture_window)));
  int root_x=x+(int)point.x,root_y=y+(int)point.y;
  int screen=DefaultScreen(connection),screen_width=DisplayWidth(connection,screen),screen_height=DisplayHeight(connection,screen);
  fprintf(stderr,"injection: widget=%s local=%.1f,%.1f root=%d,%d screen=%dx%d window=%dx%d\n",G_OBJECT_TYPE_NAME(widget),point.x,point.y,root_x,root_y,screen_width,screen_height,gtk_widget_get_width(GTK_WIDGET(fixture_window)),gtk_widget_get_height(GTK_WIDGET(fixture_window)));fflush(stderr);
  assert(root_x>=0&&root_y>=0&&root_x<screen_width&&root_y<screen_height);
  XTestFakeMotionEvent(connection,-1,root_x,root_y,CurrentTime);
  XSync(connection,FALSE);
  events();
  Window pointer_root,pointer_child;int actual_x,actual_y,window_x,window_y;unsigned mask;
  assert(XQueryPointer(connection,DefaultRootWindow(connection),&pointer_root,&pointer_child,&actual_x,&actual_y,&window_x,&window_y,&mask));
  fprintf(stderr,"injection actual: root=%d,%d requested=%d,%d child=%lu buttons=%u\n",actual_x,actual_y,root_x,root_y,(unsigned long)pointer_child,mask);fflush(stderr);
}
static void button(gboolean down) {
  XTestFakeButtonEvent(connection, 1, down, CurrentTime);
  XSync(connection, FALSE);
  events();
}
typedef struct {
  GtkDragSource *source;
  guint presses, motions, prepares, begins;
} DragProbe;
static gboolean probe_event(GtkEventControllerLegacy *controller,GdkEvent *event,gpointer data){
  (void)controller;DragProbe *probe=data;GdkEventType type=gdk_event_get_event_type(event);
  if(type==GDK_BUTTON_PRESS)probe->presses++;
  if(type==GDK_MOTION_NOTIFY)probe->motions++;
  return FALSE;
}
static gboolean probe_signal(GSignalInvocationHint *hint,guint count,const GValue *values,gpointer data){
  DragProbe *probe=data;
  if(count&&g_value_get_object(values)==G_OBJECT(probe->source)){
    const char *name=g_signal_name(hint->signal_id);
    if(!strcmp(name,"prepare"))probe->prepares++;
    if(!strcmp(name,"drag-begin"))probe->begins++;
  }
  return TRUE;
}
static void drag_diagnostics(GtkWidget *source,TransferSource *snapshot,DragProbe *probe,const char *stage){
  graphene_point_t center=GRAPHENE_POINT_INIT(gtk_widget_get_width(source)/2.f,gtk_widget_get_height(source)/2.f),point;
  gboolean translated=gtk_widget_compute_point(source,GTK_WIDGET(fixture_window),&center,&point);
  GtkWidget *picked=translated?gtk_widget_pick(GTK_WIDGET(fixture_window),point.x,point.y,GTK_PICK_DEFAULT):NULL;
  fprintf(stderr,"drag %s: source=%s bounds=%dx%d windowpoint=%.1f,%.1f mapped=%d sensitive=%d targetable=%d picked=%s same=%d controllerphase=%d attached=%d provider=%d retired=%d presses=%u motions=%u prepare=%u begin=%u dragging=%d\n",stage,G_OBJECT_TYPE_NAME(source),gtk_widget_get_width(source),gtk_widget_get_height(source),translated?point.x:-1.,translated?point.y:-1.,gtk_widget_get_mapped(source),gtk_widget_is_sensitive(source),gtk_widget_get_can_target(source),picked?G_OBJECT_TYPE_NAME(picked):"none",picked==source,gtk_event_controller_get_propagation_phase(GTK_EVENT_CONTROLLER(probe->source)),gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(probe->source))==source,snapshot->provider!=NULL,snapshot->retired,probe->presses,probe->motions,probe->prepares,probe->begins,snapshot->dragging);
  Window query_root,query_child;int actual_x,actual_y,local_x,local_y;unsigned mask;
  if(XQueryPointer(connection,DefaultRootWindow(connection),&query_root,&query_child,&actual_x,&actual_y,&local_x,&local_y,&mask))
    fprintf(stderr,"drag %s actual pointer: root=%d,%d child=%lu buttons=%u\n",stage,actual_x,actual_y,(unsigned long)query_child,mask);
  GtkGestureSingle *single = GTK_GESTURE_SINGLE(probe->source);
  GdkEventSequence *sequence = gtk_gesture_single_get_current_sequence(single);
  int threshold = 0;
  g_object_get(gtk_widget_get_settings(source), "gtk-dnd-drag-threshold", &threshold, NULL);
  fprintf(stderr, "drag %s recognizer: threshold=%d button=%u current=%u touch_only=%d exclusive=%d recognized=%d handles=%d state=%d\n",
          stage, threshold, gtk_gesture_single_get_button(single),
          gtk_gesture_single_get_current_button(single), gtk_gesture_single_get_touch_only(single),
          gtk_gesture_single_get_exclusive(single), gtk_gesture_is_recognized(GTK_GESTURE(single)),
          gtk_gesture_handles_sequence(GTK_GESTURE(single), sequence),
          gtk_gesture_get_sequence_state(GTK_GESTURE(single), sequence));
  fflush(stderr);
}
static TransferSource *begin_drag(TransferHub *hub, GtkWidget *source) {
  GHashTableIter iter;gpointer value;g_hash_table_iter_init(&iter,hub->sources);
  assert(g_hash_table_iter_next(&iter,NULL,&value));TransferSource *snapshot=transfer_source_ref(value);
  DragProbe probe={0};probe.source=g_object_ref(snapshot->controller);
  GtkEventController *observer=gtk_event_controller_legacy_new();g_object_ref(observer);
  gtk_event_controller_set_propagation_phase(observer,GTK_PHASE_CAPTURE);g_signal_connect(observer,"event",G_CALLBACK(probe_event),&probe);gtk_widget_add_controller(GTK_WIDGET(fixture_window),observer);
  guint prepare_id=g_signal_lookup("prepare",GTK_TYPE_DRAG_SOURCE),begin_id=g_signal_lookup("drag-begin",GTK_TYPE_DRAG_SOURCE);
  GSignalQuery prepare_query={0},begin_query={0};g_signal_query(prepare_id,&prepare_query);g_signal_query(begin_id,&begin_query);
  assert(!(prepare_query.signal_flags&G_SIGNAL_NO_HOOKS)&&!(begin_query.signal_flags&G_SIGNAL_NO_HOOKS));
  gulong prepare_hook=g_signal_add_emission_hook(prepare_id,0,probe_signal,&probe,NULL),begin_hook=g_signal_add_emission_hook(begin_id,0,probe_signal,&probe,NULL);
  gint64 settle_deadline = g_get_monotonic_time() + 2000000;
  gint64 stable_since = g_get_monotonic_time();
  int width = -1, height = -1;
  while (g_get_monotonic_time() < settle_deadline) {
    events();
    int next_width = gtk_widget_get_width(source), next_height = gtk_widget_get_height(source);
    if (next_width != width || next_height != height) {
      width = next_width; height = next_height; stable_since = g_get_monotonic_time();
    }
    if (width > 0 && height > 0 && g_get_monotonic_time() - stable_since >= 200000) break;
    g_usleep(1000);
  }
  assert(g_get_monotonic_time() - stable_since >= 200000);
  assert(prepare_hook&&begin_hook);drag_diagnostics(source,snapshot,&probe,"before");
  move_to(source);button(TRUE);
  gint64 pressed_deadline=g_get_monotonic_time()+500000;
  while(!probe.presses&&g_get_monotonic_time()<pressed_deadline){events();g_usleep(1000);}
  drag_diagnostics(source,snapshot,&probe,"after press");
  assert(probe.presses);
  // GTK 4.22 DragSource requires a motion after its 100ms minimum hold timer.
  gint64 held_until = g_get_monotonic_time() + 150000;
  while (g_get_monotonic_time() < held_until) { events(); g_usleep(1000); }
  int threshold = 0;
  g_object_get(gtk_widget_get_settings(source), "gtk-dnd-drag-threshold", &threshold, NULL);
  assert(threshold >= 0 && threshold < gtk_widget_get_width(source) / 2 - 4);
  int distance = threshold + 4;
  assert(gtk_drag_check_threshold(source, width / 2, height / 2,
                                  width / 2 + distance, height / 2));
  XTestFakeRelativeMotionEvent(connection,distance,0,CurrentTime);XSync(connection,FALSE);
  gint64 until=g_get_monotonic_time()+3000000;
  while(!snapshot->dragging&&g_get_monotonic_time()<until){events();g_usleep(1000);}
  drag_diagnostics(source,snapshot,&probe,"after threshold motion");
  g_signal_remove_emission_hook(prepare_id,prepare_hook);g_signal_remove_emission_hook(begin_id,begin_hook);
  g_signal_handlers_disconnect_by_data(observer,&probe);gtk_widget_remove_controller(GTK_WIDGET(fixture_window),observer);g_object_unref(observer);g_object_unref(probe.source);
  assert(snapshot->dragging);return snapshot;
}
typedef struct {
  GtkDropTargetAsync *controller;
  guint accept, enter, motion, drop, finished, cancelled;
} DropProbe;
static gboolean drop_probe_signal(GSignalInvocationHint *hint, guint count,
                                  const GValue *values, gpointer data) {
  DropProbe *probe = data;
  if (count && g_value_get_object(values) == G_OBJECT(probe->controller)) {
    const char *name = g_signal_name(hint->signal_id);
    if (!strcmp(name, "accept")) probe->accept++;
    if (!strcmp(name, "drag-enter")) probe->enter++;
    if (!strcmp(name, "drag-motion")) probe->motion++;
    if (!strcmp(name, "drop")) probe->drop++;
    fprintf(stderr, "drop native signal: %s\n", name);
    fflush(stderr);
  }
  return TRUE;
}
static void drop_probe_finished(GdkDrag *drag, gpointer data) {
  DropProbe *probe = data;
  probe->finished++;
  fprintf(stderr, "drop finished: selected=%u\n", gdk_drag_get_selected_action(drag));
}
static void drop_probe_cancelled(GdkDrag *drag, GdkDragCancelReason reason, gpointer data) {
  (void)drag;
  DropProbe *probe = data;
  probe->cancelled++;
  fprintf(stderr, "drop cancelled: reason=%d\n", reason);
}
static void end_drag(TransferSource *snapshot, GtkWidget *target) {
  GHashTableIter iter;
  gpointer value;
  TransferTarget *native = NULL;
  g_hash_table_iter_init(&iter, snapshot->hub->targets);
  while (g_hash_table_iter_next(&iter, NULL, &value))
    if (((TransferTarget *)value)->widget == target) native = value;
  assert(native && snapshot->drag);
  DropProbe probe = {0};
  probe.controller = g_object_ref(native->controller);
  GdkDrag *drag = g_object_ref(snapshot->drag);
  const char *names[] = {"accept", "drag-enter", "drag-motion", "drop"};
  guint signals[4];
  gulong hooks[4];
  for (guint i = 0; i < 4; i++) {
    signals[i] = g_signal_lookup(names[i], GTK_TYPE_DROP_TARGET_ASYNC);
    GSignalQuery query = {0};
    g_signal_query(signals[i], &query);
    assert(signals[i] && !(query.signal_flags & G_SIGNAL_NO_HOOKS));
    hooks[i] = g_signal_add_emission_hook(signals[i], 0, drop_probe_signal, &probe, NULL);
    assert(hooks[i]);
  }
  g_signal_connect(drag, "dnd-finished", G_CALLBACK(drop_probe_finished), &probe);
  g_signal_connect(drag, "cancel", G_CALLBACK(drop_probe_cancelled), &probe);
  move_to(target);
  XTestFakeRelativeMotionEvent(connection, 1, 0, CurrentTime);
  XSync(connection, FALSE);
  gint64 until = g_get_monotonic_time() + 3000000;
  while (snapshot->dragging && g_get_monotonic_time() < until &&
         (gdk_drag_get_selected_action(drag) != GDK_ACTION_COPY ||
          !(probe.enter || probe.motion))) {
    events();
    g_usleep(1000);
  }
  gboolean negotiated = snapshot->dragging &&
      gdk_drag_get_selected_action(drag) == GDK_ACTION_COPY && (probe.enter || probe.motion);
  fprintf(stderr, "drop before release: selected=%u accept=%u enter=%u motion=%u retired_source=%d negotiated=%d\n",
          gdk_drag_get_selected_action(drag), probe.accept, probe.enter, probe.motion,
          snapshot->retired, negotiated);
  button(FALSE);
  until = g_get_monotonic_time() + 5000000;
  while (snapshot->dragging && g_get_monotonic_time() < until) {
    events();
    g_usleep(1000);
  }
  fprintf(stderr, "drop terminal: dragging=%d drop=%u finished=%u cancelled=%u success=%d loads=%u queued=%u\n",
          snapshot->dragging, probe.drop, probe.finished, probe.cancelled,
          snapshot->successful, snapshot->hub->loads, g_queue_get_length(&snapshot->hub->events));
  fflush(stderr);
  for (guint i = 0; i < 4; i++) g_signal_remove_emission_hook(signals[i], hooks[i]);
  g_signal_handlers_disconnect_by_data(drag, &probe);
  g_object_unref(drag);
  g_object_unref(probe.controller);
  assert(negotiated && !snapshot->dragging && probe.drop && probe.finished && !probe.cancelled);
  transfer_source_unref(snapshot);
}
static void wait_prefix(EidosHost *host, const char *text) {
  gint64 until = g_get_monotonic_time() + 5000000;
  while (!prefix(host, text) && g_get_monotonic_time() < until) {
    events();
    g_usleep(1000);
  }
  if (!prefix(host, text)) {
    GHashTableIter iter;
    gpointer item;
    g_hash_table_iter_init(&iter, host->nodes);
    while (g_hash_table_iter_next(&iter, NULL, &item)) {
      GtkWidget *widget = ((Node *)item)->widget;
      if (GTK_IS_LABEL(widget))
        fprintf(stderr, "Rust label: %s\n", gtk_label_get_text(GTK_LABEL(widget)));
    }
    fflush(stderr);
  }
  assert(prefix(host, text));
}
int main(int argc, char **argv) {
  assert(argc == 2);
  gtk_init();
  application_manager = gtk_application_new("dev.eidos.interactionfixture",
                                            G_APPLICATION_NON_UNIQUE);
  GError *error = NULL;
  assert(
      g_application_register(G_APPLICATION(application_manager), NULL, &error));
  window_attach(eidos_app_create());
  events();
  GtkWindow *window = gtk_application_get_windows(application_manager)->data;
  gtk_window_set_default_size(window, 760, 1000);
  events();
  private_input_init(window);
  EidosHost *host = g_object_get_data(G_OBJECT(window), "eidos");
  assert(host);
  if (!strcmp(argv[1], "interactions")) {
    assert(host->interactions);
    GHashTableIter iter;
    gpointer value;
    g_hash_table_iter_init(&iter, host->interactions->canvases);
    assert(g_hash_table_iter_next(&iter, NULL, &value));
    InteractionCanvas *c = value;
    move_to(c->widget);
    // GTK can omit the pointer position on native wheel events.
    XTestFakeButtonEvent(connection, 5, TRUE, CurrentTime);
    XTestFakeButtonEvent(connection, 5, FALSE, CurrentTime);
    XSync(connection, FALSE);
    wait_prefix(host, "Pointer: Mouse Wheel");
    button(TRUE);
    wait_prefix(host, "Active contacts: 1");
    button(FALSE);
    wait_prefix(host, "Active contacts: 0");
    GtkGesture *zoom = NULL, *pan = NULL, *hold = NULL;
    for (guint i = 0; i < c->controllers->len; i++) {
      gpointer controller = g_ptr_array_index(c->controllers, i);
      if (GTK_IS_GESTURE_ZOOM(controller))
        zoom = controller;
      if (GTK_IS_GESTURE_DRAG(controller))
        pan = controller;
      if (GTK_IS_GESTURE_LONG_PRESS(controller))
        hold = controller;
    }
    assert(zoom && pan && hold);
    interaction_pointer(c, NULL, 0, 101, 200, 130, 0, 0);
    interaction_pointer(c, NULL, 0, 102, 220, 130, 0, 0);
    events();
    wait_prefix(host, "Active contacts: 2");
    for (unsigned i = 0; i < 1000; i++) {
      interaction_pointer(c, NULL, 1, 101, 200 + i % 20, 130, 0, 0);
      interaction_pointer(c, NULL, 1, 102, 220 + i % 20, 130, 0, 0);
    }
    assert(c->owner->events.length <= 256);
    events();
    assert(named(host, "Active contacts: 2"));
    for (unsigned i = 0; i < 600; i++)
      interaction_pointer(c, NULL, 6, 0, 200, 130, 0, 1);
    assert(c->owner->events.length <= 256);
    events();
    wait_prefix(host, "Active contacts: 0");
    // Exercise native signal delegates; no physical multi-touch claim.
    g_signal_emit_by_name(hold, "begin", NULL);
    assert(!c->gestures[3]);
    g_signal_emit_by_name(hold, "end", NULL);
    assert(!c->gestures[3]);
    g_signal_emit_by_name(zoom, "begin", NULL);
    g_signal_emit_by_name(zoom, "scale-changed", 1.5);
    g_signal_emit_by_name(zoom, "end", NULL);
    assert(c->scale == 1.5);
    events();
    wait_prefix(host, "Last gesture: Gesture {");
    g_signal_emit_by_name(pan, "begin", NULL);
    g_signal_emit_by_name(pan, "drag-update", 12., 8.);
    g_signal_emit_by_name(pan, "end", NULL);
    assert(c->pan_x == 12 && c->pan_y == 8);
    events();
    EidosInteractions *owner = interactions_ref(host->interactions);
    click(host, "Canvas mounted");
    assert(g_hash_table_size(owner->canvases) == 0);
    gtk_window_destroy(window);
    events();
    assert(!owner->host);
    interactions_unref(owner);
    puts("PASS GTK Interaction Lab: real private-display mouse, native gesture "
         "delegates, cumulative end, removal and close; touch hardware not "
         "exercised");
  } else {
    assert(!strcmp(argv[1], "transfers") && host->transfers);
    TransferHub *hub = transfer_hub_ref(host->transfers);
    assert(g_hash_table_size(hub->sources) == 1 &&
           g_hash_table_size(hub->targets) == 1);
    GtkWidget *source = named(host, "Drag this labeled surface"),
              *target = named(host, "Drop text or files here");
    assert(source && target);
    GHashTableIter target_iter;
    gpointer target_value;
    g_hash_table_iter_init(&target_iter, hub->targets);
    assert(g_hash_table_iter_next(&target_iter, NULL, &target_value));
    assert(((TransferTarget *)target_value)->max_bytes == TRANSFER_LIMIT);
    TransferSource *snapshot = begin_drag(hub, source);
    // Replace the registration during a native session; the captured text still
    // drops.
    click(host, "Use generated file");
    assert(snapshot->retired && snapshot->dragging);
    end_drag(snapshot, target);
    wait_prefix(host, "Received ");
    gint64 until = g_get_monotonic_time() + 5000000;
    TransferSource *s = NULL;
    while (g_get_monotonic_time() < until) {
      GHashTableIter it;
      gpointer value;
      g_hash_table_iter_init(&it, hub->sources);
      if (g_hash_table_iter_next(&it, NULL, &value)) {
        s = value;
        if (s->provider)
          break;
      }
      events();
      g_usleep(1000);
    }
    assert(s && s->kind == 2 && s->provider);
    snapshot = begin_drag(hub, source);
    end_drag(snapshot, target);
    wait_prefix(host, "Received files:");
    assert(hub->leases->len <= 1);
    snapshot = begin_drag(hub, source);
    end_drag(snapshot, target);
    events();
    assert(hub->leases->len <= 1);
    click(host, "Drop target mounted");
    assert(g_hash_table_size(hub->targets) == 0);
    gtk_window_destroy(window);
    events();
    assert(!hub->host);
    until = g_get_monotonic_time() + 5000000;
    while (hub->loads && g_get_monotonic_time() < until) {
      events();
      g_usleep(1000);
    }
    assert(!hub->loads);
    transfer_hub_unref(hub);
    puts("PASS GTK Transfer Lab: real private-display native text/files drag "
         "and drop, repeated lease and target/host retirement");
  }
  g_object_unref(application_manager);
  application_manager = NULL;
  return 0;
}
