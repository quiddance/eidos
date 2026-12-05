#define main eidos_native_main
#include EIDOS_LINUX_MAIN
#undef main
#include <assert.h>
#include <stdio.h>
static gboolean has_text(EidosHost *h, const char *expected) {
  GHashTableIter iter;
  gpointer item;
  g_hash_table_iter_init(&iter, h->nodes);
  while (g_hash_table_iter_next(&iter, NULL, &item)) {
    GtkWidget *w = ((Node *)item)->widget;
    if (GTK_IS_LABEL(w) && !strcmp(gtk_label_get_text(GTK_LABEL(w)), expected))
      return TRUE;
  }
  return FALSE;
}
static gboolean set_enum(GtkSettings *s, const char *name, const char *member) {
  GParamSpec *spec = g_object_class_find_property(G_OBJECT_GET_CLASS(s), name);
  if (!spec)
    return FALSE;
  GEnumClass *type = g_type_class_ref(G_PARAM_SPEC_VALUE_TYPE(spec));
  GEnumValue *entry = g_enum_get_value_by_name(type, member);
  assert(entry);
  g_object_set(s, name, entry->value, NULL);
  g_type_class_unref(type);
  return TRUE;
}
static void settle(EidosHost *h) {
  while (g_main_context_iteration(NULL, FALSE)) {
  }
  eidos_host_drain(h);
}
int main(void) {
  gtk_init();
  EidosNativeRegistry *registry = eidos_native_registry_create();
  // eidos_host_create takes ownership of both app and registry.
  EidosHost *host = eidos_host_create(eidos_app_create(), registry);
  assert(host->environment->delivered &&
         !has_text(host, "Waiting for native preferences"));
  GtkWidget *window = gtk_window_new();
  gtk_window_set_child(GTK_WINDOW(window), host->root);
  gtk_widget_realize(window);
  gtk_widget_allocate(host->root, 560, 640, -1, NULL);
  GtkSettings *owned = g_object_ref(gtk_settings_get_default());
  gint previousColor = 0, previousMotion = 0;
  gboolean previousAnimations = TRUE;
  gboolean hasColor =
      g_object_class_find_property(G_OBJECT_GET_CLASS(owned),
                                   "gtk-interface-color-scheme") != NULL;
  gboolean hasMotion =
      g_object_class_find_property(G_OBJECT_GET_CLASS(owned),
                                   "gtk-interface-reduced-motion") != NULL;
  if (hasColor)
    g_object_get(owned, "gtk-interface-color-scheme", &previousColor, NULL);
  if (hasMotion)
    g_object_get(owned, "gtk-interface-reduced-motion", &previousMotion, NULL);
  g_object_get(owned, "gtk-enable-animations", &previousAnimations, NULL);
  assert(host->environment->settings == owned);
  gboolean colors = set_enum(owned, "gtk-interface-color-scheme",
                             "GTK_INTERFACE_COLOR_SCHEME_DARK");
  gboolean motion = set_enum(owned, "gtk-interface-reduced-motion",
                             "GTK_REDUCED_MOTION_REDUCE");
  if (!motion)
    g_object_set(owned, "gtk-enable-animations", FALSE, NULL);
  settle(host);
  assert(has_text(
      host, colors ? "Color preference: Dark\nMotion preference: Reduce"
                   : "Color preference: Unknown\nMotion preference: Reduce"));
  if (colors)
    set_enum(owned, "gtk-interface-color-scheme",
             "GTK_INTERFACE_COLOR_SCHEME_LIGHT");
  if (motion)
    set_enum(owned, "gtk-interface-reduced-motion",
             "GTK_REDUCED_MOTION_NO_PREFERENCE");
  else
    g_object_set(owned, "gtk-enable-animations", TRUE, NULL);
  settle(host);
  assert(has_text(
      host, colors ? "Color preference: Light\nMotion preference: Allow"
                   : "Color preference: Unknown\nMotion preference: Allow"));
  g_object_notify(G_OBJECT(owned), "gtk-enable-animations");
  assert(eidos_host_destroy(host));
  gtk_window_destroy(GTK_WINDOW(window));
  g_object_notify(G_OBJECT(owned), "gtk-enable-animations");
  while (g_main_context_iteration(NULL, FALSE)) {
  }
  if (hasColor)
    g_object_set(owned, "gtk-interface-color-scheme", previousColor, NULL);
  if (hasMotion)
    g_object_set(owned, "gtk-interface-reduced-motion", previousMotion, NULL);
  g_object_set(owned, "gtk-enable-animations", previousAnimations, NULL);
  if (hasColor)
    gtk_settings_reset_property(owned, "gtk-interface-color-scheme");
  if (hasMotion)
    gtk_settings_reset_property(owned, "gtk-interface-reduced-motion");
  gtk_settings_reset_property(owned, "gtk-enable-animations");
  g_object_unref(owned);
  puts("PASS real Rust GTK environment: initial native snapshot, process-local "
       "preference updates, reactive text, queued-notify close");
  return 0;
}
