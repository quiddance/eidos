#ifndef EIDOS_H
#define EIDOS_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct EidosApp EidosApp;
typedef struct { float width, height; } EidosSize;
typedef struct { float x, y, width, height; } EidosRect;
typedef struct { float gap, padding, grow, width, height; } EidosStyle;
typedef EidosSize (*EidosMeasure)(void *context, uint32_t id, float width, float height);
enum { EIDOS_COLUMN=0, EIDOS_ROW=1, EIDOS_TEXT=2, EIDOS_BUTTON=3, EIDOS_INPUT=4, EIDOS_TOGGLE=5 };
/* All calls run on the creating thread. No callback may reenter the app.
 * Strings are UTF-8; returned pointers last until the next mutation. Status: 1 success, 0 error.
 * Nodes are registered parent-first. Negative dimensions/measure constraints mean unconstrained.
 * Layout rectangles are relative to the node's parent. Destroy only once. */
EidosApp *eidos_create(void);
void eidos_destroy(EidosApp *app);
const char *eidos_last_error(EidosApp *app);
int32_t eidos_signal(EidosApp *app, const char *name, const char *value);
int32_t eidos_computed(EidosApp *app, const char *name, const char *text_template);
int32_t eidos_node(EidosApp *app, uint32_t id, int32_t parent, uint32_t kind, const char *text_template, EidosStyle style);
int32_t eidos_set(EidosApp *app, const char *name, const char *value);
const char *eidos_get(EidosApp *app, const char *name);
/* action: 0=set(argument), 1=increment(argument parsed as number), 2=toggle */
int32_t eidos_action(EidosApp *app, uint32_t action, const char *name, const char *argument);
int32_t eidos_begin_batch(EidosApp *app);
int32_t eidos_end_batch(EidosApp *app);
const char *eidos_text(EidosApp *app, uint32_t id);
/* Pops one changed node id; initial node registration queues its id. 0 means empty. */
int32_t eidos_poll_dirty(EidosApp *app, uint32_t *id);
/* Call after native font, scale, or other intrinsic-size changes, then layout. */
int32_t eidos_invalidate_measurements(EidosApp *app);
int32_t eidos_layout(EidosApp *app, float width, float height, EidosMeasure measure, void *context);
int32_t eidos_rect(EidosApp *app, uint32_t id, EidosRect *rect);
#ifdef __cplusplus
}
#endif
#endif
