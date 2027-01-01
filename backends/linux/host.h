#pragma once
#include "eidos_ui.h"
#include "native_extensions.h"
#include <gtk/gtk.h>
typedef struct EidosHost EidosHost;
/* UI-thread API. Create owns app and registry; destroy leaves an inert empty
 * root if still attached to the caller's container. */
EidosHost *eidos_host_create(EidosUi *app, EidosNativeRegistry *registry);
EidosHost *eidos_host_create_application(EidosNativeRegistry *registry);
GtkWidget *eidos_host_root(EidosHost *host);
void eidos_host_drain(EidosHost *host);
void eidos_host_lifecycle(EidosHost *host, uint32_t event);
void eidos_host_resize(EidosHost *host);
typedef void (*EidosHostIntent)(void *context, EidosBytes payload);
typedef void (*EidosHostPreferredSize)(void *context, EidosUiSize size);
void eidos_host_set_callbacks(EidosHost *host, EidosHostIntent intent,
                              EidosHostPreferredSize preferred, void *context);
int eidos_host_update_snapshot(EidosHost *host, EidosBytes payload);
EidosUiSize eidos_host_size_that_fits(EidosHost *host, float width);
/* Returns {-1, -1} if the host or its last layout is unavailable. */
EidosHorizontalOverflow eidos_host_horizontal_overflow(EidosHost *host);
void eidos_host_use_fixed_viewport(EidosHost *host);
/* Returns 0 on Closing failure after unconditional cleanup. */
int eidos_host_destroy(EidosHost *host);
