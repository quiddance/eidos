#pragma once
#include "controls.h"

typedef struct { guint32 start, end, flags, rgba; } EditorRun;
typedef struct {
  guint64 revision, serial;
  guint32 flags, start, end, marked_start, marked_end;
  char *text;
  GArray *runs;
} EditorDocument;
static guint32 editor_utf16(const char *text, const char *end) {
  guint32 n = 0;
  while (*text && (!end || text < end)) { n += g_utf8_get_char(text) > 0xffff ? 2 : 1; text = g_utf8_next_char(text); }
  return n;
}
static int editor_offset(const char *text, guint32 offset) {
  guint32 n = 0; int chars = 0;
  for (const char *p = text;; p = g_utf8_next_char(p), chars++) {
    if (n == offset) return chars;
    if (!*p || n > offset) return -1;
    n += g_utf8_get_char(p) > 0xffff ? 2 : 1;
  }
}
static void editor_document_clear(EditorDocument *d) { g_free(d->text); if (d->runs) g_array_unref(d->runs); memset(d, 0, sizeof(*d)); }
static gboolean editor_parse(EidosBytes bytes, EditorDocument *d) {
  memset(d, 0, sizeof(*d));
  ControlReader r = {bytes.data, bytes.len, 0, bytes.data && bytes.len >= 44 && bytes.len <= 1048576};
  d->revision = control_integer(&r, 8); d->serial = control_integer(&r, 8);
  d->flags = control_integer(&r, 4); d->start = control_integer(&r, 4); d->end = control_integer(&r, 4);
  d->marked_start = control_integer(&r, 4); d->marked_end = control_integer(&r, 4);
  guint32 length = control_integer(&r, 4), count = control_integer(&r, 4);
  d->text = control_text(&r, length, 1048576, FALSE);
  if (!r.valid || !d->revision || d->serial || d->flags > 1 || count > 4096 || !d->text || strchr(d->text, '\r')) goto invalid;
  if (d->start > d->end || editor_offset(d->text, d->start) < 0 || editor_offset(d->text, d->end) < 0) goto invalid;
  if (d->marked_start != UINT32_MAX || d->marked_end != UINT32_MAX) {
    if (d->marked_start > d->marked_end || editor_offset(d->text, d->marked_start) < 0 || editor_offset(d->text, d->marked_end) < 0) goto invalid;
  }
  d->runs = g_array_new(FALSE, FALSE, sizeof(EditorRun));
  guint32 end = 0;
  for (guint32 i = 0; i < count; i++) {
    EditorRun run = {control_integer(&r, 4), control_integer(&r, 4), control_integer(&r, 4), control_integer(&r, 4)};
    if (!r.valid || run.start < end || run.start >= run.end || run.flags > 31 || (!(run.flags & 16) && run.rgba) || editor_offset(d->text, run.start) < 0 || editor_offset(d->text, run.end) < 0) goto invalid;
    g_array_append_val(d->runs, run); end = run.end;
  }
  if (!r.valid || r.offset != r.size) goto invalid;
  return TRUE;
invalid: editor_document_clear(d); return FALSE;
}
typedef struct {
  GtkWidget *view;
  GtkTextBuffer *buffer;
  EidosNativeEmit emit;
  void *context;
  guint64 revision, serial;
  gboolean updating;
  char *preedit;
  GPtrArray *tags;
  GArray *readonly_runs;
  GSource *pending;
  GBytes *last, *stable;
} NativeEditor;
static guint32 editor_iter16(GtkTextBuffer *buffer, const GtkTextIter *iter) {
  GtkTextIter begin; gtk_text_buffer_get_start_iter(buffer, &begin);
  char *text = gtk_text_buffer_get_text(buffer, &begin, iter, TRUE);
  guint32 n = editor_utf16(text, NULL); g_free(text); return n;
}
static void editor_update(void *context, EidosBytes bytes);
static void editor_rollback(NativeEditor *e) {
  if (!e->stable) return;
  GBytes *saved = g_bytes_ref(e->stable);
  gsize size; const guint8 *bytes = g_bytes_get_data(saved, &size);
  guint64 serial = e->serial;
  e->revision = 0;
  editor_update(e, (EidosBytes){bytes, size});
  e->serial = serial;
  g_bytes_unref(saved);
  gdk_display_beep(gtk_widget_get_display(e->view));
}
static gboolean editor_deliver(gpointer data) {
  NativeEditor *e = data;
  g_source_unref(e->pending); e->pending = NULL;
  if (e->updating) return G_SOURCE_REMOVE;
  GtkTextIter begin, end, insert, bound;
  gtk_text_buffer_get_bounds(e->buffer, &begin, &end);
  char *text = gtk_text_buffer_get_text(e->buffer, &begin, &end, TRUE);
  gtk_text_buffer_get_iter_at_mark(e->buffer, &insert, gtk_text_buffer_get_insert(e->buffer));
  gtk_text_buffer_get_iter_at_mark(e->buffer, &bound, gtk_text_buffer_get_selection_bound(e->buffer));
  guint32 caret = editor_iter16(e->buffer, &insert), anchor = editor_iter16(e->buffer, &bound);
  GArray *runs = g_array_new(FALSE, FALSE, sizeof(EditorRun));
  GtkTextIter at = begin;
  while (gtk_text_iter_compare(&at, &end) < 0) {
    GtkTextIter next = at; gtk_text_iter_forward_to_tag_toggle(&next, NULL);
    if (gtk_text_iter_compare(&next, &end) > 0) next = end;
    EditorRun run = {editor_iter16(e->buffer, &at), editor_iter16(e->buffer, &next), 0, 0};
    GSList *tags = gtk_text_iter_get_tags(&at);
    for (GSList *p = tags; p; p = p->next) {
      gboolean set = FALSE, strike = FALSE;
      int weight = 0, style = 0, underline = 0;
      g_object_get(p->data, "weight-set", &set, "weight", &weight, NULL);
      if (set) run.flags = (run.flags & ~1u) | (weight >= PANGO_WEIGHT_BOLD ? 1 : 0);
      g_object_get(p->data, "style-set", &set, "style", &style, NULL);
      if (set) run.flags = (run.flags & ~2u) | (style != PANGO_STYLE_NORMAL ? 2 : 0);
      g_object_get(p->data, "underline-set", &set, "underline", &underline, NULL);
      if (set) run.flags = (run.flags & ~4u) | (underline != PANGO_UNDERLINE_NONE ? 4 : 0);
      g_object_get(p->data, "strikethrough-set", &set, "strikethrough", &strike, NULL);
      if (set) run.flags = (run.flags & ~8u) | (strike ? 8 : 0);
      g_object_get(p->data, "foreground-set", &set, NULL);
      if (set) {
        GdkRGBA *color = NULL; g_object_get(p->data, "foreground-rgba", &color, NULL);
        if (color) { run.flags |= 16; run.rgba = ((guint32)lround(color->red*255)<<24) | ((guint32)lround(color->green*255)<<16) | ((guint32)lround(color->blue*255)<<8) | (guint32)lround(color->alpha*255); gdk_rgba_free(color); }
      }
    }
    g_slist_free(tags);
    if (run.flags) {
      EditorRun *last = runs->len ? &g_array_index(runs, EditorRun, runs->len-1) : NULL;
      if (last && last->end == run.start && last->flags == run.flags && last->rgba == run.rgba) last->end = run.end;
      else g_array_append_val(runs, run);
    }
    at = next;
  }
  if (!gtk_text_view_get_editable(GTK_TEXT_VIEW(e->view)) && e->readonly_runs) {
    g_array_set_size(runs, 0); g_array_append_vals(runs, e->readonly_runs->data, e->readonly_runs->len);
  }
  guint32 marked_start = UINT32_MAX, marked_end = UINT32_MAX;
  if (e->preedit && *e->preedit) {
    const char *where = g_utf8_offset_to_pointer(text, gtk_text_iter_get_offset(&insert));
    GString *combined = g_string_new_len(text, where - text);
    g_string_append(combined, e->preedit); g_string_append(combined, where);
    guint32 added = editor_utf16(e->preedit, NULL);
    for (guint i = 0; i < runs->len; i++) {
      EditorRun *run = &g_array_index(runs, EditorRun, i);
      if (run->start >= caret) run->start += added;
      if (run->end > caret) run->end += added;
    }
    marked_start = caret; marked_end = caret + added; caret = anchor = marked_end;
    g_free(text); text = g_string_free(combined, FALSE);
  }
  size_t length = strlen(text), total = 44 + length + 16 * runs->len;
  if (total <= 1048576 && runs->len <= 4096) {
    GByteArray *wire = g_byte_array_sized_new(total); g_byte_array_set_size(wire, total);
    control_put(wire->data, e->revision, 8); control_put(wire->data + 8, 0, 8);
    control_put(wire->data + 16, !gtk_text_view_get_editable(GTK_TEXT_VIEW(e->view)), 4);
    control_put(wire->data + 20, MIN(caret, anchor), 4); control_put(wire->data + 24, MAX(caret, anchor), 4);
    control_put(wire->data + 28, marked_start, 4); control_put(wire->data + 32, marked_end, 4);
    control_put(wire->data + 36, length, 4); control_put(wire->data + 40, runs->len, 4);
    memcpy(wire->data + 44, text, length);
    for (guint i = 0; i < runs->len; i++) {
      EditorRun run = g_array_index(runs, EditorRun, i); guint8 *p = wire->data + 44 + length + 16 * i;
      control_put(p, run.start, 4); control_put(p + 4, run.end, 4); control_put(p + 8, run.flags, 4); control_put(p + 12, run.rgba, 4);
    }
    GBytes *normalized = g_bytes_new(wire->data, wire->len);
    if (!e->last || !g_bytes_equal(e->last, normalized)) {
      g_clear_pointer(&e->last, g_bytes_unref); e->last = g_bytes_ref(normalized);
      if (marked_start == UINT32_MAX) { g_clear_pointer(&e->stable, g_bytes_unref); e->stable = g_bytes_ref(normalized); }
      control_put(wire->data + 8, ++e->serial, 8);
      e->emit(e->context, (EidosBytes){wire->data, wire->len});
    }
    g_bytes_unref(normalized); g_byte_array_unref(wire);
  } else editor_rollback(e);
  g_array_unref(runs); g_free(text); return G_SOURCE_REMOVE;
}
static void editor_schedule(NativeEditor *e) {
  if (e->updating || e->pending) return;
  e->pending = g_idle_source_new(); g_source_set_callback(e->pending, editor_deliver, e, NULL); g_source_attach(e->pending, NULL);
}
static void editor_insert(GtkTextBuffer *buffer, GtkTextIter *where, char *text, int length, gpointer data) {
  (void)where; NativeEditor *e = data;
  if (e->updating) return;
  GtkTextIter begin, end; gtk_text_buffer_get_bounds(buffer, &begin, &end);
  char *old = gtk_text_buffer_get_text(buffer, &begin, &end, TRUE);
  size_t size = strlen(old); g_free(old);
  if (length < 0 || (size_t)length > 1048576 - 44 || size > 1048576 - 44 - (size_t)length) {
    g_signal_stop_emission_by_name(buffer, "insert-text"); gdk_display_beep(gtk_widget_get_display(e->view)); return;
  }
  if (length >= 0 && memchr(text, '\r', length)) {
    g_signal_stop_emission_by_name(buffer, "insert-text");
    GString *normalized = g_string_sized_new(length);
    for (int i = 0; i < length; i++) {
      if (text[i] == '\r') { g_string_append_c(normalized, '\n'); if (i+1 < length && text[i+1] == '\n') i++; }
      else g_string_append_c(normalized, text[i]);
    }
    gtk_text_buffer_insert(buffer, where, normalized->str, normalized->len);
    g_string_free(normalized, TRUE);
  }
}
static void editor_changed(GtkTextBuffer *buffer, gpointer data) { (void)buffer; editor_schedule(data); }
static void editor_mark(GtkTextBuffer *buffer, GtkTextIter *iter, GtkTextMark *mark, gpointer data) { (void)buffer; (void)iter; (void)mark; editor_schedule(data); }
static void editor_preedit(GtkTextView *view, const char *text, gpointer data) {
  (void)view; NativeEditor *e = data; g_free(e->preedit); e->preedit = g_strdup(text); editor_schedule(e);
}
static void editor_update(void *context, EidosBytes bytes) {
  NativeEditor *e = context; EditorDocument d;
  if (bytes.data && bytes.len >= 44 && bytes.len <= 1048576) {
    guint64 revision = 0; for (guint i=0;i<8;i++) revision |= (guint64)bytes.data[i] << (i*8);
    if (revision && revision == e->revision) return;
  }
  if (!editor_parse(bytes, &d)) return;
  if (d.revision == e->revision) { editor_document_clear(&d); return; }
  e->updating = TRUE;
  gtk_text_view_reset_im_context(GTK_TEXT_VIEW(e->view)); g_clear_pointer(&e->preedit, g_free);
  GtkTextIter begin, end; gtk_text_buffer_get_bounds(e->buffer, &begin, &end);
  char *old = gtk_text_buffer_get_text(e->buffer, &begin, &end, TRUE);
  gboolean text_changed = strcmp(old, d.text) != 0, styles_changed = TRUE;
  if (e->last) {
    gsize n; const guint8 *wire = g_bytes_get_data(e->last, &n); EditorDocument previous;
    if (editor_parse((EidosBytes){wire,n}, &previous)) {
      styles_changed = previous.runs->len != d.runs->len ||
          (d.runs->len && memcmp(previous.runs->data,d.runs->data,d.runs->len*sizeof(EditorRun)));
      editor_document_clear(&previous);
    }
  }
  gtk_text_buffer_begin_user_action(e->buffer);
  if (text_changed) {
    gtk_text_buffer_delete(e->buffer, &begin, &end);
    gtk_text_buffer_insert(e->buffer, &begin, d.text, -1);
  }
  g_free(old);
  gtk_text_buffer_get_bounds(e->buffer, &begin, &end);
  if (text_changed || styles_changed) {
  gtk_text_buffer_remove_all_tags(e->buffer, &begin, &end);
  GtkTextTagTable *table = gtk_text_buffer_get_tag_table(e->buffer);
  for (guint i = 0; i < e->tags->len; i++) gtk_text_tag_table_remove(table, g_ptr_array_index(e->tags, i));
  g_ptr_array_set_size(e->tags, 0);
  for (guint i = 0; i < d.runs->len; i++) {
    EditorRun run = g_array_index(d.runs, EditorRun, i);
    GtkTextTag *tag = gtk_text_buffer_create_tag(e->buffer, NULL,
        "weight", run.flags & 1 ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL,
        "style", run.flags & 2 ? PANGO_STYLE_ITALIC : PANGO_STYLE_NORMAL,
        "underline", run.flags & 4 ? PANGO_UNDERLINE_SINGLE : PANGO_UNDERLINE_NONE,
        "strikethrough", !!(run.flags & 8), NULL);
    if (run.flags & 16) {
      GdkRGBA color = {(run.rgba>>24)/255.f, ((run.rgba>>16)&255)/255.f, ((run.rgba>>8)&255)/255.f, (run.rgba & 255)/255.f};
      g_object_set(tag, "foreground-rgba", &color, NULL);
    }
    EditorRun *style = g_new(EditorRun, 1);
    *style = run;
    g_object_set_data_full(G_OBJECT(tag), "eidos-editor-style", style, g_free);
    g_ptr_array_add(e->tags, g_object_ref(tag));
    gtk_text_buffer_get_iter_at_offset(e->buffer, &begin, editor_offset(d.text, run.start));
    gtk_text_buffer_get_iter_at_offset(e->buffer, &end, editor_offset(d.text, run.end));
    gtk_text_buffer_apply_tag(e->buffer, tag, &begin, &end);
  }
  }
  gtk_text_buffer_get_iter_at_offset(e->buffer, &begin, editor_offset(d.text, d.start));
  gtk_text_buffer_get_iter_at_offset(e->buffer, &end, editor_offset(d.text, d.end));
  gtk_text_buffer_select_range(e->buffer, &end, &begin);
  g_clear_pointer(&e->readonly_runs, g_array_unref);
  if (d.flags & 1) e->readonly_runs = g_array_ref(d.runs);
  gtk_text_view_set_editable(GTK_TEXT_VIEW(e->view), !(d.flags & 1));
  gtk_text_buffer_end_user_action(e->buffer);
  e->revision = d.revision; e->serial = 0; g_clear_pointer(&e->last, g_bytes_unref); e->last = g_bytes_new(bytes.data, bytes.len); g_clear_pointer(&e->stable, g_bytes_unref); e->stable = g_bytes_ref(e->last);
  e->updating = FALSE; editor_document_clear(&d);
}
static EidosUiSize editor_measure(void *context, float width, float height) { (void)context; return (EidosUiSize){width >= 0 ? width : 240, height >= 0 ? height : 140}; }
static gboolean editor_focus(void *context) { return gtk_widget_grab_focus(((NativeEditor *)context)->view); }
static uint32_t editor_keyboard(void *context) { NativeEditor *e = context; return e->preedit && *e->preedit ? EIDOS_KEYBOARD_COMPOSING : EIDOS_KEYBOARD_TEXT_INPUT; }
static void editor_dispose(void *context) {
  NativeEditor *e = context;
  if (e->pending) { g_source_destroy(e->pending); g_source_unref(e->pending); }
  g_signal_handlers_disconnect_by_data(e->buffer, e); g_signal_handlers_disconnect_by_data(e->view, e);
  g_clear_pointer(&e->readonly_runs, g_array_unref);
  g_ptr_array_unref(e->tags); g_clear_pointer(&e->last, g_bytes_unref); g_clear_pointer(&e->stable, g_bytes_unref); g_free(e->preedit); g_free(e);
}
static EidosNativeComponent builtin_editor(const char *label, EidosBytes properties, EidosNativeEmit emit, EidosNativeInvalidate invalidate, void *context) {
  (void)invalidate; NativeEditor *e = g_new0(NativeEditor, 1);
  e->view = gtk_text_view_new(); e->buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(e->view));
  e->emit = emit; e->context = context; e->tags = g_ptr_array_new_with_free_func(g_object_unref);
  gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(e->view), GTK_WRAP_WORD_CHAR);
  gtk_text_buffer_set_enable_undo(e->buffer, TRUE);
  gtk_accessible_update_property(GTK_ACCESSIBLE(e->view), GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
  editor_update(e, properties);
  g_signal_connect(e->buffer, "insert-text", G_CALLBACK(editor_insert), e);
  g_signal_connect(e->buffer, "changed", G_CALLBACK(editor_changed), e);
  g_signal_connect(e->buffer, "mark-set", G_CALLBACK(editor_mark), e);
  g_signal_connect(e->view, "preedit-changed", G_CALLBACK(editor_preedit), e);
  return (EidosNativeComponent){e->view, e, editor_update, editor_measure, editor_dispose, editor_focus, editor_keyboard};
}
