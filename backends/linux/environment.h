#pragma once
#include "eidos_ui.h"
#include <gtk/gtk.h>
#include <string.h>

typedef struct {
  GtkSettings *settings;
  gulong observers[3];
  gboolean dirty, delivered, closed;
  guint8 previous[12];
  void (*wake)(void *);
  void *context;
} EidosEnvironment;
static void environment_put(guint8 *out, guint32 value) {
  for (guint i = 0; i < 4; i++)
    out[i] = (guint8)(value >> (8 * i));
}
/* Names are stable GTK API;
 enum integers differ from the Eidos wire. Runtime
 * property/type lookup keeps the GTK 4.8 minimum on older installations. */
static guint32 environment_enum(GtkSettings *settings, const char *property,
                                const char *first, const char *second) {
  GParamSpec *spec =
      g_object_class_find_property(G_OBJECT_GET_CLASS(settings), property);
  if (!spec || !G_TYPE_IS_ENUM(G_PARAM_SPEC_VALUE_TYPE(spec)))
    return 0;
  GValue value = G_VALUE_INIT;
  g_value_init(&value, G_PARAM_SPEC_VALUE_TYPE(spec));
  g_object_get_property(G_OBJECT(settings), property, &value);
  GEnumClass *klass = g_type_class_ref(G_VALUE_TYPE(&value));
  GEnumValue *entry = g_enum_get_value(klass, g_value_get_enum(&value));
  guint32 result = entry && !strcmp(entry->value_name, first)    ? 1
                   : entry && !strcmp(entry->value_name, second) ? 2
                                                                 : 0;
  g_type_class_unref(klass);
  g_value_unset(&value);
  return result;
}
static void environment_read(GtkSettings *settings, guint8 bytes[12]) {
  guint32 color = environment_enum(settings, "gtk-interface-color-scheme",
                                   "GTK_INTERFACE_COLOR_SCHEME_LIGHT",
                                   "GTK_INTERFACE_COLOR_SCHEME_DARK");
  guint32 motion;
  if (g_object_class_find_property(G_OBJECT_GET_CLASS(settings),
                                   "gtk-interface-reduced-motion"))
    motion = environment_enum(settings, "gtk-interface-reduced-motion",
                              "GTK_REDUCED_MOTION_NO_PREFERENCE",
                              "GTK_REDUCED_MOTION_REDUCE");
  else {
    gboolean animations = TRUE;
    g_object_get(settings, "gtk-enable-animations", &animations, NULL);
    motion = animations ? 1 : 2;
  }
  environment_put(bytes, 1);
  environment_put(bytes + 4, color);
  environment_put(bytes + 8, motion);
}
static void environment_changed(GObject *object, GParamSpec *spec,
                                gpointer context) {
  (void)object;
  (void)spec;
  EidosEnvironment *env = context;
  if (!env->closed && !env->dirty) {
    env->dirty = TRUE;
    env->wake(env->context);
  }
}
static EidosEnvironment *
environment_create(GtkSettings *settings, void (*wake)(void *), void *context) {
  EidosEnvironment *env = g_new0(EidosEnvironment, 1);
  env->settings = g_object_ref(settings);
  env->dirty = TRUE;
  env->wake = wake;
  env->context = context;
  const char *names[] = {"gtk-interface-color-scheme",
                         "gtk-interface-reduced-motion",
                         "gtk-enable-animations"};
  for (guint i = 0; i < G_N_ELEMENTS(names); i++) {
    if (!g_object_class_find_property(G_OBJECT_GET_CLASS(settings), names[i]))
      continue;
    char *signal = g_strdup_printf("notify::%s", names[i]);
    env->observers[i] = g_signal_connect(settings, signal,
                                         G_CALLBACK(environment_changed), env);
    g_free(signal);
  }
  return env;
}
static int environment_deliver(EidosEnvironment *env, EidosUi *app) {
  if (!env || env->closed || !env->dirty)
    return 1;
  env->dirty = FALSE;
  guint8 bytes[12];
  environment_read(env->settings, bytes);
  if (env->delivered && !memcmp(env->previous, bytes, sizeof bytes))
    return 1;
  memcpy(env->previous, bytes, sizeof bytes);
  env->delivered = TRUE;
  return eidos_ui_environment(app, (EidosBytes){bytes, sizeof bytes});
}
static void environment_close(EidosEnvironment *env) {
  if (!env)
    return;
  env->closed = TRUE;
  for (guint i = 0; i < G_N_ELEMENTS(env->observers); i++)
    if (env->observers[i])
      g_signal_handler_disconnect(env->settings, env->observers[i]);
  g_object_unref(env->settings);
  g_free(env);
}
