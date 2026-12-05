#pragma once
#include "native_extensions.h"
#if !GTK_CHECK_VERSION(4, 8, 0)
#error "Eidos native images require GTK 4.8 or later"
#endif
#include <string.h>

/* All pool/view operations belong to the UI thread. The detached decoder owns
 * only its resource and pool; close never waits for a codec. */
typedef struct ImagePool ImagePool;
typedef struct ImageResource ImageResource;
typedef struct ImageView ImageView;
struct ImageResource {
  gint refs, released;
  guint32 id, format, width, height, state, error;
  gboolean accepted;
  GBytes *encoded, *pixels;
  GdkTexture *texture;
  gsize reserved;
};
struct ImageView {
  ImagePool *pool;
  GtkWidget *widget;
  ImageResource *resource;
  guint64 revision;
  guint32 fit, sent;
  EidosNativeEmit emit;
  EidosNativeInvalidate invalidate;
  void *context;
};
struct ImagePool {
  gint refs, closed;
  GMutex lock, budget;
  GMainContext *context;
  GSource *completion;
  GHashTable *resources;
  GPtrArray *views;
  GQueue queue;
  ImageResource *active;
  gboolean finished, draining;
  gsize encoded, decoded;
  guint accepted;
  gboolean (*ready)(void *);
  void *owner;
};
static guint64 image_le(const guint8 *p, guint n) {
  guint64 value = 0; for (guint i = 0; i < n; i++) value |= (guint64)p[i] << (i * 8); return value;
}
static void image_put(guint8 *p, guint64 value, guint n) {
  for (guint i = 0; i < n; i++) p[i] = (guint8)(value >> (i * 8));
}
static guint32 image_be(const guint8 *p) {
  return ((guint32)p[0] << 24) | ((guint32)p[1] << 16) | ((guint32)p[2] << 8) | p[3];
}
/* Header-only preflight: the native decoder still validates the entire image. */
static guint image_dimensions(guint format, const guint8 *p, gsize n, guint32 *w, guint32 *h) {
  if (format == 1) {
    static const guint8 signature[] = {137,80,78,71,13,10,26,10};
    if (n < 24 || memcmp(p, signature, 8) || image_be(p + 8) != 13 || memcmp(p + 12, "IHDR", 4)) return 1;
    *w = image_be(p + 16); *h = image_be(p + 20);
  } else if (format == 2) {
    if (n < 4 || p[0] != 255 || p[1] != 216) return 1;
    gsize at = 2; gboolean found = FALSE;
    while (at < n) {
      if (p[at++] != 255) return 1;
      while (at < n && p[at] == 255) at++;
      if (at == n) return 1;
      guint marker = p[at++];
      if (marker == 217 || marker == 218) break;
      if (marker == 1 || (marker >= 208 && marker <= 215)) continue;
      if (n - at < 2) return 1;
      gsize length = ((gsize)p[at] << 8) | p[at + 1];
      if (length < 2 || length > n - at) return 1;
      if (marker >= 192 && marker <= 207 && marker != 196 && marker != 200 && marker != 204) {
        if (length < 8) return 1;
        *h = ((guint32)p[at + 3] << 8) | p[at + 4];
        *w = ((guint32)p[at + 5] << 8) | p[at + 6]; found = TRUE; break;
      }
      at += length;
    }
    if (!found) return 1;
  } else return 2;
  if (!*w || !*h) return 1;
  return *w > 8192 || *h > 8192 || (guint64)*w * *h > 16777216 ? 3 : 0;
}
static ImageResource *image_resource_ref(ImageResource *r) { g_atomic_int_inc(&r->refs); return r; }
static void image_resource_unref(gpointer data) {
  ImageResource *r = data;
  if (!r || !g_atomic_int_dec_and_test(&r->refs)) return;
  g_clear_pointer(&r->encoded, g_bytes_unref); g_clear_pointer(&r->pixels, g_bytes_unref);
  g_clear_object(&r->texture); g_free(r);
}
static ImagePool *images_ref(ImagePool *p) { g_atomic_int_inc(&p->refs); return p; }
static void images_unref(gpointer data) {
  ImagePool *p = data;
  if (!g_atomic_int_dec_and_test(&p->refs)) return;
  g_hash_table_unref(p->resources); g_ptr_array_unref(p->views);
  g_main_context_unref(p->context); g_mutex_clear(&p->lock); g_mutex_clear(&p->budget); g_free(p);
}
static void images_drain(ImagePool *p);
static gboolean images_completed(gpointer data) {
  ImagePool *p = data;
  g_mutex_lock(&p->lock); GSource *source = p->completion; p->completion = NULL; g_mutex_unlock(&p->lock);
  if (source) g_source_unref(source);
  if (!g_atomic_int_get(&p->closed)) images_drain(p);
  return G_SOURCE_REMOVE;
}
typedef struct { guint width, height; gboolean invalid; } ImageSizeCheck;
static void image_size_prepared(GdkPixbufLoader *loader, gint width, gint height, gpointer data) {
  ImageSizeCheck *check = data;
  if (width <= 0 || height <= 0 || (guint)width != check->width || (guint)height != check->height) {
    check->invalid = TRUE;
    /* This signal precedes the loader's output allocation. A conflicting later
     * header must not bypass preflight and request an unreserved buffer. */
    gdk_pixbuf_loader_set_size(loader, 1, 1);
  }
}
static void image_decode(ImageResource *r) {
  GError *error = NULL;
  GdkPixbufLoader *loader = gdk_pixbuf_loader_new_with_type(r->format == 1 ? "png" : "jpeg", &error);
  if (!loader) { r->error = 5; g_clear_error(&error); return; }
  ImageSizeCheck check = {r->width, r->height, FALSE};
  g_signal_connect(loader, "size-prepared", G_CALLBACK(image_size_prepared), &check);
  gsize size; const guint8 *data = g_bytes_get_data(r->encoded, &size);
  gboolean ok = gdk_pixbuf_loader_write(loader, data, size, &error);
  if (ok) ok = gdk_pixbuf_loader_close(loader, &error);
  else gdk_pixbuf_loader_close(loader, NULL);
  GdkPixbuf *pixbuf = ok ? gdk_pixbuf_loader_get_pixbuf(loader) : NULL;
  if (check.invalid || !pixbuf || (guint)gdk_pixbuf_get_width(pixbuf) != r->width || (guint)gdk_pixbuf_get_height(pixbuf) != r->height) {
    r->error = 1; g_clear_error(&error); g_object_unref(loader); return;
  }
  const char *orientation = r->format == 2 ? gdk_pixbuf_get_option(pixbuf, "orientation") : NULL;
  guint turn = orientation && orientation[0] >= '1' && orientation[0] <= '8' && !orientation[1] ? orientation[0] - '0' : 1;
  guint w = r->width, h = r->height, ow = turn >= 5 ? h : w, oh = turn >= 5 ? w : h;
  gsize out_size = (gsize)ow * oh * 4;
  guint8 *out = g_try_malloc(out_size);
  if (!out) { r->error = 4; g_object_unref(loader); return; }
  const guint8 *src = gdk_pixbuf_read_pixels(pixbuf);
  guint stride = gdk_pixbuf_get_rowstride(pixbuf), channels = gdk_pixbuf_get_n_channels(pixbuf);
  if ((channels != 3 && channels != 4) || gdk_pixbuf_get_bits_per_sample(pixbuf) != 8 || (gsize)stride * h > (gsize)w * h * 4) {
    g_free(out); r->error = 1; g_object_unref(loader); return;
  }
  for (guint y = 0; y < h; y++) {
    if (g_atomic_int_get(&r->released)) { g_free(out); g_object_unref(loader); return; }
    for (guint x = 0; x < w; x++) {
      guint dx = x, dy = y;
      switch (turn) {
      case 2: dx = w - 1 - x; break;
      case 3: dx = w - 1 - x; dy = h - 1 - y; break;
      case 4: dy = h - 1 - y; break;
      case 5: dx = y; dy = x; break;
      case 6: dx = h - 1 - y; dy = x; break;
      case 7: dx = h - 1 - y; dy = w - 1 - x; break;
      case 8: dx = y; dy = w - 1 - x; break;
      }
      const guint8 *pixel = src + (gsize)y * stride + x * channels;
      guint8 *dest = out + ((gsize)dy * ow + dx) * 4;
      memcpy(dest, pixel, 3); dest[3] = channels == 4 ? pixel[3] : 255;
    }
  }
  r->pixels = g_bytes_new_take(out, out_size); r->width = ow; r->height = oh;
  g_object_unref(loader); g_clear_error(&error);
}
static gpointer images_worker(gpointer data) {
  ImagePool *p = data; ImageResource *r = p->active;
  if (!g_atomic_int_get(&r->released)) {
    gsize size; const guint8 *bytes = g_bytes_get_data(r->encoded, &size);
    r->error = image_dimensions(r->format, bytes, size, &r->width, &r->height);
    if (!r->error) {
      gsize reserve = (gsize)r->width * r->height * 8;
      g_mutex_lock(&p->budget);
      if (reserve > 134217728 - p->decoded) r->error = 4;
      else { r->reserved = reserve; p->decoded += reserve; }
      g_mutex_unlock(&p->budget);
    }
    if (!r->error && !g_atomic_int_get(&r->released)) image_decode(r);
  }
  g_mutex_lock(&p->lock);
  if (!g_atomic_int_get(&p->closed)) {
    p->finished = TRUE;
    p->completion = g_idle_source_new();
    g_source_set_callback(p->completion, images_completed, images_ref(p), images_unref);
    g_source_attach(p->completion, p->context);
  } else {
    /* No UI callback is needed to retire a closed host's job. */
    p->active = NULL; image_resource_unref(r);
  }
  g_mutex_unlock(&p->lock); images_unref(p); return NULL;
}
static void images_task(GTask *task, gpointer source, gpointer data, GCancellable *cancel) {
  (void)source; (void)cancel;
  g_task_set_task_data(task, NULL, NULL);
  images_worker(data);
  g_task_return_boolean(task, TRUE);
}
static ImagePool *images_create(GMainContext *context, gboolean (*ready)(void *), void *owner) {
  ImagePool *p = g_new0(ImagePool, 1); p->refs = 1; g_mutex_init(&p->lock); g_mutex_init(&p->budget);
  p->context = g_main_context_ref(context); p->ready = ready; p->owner = owner;
  p->resources = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, image_resource_unref);
  p->views = g_ptr_array_new(); g_queue_init(&p->queue); return p;
}
static void images_forget(ImagePool *p, ImageResource *r) {
  if (r->encoded) { p->encoded -= g_bytes_get_size(r->encoded); g_clear_pointer(&r->encoded, g_bytes_unref); }
  g_mutex_lock(&p->budget);
  if (r->reserved) { p->decoded -= r->reserved; r->reserved = 0; }
  g_mutex_unlock(&p->budget);
  if (r->accepted) { p->accepted--; r->accepted = FALSE; }
}
static void images_command(ImagePool *p, const EidosCommand *c) {
  if (c->op == 12) {
    if (c->text.len) g_error("Image release must have empty payload");
    ImageResource *r = g_hash_table_lookup(p->resources, GUINT_TO_POINTER(c->id));
    if (!r) return;
    g_atomic_int_set(&r->released, TRUE);
    if (r != p->active) { g_queue_remove(&p->queue, r); images_forget(p, r); }
    g_hash_table_remove(p->resources, GUINT_TO_POINTER(c->id)); return;
  }
  if (!c->id || g_hash_table_contains(p->resources, GUINT_TO_POINTER(c->id))) g_error("Invalid or duplicate image resource ID");
  ImageResource *r = g_new0(ImageResource, 1); r->refs = 1; r->id = c->id; r->format = c->kind;
  r->error = c->index != 1 ? 2 : !c->text.data || !c->text.len ? 1 : c->text.len > 16777216 ? 3 : (c->kind != 1 && c->kind != 2) ? 2 : 0;
  if (!r->error && (p->accepted >= 256 || p->queue.length >= 64 || c->text.len > 67108864 - p->encoded)) r->error = 4;
  if (!r->error) {
    guint8 *copy = g_try_malloc(c->text.len);
    if (!copy) { r->error = 4; r->state = 2; }
    else {
      memcpy(copy, c->text.data, c->text.len); r->encoded = g_bytes_new_take(copy, c->text.len); p->encoded += c->text.len;
      r->accepted = TRUE; p->accepted++; g_queue_push_tail(&p->queue, r);
    }
  } else r->state = 2;
  g_hash_table_insert(p->resources, GUINT_TO_POINTER(r->id), r);
}
static void images_notify(ImageView *v) {
  ImageResource *r = v->resource;
  if (!r || g_atomic_int_get(&r->released)) return;
  guint state = r->state;
  if (v->sent & (1u << state)) return;
  v->sent |= 1u << state;
  if (state == 1) gtk_picture_set_paintable(GTK_PICTURE(v->widget), GDK_PAINTABLE(r->texture));
  guint8 bytes[28] = {0}; image_put(bytes, r->id, 4); image_put(bytes + 4, v->revision, 8); image_put(bytes + 12, state, 4);
  if (state == 1) { image_put(bytes + 16, r->width, 4); image_put(bytes + 20, r->height, 4); }
  if (state == 2) image_put(bytes + 24, r->error, 4);
  v->emit(v->context, (EidosBytes){bytes, sizeof bytes});
  if (state != 0) v->invalidate(v->context);
}
static void images_drain(ImagePool *p) {
  if (g_atomic_int_get(&p->closed) || p->draining || !p->ready(p->owner)) return;
  p->draining = TRUE;
  g_mutex_lock(&p->lock); gboolean finished = p->finished; p->finished = FALSE; g_mutex_unlock(&p->lock);
  if (finished) {
    ImageResource *r = p->active; p->active = NULL;
    images_forget(p, r);
    if (!g_atomic_int_get(&r->released)) {
      if (r->pixels && !r->error) {
        g_mutex_lock(&p->budget);
        r->reserved = g_bytes_get_size(r->pixels); p->decoded += r->reserved;
        g_mutex_unlock(&p->budget);
        r->texture = gdk_memory_texture_new(r->width, r->height, GDK_MEMORY_R8G8B8A8, r->pixels, (gsize)r->width * 4);
        r->accepted = TRUE; p->accepted++; r->state = 1;
      } else { r->state = 2; if (!r->error) r->error = 6; }
    }
    image_resource_unref(r);
  }
  for (guint i = 0; i < p->views->len; i++) images_notify(g_ptr_array_index(p->views, i));
  while (!p->active && !g_queue_is_empty(&p->queue)) {
    ImageResource *r = g_queue_pop_head(&p->queue);
    p->active = image_resource_ref(r);
    // GTask shares GLib's worker pool. The job owns a pool reference until
    // worker retirement; no GTask UI completion retains an image or host.
    GTask *task = g_task_new(NULL, NULL, NULL, NULL);
    g_task_set_task_data(task, images_ref(p), NULL);
    g_task_run_in_thread(task, images_task);
    g_object_unref(task);
  }
  for (guint i = 0; i < p->views->len; i++) images_notify(g_ptr_array_index(p->views, i));
  p->draining = FALSE;
}
static void images_close(ImagePool *p) {
  g_mutex_lock(&p->lock); g_atomic_int_set(&p->closed, TRUE);
  if (p->completion) { g_source_destroy(p->completion); g_source_unref(p->completion); p->completion = NULL; }
  if (p->active) {
    g_atomic_int_set(&p->active->released, TRUE);
    if (p->finished) { image_resource_unref(p->active); p->active = NULL; p->finished = FALSE; }
  }
  g_mutex_unlock(&p->lock);
  g_queue_clear(&p->queue); g_hash_table_remove_all(p->resources); images_unref(p);
}
static void image_update(void *data, EidosBytes bytes) {
  ImageView *v = data;
  if (!bytes.data || bytes.len < 24 || bytes.len > 4120) g_error("Invalid image properties");
  guint32 id = image_le(bytes.data, 4), fit = image_le(bytes.data + 12, 4), flags = image_le(bytes.data + 16, 4), n = image_le(bytes.data + 20, 4);
  guint64 revision = image_le(bytes.data + 4, 8);
  if (!id || !revision || fit > 2 || flags > 1 || n != bytes.len - 24 || (flags && n) || memchr(bytes.data + 24, 0, n) || !g_utf8_validate((const char *)bytes.data + 24, n, NULL)) g_error("Invalid image properties");
  ImageResource *r = g_hash_table_lookup(v->pool->resources, GUINT_TO_POINTER(id));
  if (!r) g_error("Unknown image resource");
  if (r != v->resource || revision != v->revision) {
    image_resource_unref(v->resource); v->resource = r ? image_resource_ref(r) : NULL;
    v->revision = revision; v->sent = 0; gtk_picture_set_paintable(GTK_PICTURE(v->widget), NULL);
  }
  v->fit = fit; gtk_picture_set_content_fit(GTK_PICTURE(v->widget), fit == 0 ? GTK_CONTENT_FIT_CONTAIN : fit == 1 ? GTK_CONTENT_FIT_COVER : GTK_CONTENT_FIT_FILL);
  char *description = g_strndup((const char *)bytes.data + 24, n);
  gtk_accessible_update_state(GTK_ACCESSIBLE(v->widget), GTK_ACCESSIBLE_STATE_HIDDEN, flags != 0, -1);
  gtk_accessible_update_property(GTK_ACCESSIBLE(v->widget), GTK_ACCESSIBLE_PROPERTY_LABEL, description, -1); g_free(description);
}
static EidosUiSize image_measure(void *data, float width, float height) {
  (void)width; (void)height; ImageView *v = data; ImageResource *r = v->resource;
  return r && r->state == 1 ? (EidosUiSize){r->width, r->height} : (EidosUiSize){0, 0};
}
static void image_dispose(void *data) {
  ImageView *v = data; g_ptr_array_remove_fast(v->pool->views, v);
  image_resource_unref(v->resource); images_unref(v->pool); g_free(v);
}
static EidosNativeComponent image_create(ImagePool *pool, EidosBytes properties, EidosNativeEmit emit, EidosNativeInvalidate invalidate, void *context) {
  ImageView *v = g_new0(ImageView, 1); v->pool = images_ref(pool); v->widget = gtk_picture_new();
  gtk_picture_set_can_shrink(GTK_PICTURE(v->widget), TRUE); gtk_widget_set_overflow(v->widget, GTK_OVERFLOW_HIDDEN);
  gtk_widget_set_focusable(v->widget, FALSE); v->emit = emit; v->invalidate = invalidate; v->context = context;
  g_ptr_array_add(pool->views, v); image_update(v, properties);
  return (EidosNativeComponent){v->widget, v, image_update, image_measure, image_dispose, NULL, NULL};
}
