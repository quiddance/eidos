#pragma once
#include "eidos_ui.h"
#include <gtk/gtk.h>
typedef struct EidosNativeRegistry EidosNativeRegistry;
typedef void (*EidosNativeEmit)(void *context, EidosBytes payload);
typedef void (*EidosNativeInvalidate)(void *context);
typedef struct {
  GtkWidget *widget;
  void *context;
  void (*update)(void *context, EidosBytes properties);
  EidosUiSize (*measure)(void *context, float width, float height);
  void (*dispose)(void *context);
  gboolean (*request_focus)(void *context);
  uint32_t (*keyboard_state)(void *context);
} EidosNativeComponent;
typedef EidosNativeComponent (*EidosNativeFactory)(
    const char *label, EidosBytes properties, EidosNativeEmit emit,
    EidosNativeInvalidate invalidate, void *event_context);
EidosNativeRegistry *eidos_native_registry_create(void);
void eidos_native_registry_destroy(EidosNativeRegistry *registry);
void eidos_native_registry_register(EidosNativeRegistry *registry,
                                    const char *name, uint32_t version,
                                    EidosNativeFactory factory);
