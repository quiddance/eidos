#ifndef EIDOS_UI_H
#define EIDOS_UI_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct EidosUi EidosUi;
typedef struct { const uint8_t *data; size_t len; } EidosBytes;
typedef struct { float width, height; } EidosUiSize;
typedef struct { uint32_t id; float x, y, width, height; } EidosFrame;
enum { EIDOS_UI_COLUMN=0, EIDOS_UI_ROW=1, EIDOS_UI_TEXT=2, EIDOS_UI_BUTTON=3, EIDOS_UI_INPUT=4, EIDOS_UI_TOGGLE=5, EIDOS_UI_SCROLL=6 };
enum { EIDOS_CREATE=0, EIDOS_REMOVE=1, EIDOS_SET_TEXT=2, EIDOS_SET_BOOL=3, EIDOS_MOVE=4, EIDOS_SET_APPEARANCE=5 };
enum { EIDOS_CLICK=0, EIDOS_TEXT_EDIT=1, EIDOS_TOGGLE_EDIT=2 };
/* Complete appearance snapshot. Unset bits restore native defaults.
 * Bits: 0 background, 1 foreground, 2 border, 3 font size, 4 border width,
 * 5 corner radius, 6 opacity, 7 enabled, 8 Android elevation, 9 macOS bezel.
 * Packed colors are 0xRRGGBBAA. Platform-only bits are ignored on other hosts. */
typedef struct {
  uint32_t mask, background_rgba, foreground_rgba, border_rgba;
  float font_size, border_width, corner_radius, opacity;
  uint8_t enabled;
  float android_elevation;
  uint32_t macos_bezel_style;
} EidosAppearance;
typedef struct {
  uint32_t op, id;
  int32_t parent;
  uint32_t kind;
  EidosBytes text;
  EidosBytes label;
  uint8_t checked;
  uint32_t index;
  EidosAppearance appearance;
} EidosCommand;
typedef struct { const EidosCommand *data; size_t len; } EidosCommands;
typedef struct { const EidosFrame *data; size_t len; } EidosFrames;
typedef EidosUiSize (*EidosUiMeasure)(void *context, uint32_t id, float width, float height);
/* Implemented by the application crate through eidos::app!(factory). */
EidosUi *eidos_app_create(void);
void eidos_ui_destroy(EidosUi *app);
EidosBytes eidos_ui_title(EidosUi *app);
EidosBytes eidos_ui_identifier(EidosUi *app);
EidosUiSize eidos_ui_initial_size(EidosUi *app);
EidosBytes eidos_ui_last_error(EidosUi *app);
/* All functions run on the creating thread. No callback may reenter the app.
 * UTF-8 slices and arrays are borrowed until the next mutating call.
 * Drain/apply all commands before layout, events, or another update call.
 * Commands are ordered; CREATE is parent-first, REMOVE is children-first.
 * Removed IDs are never reused. Native views use absolute root-relative frames.
 * A CREATE includes its initial text, static accessible label, and boolean value.
 * Empty slices may have NULL data. No pointer is NUL-terminated.
 * Status 1=success, 0=error; errors never unwind across the C boundary. */
int32_t eidos_ui_updates(EidosUi *app, EidosCommands *out);
int32_t eidos_ui_event(EidosUi *app, uint32_t id, uint32_t kind, EidosBytes text, uint8_t checked);
int32_t eidos_ui_layout(EidosUi *app, float width, float height, EidosUiMeasure measure, void *context, EidosFrames *out);
int32_t eidos_ui_invalidate_measurements(EidosUi *app);
#ifdef __cplusplus
}
#endif
#endif
