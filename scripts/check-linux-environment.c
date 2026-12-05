#include "environment.h"
#include <assert.h>
#include <stdio.h>
static guint deliveries, wakes;
static guint8 received[12];
static EidosEnvironment *reentrant;
static void wake(void *context) {
  (void)context;
  wakes++;
}
int32_t eidos_ui_environment(EidosUi *app, EidosBytes bytes) {
  (void)app;
  assert(bytes.len == 12);
  memcpy(received, bytes.data, 12);
  deliveries++;
  if (reentrant) {
    EidosEnvironment *env = reentrant;
    reentrant = NULL;
    environment_changed(NULL, NULL, env);
  }
  return 1;
}
static gboolean set_enum(GtkSettings *settings, const char *name,
                         const char *member) {
  GParamSpec *spec =
      g_object_class_find_property(G_OBJECT_GET_CLASS(settings), name);
  if (!spec)
    return FALSE;
  GEnumClass *type = g_type_class_ref(G_PARAM_SPEC_VALUE_TYPE(spec));
  GEnumValue *entry = g_enum_get_value_by_name(type, member);
  assert(entry);
  g_object_set(settings, name, entry->value, NULL);
  g_type_class_unref(type);
  return TRUE;
}
int main(void) {
  gtk_init();
  guint8 actual[12];
  environment_read(gtk_settings_get_default(), actual);
  assert(actual[0] == 1 && actual[4] <= 2 && actual[8] >= 1 && actual[8] <= 2);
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
  EidosEnvironment *env = environment_create(owned, wake, NULL);
  assert(environment_deliver(env, (EidosUi *)1));
  assert(deliveries == 1);
  assert(environment_deliver(env, (EidosUi *)1) && deliveries == 1);
  gboolean colors = set_enum(owned, "gtk-interface-color-scheme",
                             "GTK_INTERFACE_COLOR_SCHEME_DARK");
  gboolean motion = set_enum(owned, "gtk-interface-reduced-motion",
                             "GTK_REDUCED_MOTION_REDUCE");
  if (!motion)
    g_object_set(owned, "gtk-enable-animations", FALSE, NULL);
  assert(environment_deliver(env, (EidosUi *)1));
  assert(received[4] == (colors ? 2 : 0) && received[8] == 2);
  guint before = deliveries;
  environment_changed(NULL, NULL, env);
  environment_changed(NULL, NULL, env);
  assert(environment_deliver(env, (EidosUi *)1) && deliveries == before);
  if (colors)
    set_enum(owned, "gtk-interface-color-scheme",
             "GTK_INTERFACE_COLOR_SCHEME_LIGHT");
  if (motion)
    set_enum(owned, "gtk-interface-reduced-motion",
             "GTK_REDUCED_MOTION_NO_PREFERENCE");
  else
    g_object_set(owned, "gtk-enable-animations", TRUE, NULL);
  reentrant = env;
  assert(environment_deliver(env, (EidosUi *)1));
  assert(received[4] == (colors ? 1 : 0) && received[8] == 1 && env->dirty);
  before = deliveries;
  assert(environment_deliver(env, (EidosUi *)1) && deliveries == before &&
         !env->dirty);
  gulong handlers[3];
  memcpy(handlers, env->observers, sizeof handlers);
  environment_close(env);
  for (guint i = 0; i < 3; i++)
    if (handlers[i])
      assert(!g_signal_handler_is_connected(owned, handlers[i]));
  before = wakes;
  g_object_notify(G_OBJECT(owned), "gtk-enable-animations");
  assert(wakes == before);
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
  puts("PASS GTK environment: actual read, process-local overrides, enum mapping, "
       "coalescing, reentrant notify, close disconnect");
  return 0;
}
