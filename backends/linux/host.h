#pragma once
#include "eidos.h"
#include <gtk/gtk.h>
typedef struct EidosHost EidosHost;
void eidos_host_node(EidosHost *, uint32_t, int32_t, uint32_t, const char *,
                     const char *, int32_t, const char *, const char *);
void build_ui(EidosHost *);
