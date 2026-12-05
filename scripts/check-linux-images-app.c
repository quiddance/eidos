#define main eidos_native_main
#include EIDOS_LINUX_MAIN
#undef main
#include <assert.h>
#include <stdio.h>
static GtkWidget *find_label(EidosHost *host,const char *label) {
  GHashTableIter iter;gpointer value;g_hash_table_iter_init(&iter,host->nodes);
  while(g_hash_table_iter_next(&iter,NULL,&value)) {
    GtkWidget *w=((Node *)value)->widget;
    const char *text=GTK_IS_BUTTON(w)?gtk_button_get_label(GTK_BUTTON(w)):GTK_IS_CHECK_BUTTON(w)?gtk_check_button_get_label(GTK_CHECK_BUTTON(w)):NULL;
    if(text&&!strcmp(text,label))return w;
  }
  g_error("Missing image gallery control: %s",label);return NULL;
}
static void click(EidosHost *host,const char *label) {
  GtkWidget *w=find_label(host,label);
  if(GTK_IS_CHECK_BUTTON(w))gtk_check_button_set_active(GTK_CHECK_BUTTON(w),!gtk_check_button_get_active(GTK_CHECK_BUTTON(w)));
  else g_signal_emit_by_name(w,"clicked");
  eidos_host_drain(host);
}
static void settle(EidosHost *host,guint state) {
  gint64 end=g_get_monotonic_time()+5000000;
  for(;;) {
    eidos_host_drain(host);while(g_main_context_iteration(NULL,FALSE)){}
    gboolean done=host->images->views->len==2;
    for(guint i=0;i<host->images->views->len;i++) {
      ImageView *view=g_ptr_array_index(host->images->views,i);
      if(!view->resource||view->resource->state!=state||!(view->sent&(1u<<state)))done=FALSE;
    }
    if(done) { eidos_host_drain(host);return; }
    assert(g_get_monotonic_time()<end);g_usleep(1000);
  }
}
int main(void) {
  gtk_init();EidosHost *host=eidos_host_create(eidos_app_create(),eidos_native_registry_create());
  GtkWidget *window=gtk_window_new();gtk_window_set_child(GTK_WINDOW(window),host->root);gtk_widget_realize(window);
  gtk_widget_allocate(host->root,640,720,-1,NULL);settle(host,1);
  ImageView *one=g_ptr_array_index(host->images->views,0),*two=g_ptr_array_index(host->images->views,1);
  assert(one->resource==two->resource&&g_hash_table_size(host->images->resources)==1);
  GdkTexture *texture=one->resource->texture;guint id=one->resource->id;guint64 revision=one->revision;
  click(host,"Cover");click(host,"Stretch");click(host,"Contain");
  assert(one->resource->texture==texture&&one->revision==revision&&host->images->active==NULL);
  gtk_test_accessible_assert_property(one->widget,GTK_ACCESSIBLE_PROPERTY_LABEL,"Original color study, view 1");
  click(host,"Decorative images");gtk_test_accessible_assert_state(one->widget,GTK_ACCESSIBLE_STATE_HIDDEN,TRUE);
  click(host,"Use JPEG");settle(host,1);assert(one->resource->format==2&&one->resource->id!=id);
  click(host,"Use corrupt PNG");settle(host,2);assert(one->resource->error==1);
  click(host,"Mount images");assert(host->images->views->len==0&&g_hash_table_size(host->images->resources)==0);
  click(host,"Use PNG");click(host,"Mount images");settle(host,1);
  for(unsigned i=0;i<12;i++){click(host,"Mount images");click(host,"Mount images");settle(host,1);}
  while(g_main_context_iteration(NULL,FALSE)){}assert(host->wake->deliveries->len==0);
  click(host,"Mount images");click(host,"Use JPEG");
  ImagePool *pool=images_ref(host->images);g_mutex_lock(&pool->budget);click(host,"Mount images");assert(pool->active);
  assert(eidos_host_destroy(host));gtk_window_destroy(GTK_WINDOW(window));g_mutex_unlock(&pool->budget);
  gint64 end=g_get_monotonic_time()+5000000;for(;;){g_mutex_lock(&pool->lock);gboolean done=pool->active==NULL;g_mutex_unlock(&pool->lock);if(done)break;assert(g_get_monotonic_time()<end);g_usleep(1000);}images_unref(pool);
  puts("PASS real Rust GTK gallery: shared pixels, fit-only reuse, status failure/recovery, accessibility, repeated mount, active-decode host close");return 0;
}
