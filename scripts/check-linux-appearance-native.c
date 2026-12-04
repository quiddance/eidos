#define main eidos_native_main
#include EIDOS_LINUX_MAIN
#undef main
#include <math.h>
static void settle(void) {
  gint64 end=g_get_monotonic_time()+300000;
  while(g_get_monotonic_time()<end) { while(g_main_context_iteration(NULL,FALSE)){} g_usleep(5000); }
}
static Node *find(EidosHost *host, uint32_t kind, const char *value) {
  GHashTableIter iter;gpointer item;Node *found=NULL;g_hash_table_iter_init(&iter,host->nodes);
  while(g_hash_table_iter_next(&iter,NULL,&item)) {
    Node *n=item;if(n->kind!=kind)continue;
    const char *label=kind==EIDOS_UI_TEXT?gtk_label_get_text(GTK_LABEL(n->widget)):kind==EIDOS_UI_BUTTON?gtk_button_get_label(GTK_BUTTON(n->widget)):kind==EIDOS_UI_INPUT?gtk_editable_get_text(GTK_EDITABLE(n->widget)):"";
    if((!value||g_str_equal(value,label))&&(!found||n->id<found->id))found=n;
  }
  g_assert_nonnull(found);return found;
}
static gboolean border_found, background_found;
static void inspect_render(GskRenderNode *node) {
  if(!node)return;
  switch(gsk_render_node_get_node_type(node)) {
  case GSK_CONTAINER_NODE:
    for(guint i=0;i<gsk_container_node_get_n_children(node);i++)inspect_render(gsk_container_node_get_child(node,i));break;
  case GSK_TRANSFORM_NODE:inspect_render(gsk_transform_node_get_child(node));break;
  case GSK_OPACITY_NODE:inspect_render(gsk_opacity_node_get_child(node));break;
  case GSK_CLIP_NODE:inspect_render(gsk_clip_node_get_child(node));break;
  case GSK_ROUNDED_CLIP_NODE:inspect_render(gsk_rounded_clip_node_get_child(node));break;
  case GSK_DEBUG_NODE:inspect_render(gsk_debug_node_get_child(node));break;
  case GSK_BORDER_NODE: {
    const float *widths=gsk_border_node_get_widths(node);const GskRoundedRect *outline=gsk_border_node_get_outline(node);
    const GdkRGBA *colors=gsk_border_node_get_colors(node);
    if(fabsf(widths[0]-3)<.01f && fabsf(outline->corner[0].width-9)<.01f && colors[0].red>.99f)border_found=TRUE;
    break;
  }
  case GSK_COLOR_NODE: {
    const GdkRGBA *color=gsk_color_node_get_color(node);
    if(fabsf(color->red-34.f/255)<.01f&&fabsf(color->green-68.f/255)<.01f&&fabsf(color->blue-102.f/255)<.01f)background_found=TRUE;
    break;
  }
  default:break;
  }
}
static void released(gpointer data,GObject *object){(void)object;(*(int*)data)++;}
int main(void) {
  gtk_init();EidosHost *host=g_new0(EidosHost,1);host->app=eidos_app_create();g_assert_nonnull(host->app);
  host->nodes=g_hash_table_new_full(g_direct_hash,g_direct_equal,NULL,node_free);
  char *identifier=text(eidos_ui_identifier(host->app));GtkApplication *app=gtk_application_new(identifier,G_APPLICATION_NON_UNIQUE);g_free(identifier);
  g_assert(g_application_register(G_APPLICATION(app),NULL,NULL));activate(app,host);GtkWindow *window=gtk_application_get_windows(app)->data;settle();
  Node *label=find(host,EIDOS_UI_TEXT,"Tasks"),*button=find(host,EIDOS_UI_BUTTON,"Add task"),*draft=find(host,EIDOS_UI_INPUT,"");
  EidosUiSize original=measure(host,label->id,-1,-1);GdkRGBA original_color;gtk_style_context_get_color(gtk_widget_get_style_context(label->widget),&original_color);
  GtkOverflow original_overflow=gtk_widget_get_overflow(label->widget);
  EidosAppearance style={.mask=255,.background_rgba=0x224466ff,.foreground_rgba=0xfefdfcff,.border_rgba=0xff4400ff,.font_size=28,.border_width=3,.corner_radius=9,.opacity=.6f,.enabled=1};
  appearance(label,&style);appearance(button,&style);check(host,eidos_ui_invalidate_measurements(host->app));layout(host);settle();
  g_assert_cmpfloat(measure(host,label->id,-1,-1).height,>,original.height);
  g_assert_cmpfloat(fabs(gtk_widget_get_opacity(label->widget)-.6),<,.01);
  g_assert_true(gtk_widget_get_sensitive(button->widget));g_assert_cmpint(gtk_widget_get_overflow(label->widget),==,GTK_OVERFLOW_HIDDEN);
  GdkRGBA color;gtk_style_context_get_color(gtk_widget_get_style_context(label->widget),&color);g_assert_cmpfloat(fabs(color.red-254.f/255),<,.01);
  GtkBorder border;gtk_style_context_get_border(gtk_widget_get_style_context(label->widget),&border);g_assert_cmpint(border.top,==,3);
  settle();
  g_print("root %d x %d label %d x %d mapped=%d frame=%f,%f\n",gtk_widget_get_width(host->root),gtk_widget_get_height(host->root),gtk_widget_get_width(label->widget),gtk_widget_get_height(label->widget),gtk_widget_get_mapped(label->widget),label->frame.width,label->frame.height);
  GtkSnapshot *snapshot=gtk_snapshot_new();gtk_widget_snapshot_child(gtk_widget_get_parent(label->widget),label->widget,snapshot);
  GskRenderNode *render=gtk_snapshot_free_to_node(snapshot);g_assert_nonnull(render);inspect_render(render);gsk_render_node_unref(render);
  g_assert_true(border_found);g_assert_true(background_found);
  GtkCssProvider *provider=label->css;
  for(int i=0;i<100;i++){EidosAppearance reset={0};appearance(label,&reset);appearance(label,&style);g_assert_true(label->css==provider);}
  style.enabled=0;appearance(button,&style);g_assert_false(gtk_widget_get_sensitive(button->widget));
  EidosAppearance reset={0};appearance(label,&reset);appearance(button,&reset);check(host,eidos_ui_invalidate_measurements(host->app));layout(host);settle();
  g_assert_true(gtk_widget_get_sensitive(button->widget));g_assert_cmpfloat(gtk_widget_get_opacity(label->widget),==,1);
  g_assert_cmpint(gtk_widget_get_overflow(label->widget),==,original_overflow);
  gtk_style_context_get_color(gtk_widget_get_style_context(label->widget),&color);g_assert_true(gdk_rgba_equal(&color,&original_color));
  g_assert_cmpfloat(measure(host,label->id,-1,-1).height,==,original.height);
  gtk_editable_set_text(GTK_EDITABLE(draft->widget),"Styled native action");g_signal_emit_by_name(button->widget,"clicked");find(host,EIDOS_UI_TEXT,"4 remaining");
  int finalized=0;g_object_weak_ref(G_OBJECT(label->css),released,&finalized);g_object_weak_ref(G_OBJECT(button->css),released,&finalized);
  gtk_window_destroy(window);settle();g_object_unref(app);g_assert_cmpint(finalized,==,2);
  g_print("PASS: GTK native color/font/border/radius render nodes, opacity/enabled/reset, button action, CSS provider lifetime\n");return 0;
}
