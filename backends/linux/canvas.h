#pragma once
#include "eidos_ui.h"
#include <gtk/gtk.h>
#include <math.h>
#include <string.h>
typedef struct {
  float width, height;
  EidosDrawCommand *commands;
  size_t len;
  GHashTable *text_layouts;
  PangoLayout **layouts;
} NativeDrawing;
static void drawing_clear(NativeDrawing *d) {
  for (size_t i = 0; i < d->len; i++)
    g_free((void *)d->commands[i].text.data);
  if (d->text_layouts)
    g_hash_table_destroy(d->text_layouts);
  g_free(d->layouts);
  g_free(d->commands);
  *d = (NativeDrawing){0};
}
static void drawing_set(NativeDrawing *d, const EidosDrawing *source) {
  drawing_clear(d);
  d->width = source->width;
  d->height = source->height;
  d->len = source->len;
  d->commands = g_new0(EidosDrawCommand, d->len);
  d->layouts = g_new0(PangoLayout *, d->len);
  d->text_layouts =
      g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_object_unref);
  for (size_t i = 0; i < d->len; i++) {
    d->commands[i] = source->commands[i];
    void *copy = NULL;
    if (source->commands[i].text.data && source->commands[i].text.len) {
      copy = g_malloc(source->commands[i].text.len);
      memcpy(copy, source->commands[i].text.data, source->commands[i].text.len);
    }
    d->commands[i].text.data = copy;
    if (d->commands[i].op == EIDOS_DRAW_TEXT) {
      EidosDrawCommand *c = &d->commands[i];
      const char *text = c->text.data ? (const char *)c->text.data : "";
      char *key =
          g_strdup_printf("%a:%.*s", c->args[2], (int)c->text.len, text);
      PangoLayout *layout = g_hash_table_lookup(d->text_layouts, key);
      if (!layout) {
        PangoContext *context =
            pango_font_map_create_context(pango_cairo_font_map_get_default());
        layout = pango_layout_new(context);
        g_object_unref(context);
        PangoFontDescription *font = pango_font_description_from_string("Sans");
        pango_font_description_set_absolute_size(font,
                                                 c->args[2] * PANGO_SCALE);
        pango_layout_set_font_description(layout, font);
        pango_layout_set_text(layout, text, (int)c->text.len);
        pango_font_description_free(font);
        g_hash_table_insert(d->text_layouts, key, layout);
      } else
        g_free(key);
      d->layouts[i] = layout;
    }
  }
}
static void drawing_color(cairo_t *cr, uint32_t c) {
  cairo_set_source_rgba(cr, (c >> 24) / 255., ((c >> 16) & 255) / 255.,
                        ((c >> 8) & 255) / 255., (c & 255) / 255.);
}
static void drawing_round(cairo_t *cr, const float *a) {
  double r = MIN(a[4], MIN(a[2], a[3]) / 2);
  cairo_new_sub_path(cr);
  cairo_arc(cr, a[0] + a[2] - r, a[1] + r, r, -G_PI / 2, 0);
  cairo_arc(cr, a[0] + a[2] - r, a[1] + a[3] - r, r, 0, G_PI / 2);
  cairo_arc(cr, a[0] + r, a[1] + a[3] - r, r, G_PI / 2, G_PI);
  cairo_arc(cr, a[0] + r, a[1] + r, r, G_PI, 3 * G_PI / 2);
  cairo_close_path(cr);
}
static void drawing_paint(const NativeDrawing *d, cairo_t *cr, double width,
                          double height) {
  if (d->width <= 0 || d->height <= 0 || width <= 0 || height <= 0)
    return;
  cairo_save(cr);
  cairo_set_fill_rule(cr, CAIRO_FILL_RULE_WINDING);
  double scale = MIN(width / d->width, height / d->height);
  cairo_rectangle(cr, 0, 0, width, height);
  cairo_clip(cr);
  cairo_translate(cr, (width - d->width * scale) / 2,
                  (height - d->height * scale) / 2);
  cairo_scale(cr, scale, scale);
  PangoLayout *last_layout = NULL;
  cairo_matrix_t last_matrix = {0};
  for (size_t i = 0; i < d->len; i++) {
    const EidosDrawCommand *c = &d->commands[i];
    const float *a = c->args;
    if ((c->op >= EIDOS_DRAW_FILL_RECT && c->op <= EIDOS_DRAW_STROKE_ELLIPSE) ||
        (c->op >= EIDOS_DRAW_PATH_FILL && c->op <= EIDOS_DRAW_TEXT))
      drawing_color(cr, c->color);
    switch (c->op) {
    case EIDOS_DRAW_SAVE:
      cairo_save(cr);
      break;
    case EIDOS_DRAW_RESTORE:
      cairo_restore(cr);
      break;
    case EIDOS_DRAW_TRANSFORM: {
      cairo_matrix_t m = {a[0], a[1], a[2], a[3], a[4], a[5]};
      cairo_transform(cr, &m);
      break;
    }
    case EIDOS_DRAW_CLIP_RECT:
      cairo_rectangle(cr, a[0], a[1], a[2], a[3]);
      cairo_clip(cr);
      break;
    case EIDOS_DRAW_FILL_RECT:
    case EIDOS_DRAW_STROKE_RECT:
      cairo_rectangle(cr, a[0], a[1], a[2], a[3]);
      if (c->op == EIDOS_DRAW_FILL_RECT)
        cairo_fill(cr);
      else {
        cairo_set_line_width(cr, a[4]);
        cairo_stroke(cr);
      }
      break;
    case EIDOS_DRAW_FILL_ROUND_RECT:
    case EIDOS_DRAW_STROKE_ROUND_RECT:
      drawing_round(cr, a);
      if (c->op == EIDOS_DRAW_FILL_ROUND_RECT)
        cairo_fill(cr);
      else {
        cairo_set_line_width(cr, a[5]);
        cairo_stroke(cr);
      }
      break;
    case EIDOS_DRAW_FILL_ELLIPSE:
    case EIDOS_DRAW_STROKE_ELLIPSE:
      if (a[2] <= 0 || a[3] <= 0)
        break;
      cairo_save(cr);
      cairo_translate(cr, a[0] + a[2] / 2, a[1] + a[3] / 2);
      cairo_scale(cr, a[2] / 2, a[3] / 2);
      cairo_arc(cr, 0, 0, 1, 0, 2 * G_PI);
      cairo_restore(cr);
      if (c->op == EIDOS_DRAW_FILL_ELLIPSE)
        cairo_fill(cr);
      else {
        cairo_set_line_width(cr, a[4]);
        cairo_stroke(cr);
      }
      break;
    case EIDOS_DRAW_PATH_BEGIN:
      cairo_new_path(cr);
      break;
    case EIDOS_DRAW_PATH_MOVE:
      cairo_move_to(cr, a[0], a[1]);
      break;
    case EIDOS_DRAW_PATH_LINE:
      cairo_line_to(cr, a[0], a[1]);
      break;
    case EIDOS_DRAW_PATH_QUAD: {
      double x, y;
      cairo_get_current_point(cr, &x, &y);
      cairo_curve_to(cr, x + (a[0] - x) * 2 / 3, y + (a[1] - y) * 2 / 3,
                     a[2] + (a[0] - a[2]) * 2 / 3, a[3] + (a[1] - a[3]) * 2 / 3,
                     a[2], a[3]);
      break;
    }
    case EIDOS_DRAW_PATH_CUBIC:
      cairo_curve_to(cr, a[0], a[1], a[2], a[3], a[4], a[5]);
      break;
    case EIDOS_DRAW_PATH_CLOSE:
      cairo_close_path(cr);
      break;
    case EIDOS_DRAW_PATH_FILL:
      cairo_fill(cr);
      break;
    case EIDOS_DRAW_PATH_STROKE:
      cairo_set_line_width(cr, a[0]);
      cairo_stroke(cr);
      break;
    case EIDOS_DRAW_PATH_CLIP:
      cairo_clip(cr);
      break;
    case EIDOS_DRAW_LINE:
      cairo_move_to(cr, a[0], a[1]);
      cairo_line_to(cr, a[2], a[3]);
      cairo_set_line_width(cr, a[4]);
      cairo_stroke(cr);
      break;
    case EIDOS_DRAW_TEXT: {
      PangoLayout *layout = d->layouts[i];
      cairo_matrix_t matrix;
      cairo_get_matrix(cr, &matrix);
      // Font options and target are stable within one retained-list replay.
      if (layout != last_layout ||
          memcmp(&matrix, &last_matrix, sizeof(matrix))) {
        pango_cairo_update_layout(cr, layout);
        last_layout = layout;
        last_matrix = matrix;
      }
      cairo_move_to(cr, a[0], a[1]);
      pango_cairo_show_layout(cr, layout);
      break;
    }
    }
  }
  cairo_restore(cr);
}
