#pragma once
#include "eidos_ui.h"
#include <gtk/gtk.h>
#include <string.h>

#define LABEL_POOL_LIMIT 32
#define LABEL_POOL_BYTES 65536

typedef struct {
  GtkWidget *widget;
  GtkCssProvider *css;
  EidosAppearance appearance;
  GtkOverflow overflow;
  gboolean styled;
  gsize bytes;
} ReusableLabel;
typedef struct {
  GQueue entries;
  gsize bytes, peak_bytes;
  guint peak_count;
} LabelPool;
typedef struct {
  EidosBytes text;
  EidosAppearance appearance;
} LabelInitial;

static gboolean same_appearance(const EidosAppearance *a,
                                const EidosAppearance *b) {
  return a->mask == b->mask && a->background_rgba == b->background_rgba &&
         a->foreground_rgba == b->foreground_rgba &&
         a->border_rgba == b->border_rgba && a->font_size == b->font_size &&
         a->border_width == b->border_width &&
         a->corner_radius == b->corner_radius && a->opacity == b->opacity &&
         a->enabled == b->enabled &&
         a->android_elevation == b->android_elevation &&
         a->macos_bezel_style == b->macos_bezel_style;
}
static void reusable_label_free(ReusableLabel *label) {
  g_object_unref(label->widget);
  g_clear_object(&label->css);
  g_free(label);
}
static void label_pool_clear(LabelPool *pool) {
  ReusableLabel *label;
  while ((label = g_queue_pop_head(&pool->entries)))
    reusable_label_free(label);
  pool->bytes = 0;
}
static void label_pool_put(LabelPool *pool, GtkWidget *widget,
                           GtkCssProvider **css, EidosAppearance appearance,
                           GtkOverflow overflow, gboolean styled) {
  if (G_OBJECT_TYPE(widget) != GTK_TYPE_LABEL ||
      gtk_label_get_selectable(GTK_LABEL(widget)) ||
      gtk_label_get_use_markup(GTK_LABEL(widget)) ||
      gtk_label_get_use_underline(GTK_LABEL(widget)))
    return;
  gsize bytes = strlen(gtk_label_get_text(GTK_LABEL(widget))) + 1;
  if (bytes > LABEL_POOL_BYTES)
    return;
  while (pool->entries.length >= LABEL_POOL_LIMIT ||
         pool->bytes + bytes > LABEL_POOL_BYTES) {
    ReusableLabel *old = g_queue_pop_head(&pool->entries);
    pool->bytes -= old->bytes;
    reusable_label_free(old);
  }
  ReusableLabel *label = g_new0(ReusableLabel, 1);
  *label = (ReusableLabel){
      g_object_ref(widget), *css, appearance, overflow, styled, bytes};
  *css = NULL;
  g_queue_push_tail(&pool->entries, label);
  pool->bytes += bytes;
  pool->peak_bytes = MAX(pool->peak_bytes, pool->bytes);
  pool->peak_count = MAX(pool->peak_count, pool->entries.length);
}
static ReusableLabel *label_pool_take(LabelPool *pool, const char *text,
                                      const EidosAppearance *appearance) {
  for (GList *item = pool->entries.head; item; item = item->next) {
    ReusableLabel *label = item->data;
    if (same_appearance(&label->appearance, appearance) &&
        g_str_equal(gtk_label_get_text(GTK_LABEL(label->widget)), text)) {
      g_queue_delete_link(&pool->entries, item);
      pool->bytes -= label->bytes;
      return label;
    }
  }
  return NULL;
}
/* Initial properties are applied before first native layout, regardless of
 * command order. */
static GHashTable *label_initials(const EidosCommands *batch) {
  GHashTable *initials =
      g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, g_free);
  for (size_t i = 0; i < batch->len; i++) {
    const EidosCommand *c = &batch->data[i];
    if (c->op == EIDOS_CREATE && c->kind == EIDOS_UI_TEXT) {
      LabelInitial *initial = g_new0(LabelInitial, 1);
      initial->text = c->text;
      g_hash_table_insert(initials, GUINT_TO_POINTER(c->id), initial);
    }
  }
  for (size_t i = 0; i < batch->len; i++) {
    const EidosCommand *c = &batch->data[i];
    LabelInitial *initial =
        g_hash_table_lookup(initials, GUINT_TO_POINTER(c->id));
    if (!initial)
      continue;
    if (c->op == EIDOS_SET_TEXT)
      initial->text = c->text;
    if (c->op == EIDOS_SET_APPEARANCE)
      initial->appearance = c->appearance;
  }
  return initials;
}
