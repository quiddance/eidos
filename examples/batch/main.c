#include "eidos.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    EidosApp *app = eidos_create();
    assert(app);
    assert(eidos_signal(app, "first", "Ada"));
    assert(eidos_signal(app, "last", "Lovelace"));
    assert(eidos_computed(app, "full", "{first} {last}"));
    assert(eidos_begin_batch(app));
    assert(eidos_set(app, "first", "Grace"));
    assert(eidos_set(app, "last", "Hopper"));
    assert(eidos_end_batch(app));
    assert(strcmp(eidos_get(app, "full"), "Grace Hopper") == 0);
    puts(eidos_get(app, "full"));
    eidos_destroy(app);
}
