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
/* Returns 0 on Closing failure after unconditional cleanup. */
int eidos_host_destroy(EidosHost *host);
