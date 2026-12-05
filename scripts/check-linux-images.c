#include "images.h"
#include <assert.h>
#include <stdio.h>
static gboolean can_run(void *data) { return *(gboolean *)data; }
static unsigned observations, invalidations;
static void observed(void *context, EidosBytes bytes) { (void)context; assert(bytes.len == 28); observations++; }
static void invalidated(void *context) { (void)context; invalidations++; }
static void wait_ready(ImagePool *pool, guint32 id) {
  gint64 end = g_get_monotonic_time() + 5000000;
  for (;;) {
    images_drain(pool);
    ImageResource *r = g_hash_table_lookup(pool->resources, GUINT_TO_POINTER(id));
    if (r && r->state) return;
    assert(g_get_monotonic_time() < end);
    while (g_main_context_iteration(NULL, FALSE)) {}
    g_usleep(1000);
  }
}
static GBytes *oriented(const guint8 *jpeg, gsize length, guint orientation) {
  const guint8 prefix[] = {255,216,255,225,0,34,'E','x','i','f',0,0,'I','I',42,0,8,0,0,0,1,0,18,1,3,0,1,0,0,0,0,0,0,0,0,0,0,0};
  guint8 *bytes = g_malloc(sizeof prefix + length - 2);
  memcpy(bytes, prefix, sizeof prefix); bytes[30] = orientation;
  memcpy(bytes + sizeof prefix, jpeg + 2, length - 2);
  return g_bytes_new_take(bytes, sizeof prefix + length - 2);
}
static void upload(ImagePool *p, guint id, guint format, EidosBytes bytes) {
  EidosCommand c = {0}; c.op = EIDOS_IMAGE_REGISTER; c.index = 1; c.id = id; c.kind = format; c.text = bytes; images_command(p, &c);
}
static void release(ImagePool *p, guint id) { EidosCommand c = {0}; c.op = EIDOS_IMAGE_RELEASE; c.id = id; images_command(p, &c); }
static void properties(guint8 bytes[24], guint id, guint revision, guint fit) {
  memset(bytes, 0, 24); image_put(bytes, id, 4); image_put(bytes + 4, revision, 8); image_put(bytes + 12, fit, 4); image_put(bytes + 16, 1, 4);
}
int main(int argc, char **argv) {
  assert(argc == 2); gtk_init(); gchar *jpeg = NULL; gsize length = 0; GError *error = NULL;
  assert(g_file_get_contents(argv[1], &jpeg, &length, &error));
  gboolean ready = TRUE; ImagePool *pool = images_create(g_main_context_default(), can_run, &ready);
  GBytes *base = NULL; guint width = 0, height = 0;
  for (guint turn = 1; turn <= 8; turn++) {
    GBytes *input = oriented((const guint8 *)jpeg, length, turn); gsize count; const guint8 *bytes = g_bytes_get_data(input, &count);
    upload(pool, turn, 2, (EidosBytes){bytes, count}); wait_ready(pool, turn);
    ImageResource *r = g_hash_table_lookup(pool->resources, GUINT_TO_POINTER(turn)); assert(r->state == 1);
    if (turn == 1) { base = g_bytes_ref(r->pixels); width = r->width; height = r->height; }
    const guint8 *reference = g_bytes_get_data(base, NULL), *pixels = g_bytes_get_data(r->pixels, NULL);
    assert(r->width == (turn >= 5 ? height : width) && r->height == (turn >= 5 ? width : height));
    for (guint y = 0; y < height; y++) for (guint x = 0; x < width; x++) {
      guint dx = x, dy = y;
      switch(turn) { case 2: dx=width-1-x; break; case 3: dx=width-1-x;dy=height-1-y;break; case 4:dy=height-1-y;break; case 5:dx=y;dy=x;break;case 6:dx=height-1-y;dy=x;break;case 7:dx=height-1-y;dy=width-1-x;break;case 8:dx=y;dy=width-1-x;break; }
      assert(!memcmp(reference + ((gsize)y * width + x) * 4, pixels + ((gsize)dy * r->width + dx) * 4, 4));
    }
    release(pool, turn); g_bytes_unref(input);
  }
  g_bytes_unref(base);
  upload(pool, 20, 2, (EidosBytes){(const guint8 *)jpeg, length});
  guint8 props[24]; properties(props,20,1,0);
  EidosNativeComponent one = image_create(pool,(EidosBytes){props,24},observed,invalidated,NULL);
  EidosNativeComponent two = image_create(pool,(EidosBytes){props,24},observed,invalidated,NULL);
  g_object_ref_sink(one.widget); g_object_ref_sink(two.widget);
  wait_ready(pool,20); ImageResource *r = g_hash_table_lookup(pool->resources,GUINT_TO_POINTER(20));
  GBytes *identity = r->pixels; guint count=observations; gsize decoded=pool->decoded;
  for (guint fit=0;fit<3;fit++) { properties(props,20,1,fit);one.update(one.context,(EidosBytes){props,24});images_drain(pool); }
  assert(r->pixels==identity && observations==count && pool->decoded==decoded);
  assert(gtk_accessible_get_accessible_role(GTK_ACCESSIBLE(one.widget))==GTK_ACCESSIBLE_ROLE_IMG);
  gtk_test_accessible_assert_state(one.widget, GTK_ACCESSIBLE_STATE_HIDDEN, TRUE);
  one.dispose(one.context);g_object_unref(one.widget);assert(g_hash_table_contains(pool->resources,GUINT_TO_POINTER(20)));
  two.dispose(two.context);g_object_unref(two.widget);release(pool,20);assert(pool->decoded==0 && pool->encoded==0);
  guint8 invalid[]={255,216,0,0}; upload(pool,21,2,(EidosBytes){invalid,sizeof invalid});wait_ready(pool,21);
  assert(((ImageResource *)g_hash_table_lookup(pool->resources,GUINT_TO_POINTER(21)))->error==1 && pool->decoded==0);release(pool,21);
  guint8 large[]={137,80,78,71,13,10,26,10,0,0,0,13,'I','H','D','R',0,0,32,1,0,0,0,1};
  upload(pool,22,1,(EidosBytes){large,sizeof large});wait_ready(pool,22);
  assert(((ImageResource *)g_hash_table_lookup(pool->resources,GUINT_TO_POINTER(22)))->error==3 && pool->decoded==0);release(pool,22);
  upload(pool,23,2,(EidosBytes){(const guint8 *)jpeg,length});
  /* Hold only the accounting lock: the genuine worker cannot allocate before
   * close, so cancellation/late retirement is deterministic without a test hook. */
  g_mutex_lock(&pool->budget);images_drain(pool);assert(pool->active);
  ImagePool *held=images_ref(pool);images_close(pool);g_mutex_unlock(&held->budget);
  gint64 end=g_get_monotonic_time()+5000000;
  for (;;) { g_mutex_lock(&held->lock);gboolean done=held->active==NULL;g_mutex_unlock(&held->lock);if(done)break;assert(g_get_monotonic_time()<end);g_usleep(1000); }
  images_unref(held);g_free(jpeg);
  puts("PASS GTK image snapshots: EXIF1-8, shared resource/fit reuse, bounds, accessibility, close during active decode");return 0;
}
