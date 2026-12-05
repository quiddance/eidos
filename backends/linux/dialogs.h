#pragma once

static void service_file_cancel(EidosServiceRequest *r);
static void service_presentation_owner_gone(gpointer data, GObject *object) {
  (void)object;
  EidosServiceRequest *r = data;
  r->presentation_owner = NULL;
  g_cancellable_cancel(r->cancel);
  if (r->prompt) service_prompt_cancel(r);
  else if (r->dialog) service_file_cancel(r);
}
static gboolean service_presentation_acquire(EidosServiceRequest *r, GtkWindow *owner) {
  if (g_object_get_data(G_OBJECT(owner), "eidos-presentation")) return FALSE;
  r->presentation_owner = owner;
  g_object_set_data(G_OBJECT(owner), "eidos-presentation", r);
  g_object_weak_ref(G_OBJECT(owner), service_presentation_owner_gone, r);
  return TRUE;
}
static void service_presentation_release(EidosServiceRequest *r) {
  if (!r->presentation_owner) return;
  GObject *owner = G_OBJECT(r->presentation_owner);
  if (g_object_get_data(owner, "eidos-presentation") == r)
    g_object_set_data(owner, "eidos-presentation", NULL);
  g_object_weak_unref(owner, service_presentation_owner_gone, r);
  r->presentation_owner = NULL;
}
static gboolean service_prompt_decode(EidosServiceRequest *r, EidosBytes input) {
  if (!input.data || input.len < 20 || input.len > 20 + 256 + 16384 + 256) return FALSE;
  size_t cursor = 0;
  const size_t limits[] = {256, 16384, 128, 128};
  uint32_t version = (uint32_t)input.data[0] | (uint32_t)input.data[1] << 8 |
    (uint32_t)input.data[2] << 16 | (uint32_t)input.data[3] << 24;
  if (version != 1) return FALSE;
  cursor = 4;
  for (unsigned i = 0; i < 4; ++i) {
    if (input.len - cursor < 4) return FALSE;
    const uint8_t *p = input.data + cursor;
    uint32_t size = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
    cursor += 4;
    if (size > limits[i] || size > input.len - cursor ||
        (!size && (i == 2 || (i == 3 && r->kind == 10))) ||
        (i == 3 && r->kind == 9 && size) ||
        memchr(input.data + cursor, 0, size) ||
        !g_utf8_validate((const char *)input.data + cursor, size, NULL)) return FALSE;
    r->prompt_text[i] = g_strndup((const char *)input.data + cursor, size);
    cursor += size;
    for (const char *c = r->prompt_text[i]; *c; c = g_utf8_next_char(c)) {
      gunichar value = g_utf8_get_char(c);
      gboolean control = value < 32 || (value >= 127 && value <= 159) || (i != 1 && (value == 0x2028 || value == 0x2029));
      if (control && !(i == 1 && (value == '\n' || value == '\t'))) return FALSE;
    }
  }
  return cursor == input.len;
}
static void service_prompt_destroy(EidosServiceRequest *r) {
  GtkWindow *dialog = r->prompt;
  r->prompt = NULL;
  service_presentation_release(r);
  if (dialog) {
    g_signal_handlers_disconnect_by_data(dialog, r);
    gtk_window_destroy(dialog);
    g_object_unref(dialog);
  }
  service_presentation_release(r);
}
static void service_prompt_response(GtkDialog *dialog, int response, gpointer data) {
  (void)dialog;
  EidosServiceRequest *r = data;
  service_prompt_destroy(r);
  uint8_t result[4] = {response == GTK_RESPONSE_ACCEPT ? 1 : 0, 0, 0, 0};
  service_result(r, EIDOS_SERVICE_OK, r->kind == 10 ? result : NULL, r->kind == 10 ? 4 : 0);
  service_request_free(r);
}
static void service_prompt_cancel(EidosServiceRequest *r) {
  service_prompt_destroy(r);
  service_request_free(r);
}
static gboolean service_prompt_begin(EidosServiceRequest *r) {
  EidosServices *s = r->services;
  GtkWindow *owner = s->window ? s->window(s->notify_context) : NULL;
  if (!owner || !gtk_window_is_active(owner)) {
    service_result(r, EIDOS_SERVICE_UNAVAILABLE, "Dialog owner unavailable", 24);
    return FALSE;
  }
  if (!service_presentation_acquire(r, owner)) {
    service_result(r, EIDOS_SERVICE_BUSY, "Window already has a presentation", 33);
    return FALSE;
  }
  // GtkMessageDialog preserves the supported GTK 4.8 baseline.
  G_GNUC_BEGIN_IGNORE_DEPRECATIONS
  GtkWidget *dialog = gtk_message_dialog_new(owner, GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
      GTK_MESSAGE_OTHER, GTK_BUTTONS_NONE, "%s", r->prompt_text[1]);
  r->prompt = GTK_WINDOW(g_object_ref_sink(dialog));
  gtk_window_set_title(r->prompt, r->prompt_text[0]);
  GtkWidget *accept = gtk_dialog_add_button(GTK_DIALOG(dialog), r->prompt_text[2], GTK_RESPONSE_ACCEPT);
  gtk_button_set_use_underline(GTK_BUTTON(accept), FALSE);
  if (r->kind == 10) {
    GtkWidget *cancel = gtk_dialog_add_button(GTK_DIALOG(dialog), r->prompt_text[3], GTK_RESPONSE_CANCEL);
    gtk_button_set_use_underline(GTK_BUTTON(cancel), FALSE);
  }
  gtk_dialog_set_default_response(GTK_DIALOG(dialog), r->kind == 10 ? GTK_RESPONSE_CANCEL : GTK_RESPONSE_ACCEPT);
  g_signal_connect(dialog, "response", G_CALLBACK(service_prompt_response), r);
  G_GNUC_END_IGNORE_DEPRECATIONS
  gtk_window_present(r->prompt);
  return TRUE;
}
