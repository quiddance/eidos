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
enum { EIDOS_UI_COLUMN=0, EIDOS_UI_ROW=1, EIDOS_UI_TEXT=2, EIDOS_UI_BUTTON=3, EIDOS_UI_INPUT=4, EIDOS_UI_TOGGLE=5, EIDOS_UI_SCROLL=6, EIDOS_UI_VIRTUAL_LIST=7, EIDOS_UI_CANVAS=8, EIDOS_UI_STACK=10, EIDOS_UI_SWITCH=11, EIDOS_UI_SECURE_INPUT=12, EIDOS_UI_OTP_INPUT=13, EIDOS_UI_OTP_DISPLAY=14, EIDOS_UI_CONTENT_BUTTON=15, EIDOS_UI_ICON=16, EIDOS_UI_SEARCH_FIELD=17, EIDOS_UI_NUMBER_FIELD=18, EIDOS_UI_BADGE=19, EIDOS_UI_RADIO=20, EIDOS_UI_CHECKBOX=21, EIDOS_UI_SCRIM=22 };
enum { EIDOS_CREATE=0, EIDOS_REMOVE=1, EIDOS_SET_TEXT=2, EIDOS_SET_BOOL=3, EIDOS_MOVE=4, EIDOS_SET_APPEARANCE=5, EIDOS_SET_VIRTUAL=6, EIDOS_SET_DRAWING=7 };
/* Standalone TEXT CREATE.checked=1 allows native selection and copying. */
/* Service IDs occupy a separate namespace from view IDs. Copy text/label before
 * releasing the batch; schedule work AND replies later on the owning UI loop.
 * CANCEL removes queued work; never execute a canceled queued request. Teardown
 * cancels native work/deliveries before destroying the Rust application. */
enum { EIDOS_SERVICE_REQUEST=9, EIDOS_SERVICE_CANCEL=10 };
/* Image resources use a separate ID namespace. REGISTER: index=version1,
 * kind=1 PNG/2 JPEG, text=encoded bytes (1..16MiB). Copy before releasing batch.
 * RELEASE has empty text and follows the final unbind/remove. */
enum { EIDOS_IMAGE_REGISTER=11, EIDOS_IMAGE_RELEASE=12 };
enum { EIDOS_SERVICE_CAPABILITIES=0, EIDOS_SERVICE_READ_CLIPBOARD_TEXT=1,
       EIDOS_SERVICE_WRITE_CLIPBOARD_TEXT=2, EIDOS_SERVICE_OPEN_URL=3,
       EIDOS_SERVICE_READ_PREFERENCE=4, EIDOS_SERVICE_WRITE_PREFERENCE=5,
       EIDOS_SERVICE_REMOVE_PREFERENCE=6, EIDOS_SERVICE_OPEN_FILE=7,
       EIDOS_SERVICE_EXPORT_FILE=8, EIDOS_SERVICE_ALERT=9, EIDOS_SERVICE_CONFIRM=10,
       /* text = little-endian u32 selectable label ID, label and OK reply empty. */
       EIDOS_SERVICE_WINDOWS_SELECT_ALL_AND_COPY=11 };
enum { EIDOS_SERVICE_OK=0, EIDOS_SERVICE_ABSENT=1, EIDOS_SERVICE_CANCELLED=2,
       EIDOS_SERVICE_UNSUPPORTED=3, EIDOS_SERVICE_DENIED=4,
       EIDOS_SERVICE_UNAVAILABLE=5, EIDOS_SERVICE_INVALID_INPUT=6,
       EIDOS_SERVICE_FAILED=7, EIDOS_SERVICE_BUSY=8 };
/* kind is the service operation; text is clipboard text, URL, or preference key;
 * label is the value for WRITE_PREFERENCE. Preferences are app-scoped, not secrets.
 * Success: capabilities = exactly 8 LE bytes, operation support bits 1..10;
 * text reads = strict UTF-8, absent = empty payload/status ABSENT; unit = empty.
 * Errors carry UTF-8 messages. Limits: clipboard/text results 1 MiB (file results use the bounds below), preference values
 * 64 KiB, URL 8192 bytes; keys 1..128 ASCII alphanumeric or . _ -; no text NUL.
 * URL opening must use native parsing and launch APIs, never a shell.
 * Replies are exactly once; unknown/canceled/duplicate IDs are ignored. */
/* File wire v1 uses text as bytes, label empty. OPEN_FILE: exactly one LE u32
 * max_bytes (1..16 MiB). EXPORT_FILE: LE u32 name length, UTF-8 basename, raw data.
 * OPEN_FILE success has the same name/data layout; EXPORT_FILE success is empty.
 * Names are 1..255 UTF-8 bytes, no NUL or path separators or dot entries. Export additionally
 * rejects controls, Windows reserved punctuation/device names and trailing dot/space.
 * Data is at most 16 MiB; open also enforces the requested bound. Oversize input
 * is rejected before copying; read verifies EOF (never silently truncates).
 * Native user cancellation uses CANCELLED; scope cancellation suppresses delivery.
 * No persistent grants or native paths cross this interface. */
int32_t eidos_ui_service_result(EidosUi *app, uint32_t id, uint32_t status, EidosBytes payload);
/* SWITCH uses label for accessibility only and the same bool commands/events
 * as TOGGLE. SECURE_INPUT uses a native masked editor. Its text bytes are
 * sensitive, including on creation, and must not appear in diagnostics.
 * OTP_INPUT uses the same text events. CREATE.index has bit i set after
 * digit i (zero-based) for each group end, e.g. 0x88 for 4+4. The highest
 * set bit defines the last slot. CREATE.checked selects masked display.
 * Both modes carry sensitive text. Accept ASCII digits only, never submit
 * automatically on reaching capacity. OTP_DISPLAY shares the group mask and
 * text updates, but has only a static accessibility value and no editor.
 * ENABLE_SUBMIT opts into Return/Done. Index bit 0 requests modified Return,
 * bit 1 suppresses repeats on macOS and Windows INPUT. Deliver
 * its final TEXT_EDIT first, then SUBMIT with empty text and checked bits
 * Shift=1 Control=2 Alt=4 Command=8. TEXT_EDIT checked is 0 for an ordinary
 * edit, 1 for preedit and 2 to finish a pending preedit without another change. */
/* CONTENT_BUTTON uses label as its accessible name. Its children are visual
 * only and share the native button's hit area. ICON text is a semantic name
 * (add, remove, close, search, settings, back, forward, check, delete, more).
 * Apple template icons append ':' and a host image key to the fallback name.
 * Split at the first colon only. Use the fallback if the key is unknown.
 * Empty icon labels are decorative. OBSERVE_BUTTON requests initial state
 * and transitions for a mounted button. BUTTON_STATE carries empty text and
 * checked bits 0 hovered, 1 pressed, 2 disabled. Do not reenter a batch. */
/* SEARCH_FIELD and NUMBER_FIELD use single-line text edit and submit events.
 * NUMBER_FIELD CREATE.index bits 0 decimal, 1 signed are keyboard hints.
 * BADGE is read-only text with an optional accessible label. SET_TOOLTIP
 * replaces the host tooltip, empty text clears it. SET_FIELD_INFO carries
 * the field label, help or error in text, checked=invalid and index=required. */
enum { EIDOS_ENABLE_SUBMIT=31, EIDOS_OBSERVE_BUTTON=32, EIDOS_SET_TOOLTIP=33, EIDOS_SET_FIELD_INFO=34 };
/* For BUTTON creation, index identifies the action role. SET_ACTION_STATE
 * carries checked and index 0 toggle, 1 visited link or 2 expanded section. */
enum { EIDOS_BUTTON_DEFAULT=0, EIDOS_BUTTON_TOGGLE=1, EIDOS_BUTTON_LINK=2,
       EIDOS_BUTTON_MENU=3, EIDOS_BUTTON_SPLIT_MENU=4, EIDOS_BUTTON_SPLIT_PRIMARY=5,
       EIDOS_BUTTON_DISCLOSURE=6, EIDOS_BUTTON_PICKER=7 };
/* List items use a content button with selected state in checked. SET_VISIBLE
 * hides or restores a retained pane, including focus and accessibility.
 * checked=visible, index=0 instant, 1 push, 2 pop, 3 retained element (no navigation). NAVIGATION_BACK identifies
 * an active Back button until its removal. Dispatch CLICK to the deepest
 * visible, enabled target. Tabs and toolbar use choice v1 properties/events.
 * A toolbar has no selection. Empty toolbar labels separate action groups. */
enum { EIDOS_SET_LIST_ITEM=35, EIDOS_SET_VISIBLE=36, EIDOS_NAVIGATION_BACK=37 };
/* PRESENT_OVERLAY follows the creation of a root-level column. Its kind is
 * 1 popover, 2 dialog, 3 sheet, 4 toast or 5 drawer. parent is the opener ID or -1,
 * label the accessible name, checked permits outside dismissal and index is
 * the toast timeout in ms (0 keeps it visible). REMOVE ends presentation.
 * BIND_CONTEXT_MENU attaches secondary activation to an existing view. */
enum { EIDOS_PRESENT_OVERLAY=38, EIDOS_BIND_CONTEXT_MENU=39 };
/* Standalone CHECKBOX has empty text and a nonempty accessible label.
 * Group members use text for the caption. Both receive SET_MARK and send CLICK. */
/* BIND_NAVIGATION_KEYS sets an arrow mask in index (up 1, down 2, left 4,
 * right 8). Send NAVIGATION_KEY with a single direction in checked and empty
 * text. SET_ITEM_INFO updates a content button's accessible label. index is
 * 0 choice, 1 leaf, 2 branch or 3 table row. checked is branch expansion. */
enum { EIDOS_BIND_NAVIGATION_KEYS=40, EIDOS_SET_ITEM_INFO=41, EIDOS_SET_MARK=42, EIDOS_SET_ACTION_STATE=43 };
/* Root appearance. kind 0 follows the host, 1 selects light, 2 selects dark. */
enum { EIDOS_SET_COLOR_SCHEME=44, EIDOS_SET_AUTOMATION_ID=45 };
/* PLAIN_INPUT applies to INPUT only. index packs logical insets per edge:
 * low 16 bits horizontal, high 16 bits vertical. Keep the native editor.
 * When checked, AppKit extends the field horizontally to compensate for
 * native editor padding. Other hosts ignore checked.
 * SET_TEXT_LABEL overrides the spoken name of TEXT, INPUT or SEARCH_FIELD
 * with borrowed UTF-8 text. For inputs Rust sends the original placeholder
 * when clearing an override. The visible placeholder stays unchanged.
 * Empty text restores the native name. Neither command changes the value. */
enum { EIDOS_PLAIN_INPUT=46, EIDOS_SET_TEXT_LABEL=47 };
/* Keep a standalone TEXT visible but exclude it from native accessibility,
 * input and keyboard traversal for its entire mounted lifetime. */
enum { EIDOS_DECORATIVE_TEXT=48 };
/* INPUT only. checked=1 overrides the placeholder with 0xRRGGBBAA in index,
 * including fully transparent colors. checked=0 restores the current style.
 * High contrast takes precedence over the explicit override. */
enum { EIDOS_SET_PLACEHOLDER_COLOR=49 };
/* CONTENT_BUTTON only. checked=0 restores defaults, 1 uses explicit RGBA,
 * 2 uses AppKit label color with the supplied alpha (WinUI uses explicit RGBA).
 * kind=hover 0xRRGGBBAA, index=pressed 0xRRGGBBAA, parent=AppKit hover ms. */
enum { EIDOS_SET_BUTTON_FEEDBACK=50 };
/* Windows UI Automation shortcut description in text. Empty clears the
 * description. Does not register a shortcut. Other hosts ignore it. */
enum { EIDOS_SET_ACCELERATOR_KEY=51 };
/* BUTTON and CONTENT_BUTTON accessibility hint in text. Empty clears it. */
enum { EIDOS_SET_BUTTON_HINT=52 };
/* Buttons, standalone text, labeled icons and images. text=value, label=hint. Each empty
 * string clears that property. The accessible name stays independent. */
enum { EIDOS_SET_ACCESSIBLE_DETAILS=53 };
/* Standalone TEXT accessibility heading. index is the level from 1 to 6.
 * TEXT CREATE.index also carries the initial level (0 for ordinary text). */
enum { EIDOS_SET_HEADING=54 };
/* Disable Windows text scaling on TEXT, including decorations. Other hosts ignore it. */
enum { EIDOS_DISABLE_TEXT_SCALING=55 };
/* macOS and Windows SEARCH_FIELD suggestions. checked=open. Little-endian text:
 * u64 revision, u32 row count, then empty label and each row as u32 byte
 * length + UTF-8. Zero length empty label means absent. Keys stay in Rust.
 * Events 8-11 carry u64 revision + u32 row index (open: 0/1, macOS Escape: 0), checked=0. */
enum { EIDOS_SET_SUGGESTIONS=56 };
/* Windows SEARCH_FIELD query icon. text=UTF-8 font family (1..4096 bytes),
 * label=one UTF-8 glyph, index=f32 size in DIPs as raw bits. */
enum { EIDOS_SET_QUERY_ICON=57 };
/* Windows SEARCH_FIELD popup. index=f32 maximum height in DIPs as raw bits. */
enum { EIDOS_SET_MAX_SUGGESTION_LIST_HEIGHT=58 };
/* Windows BUTTON, CONTENT_BUTTON or standalone TEXT. Each command requests
 * a polite announcement of text (1..4096 UTF-8 bytes). Other hosts ignore it. */
enum { EIDOS_ANNOUNCE_POLITE=59 };
/* macOS standalone nonselectable TEXT. Immediately follows CREATE.
 * Use SwiftUI for inset-free single-line text. Other hosts ignore it. */
enum { EIDOS_MACOS_SWIFTUI_TEXT=60 };
/* Standalone TEXT. Center each line horizontally within the label. */
enum { EIDOS_CENTER_TEXT=61 };
enum { EIDOS_ENABLE_PLAIN_TAB=62 };
/* Opt in per BUTTON or CONTENT_BUTTON. Send MIDDLE_CLICK alone with
 * empty text and checked=0. Do not activate the primary action. */
enum { EIDOS_ENABLE_MIDDLE_CLICK=63 };
/* After layout, reveal target id vertically in the nearest SCROLL (index)
 * with minimal movement. Do not change focus or scroll other ancestors. */
enum { EIDOS_SCROLL_INTO_VIEW=64 };
enum { EIDOS_CLICK=0, EIDOS_TEXT_EDIT=1, EIDOS_TOGGLE_EDIT=2, EIDOS_SUBMIT=3, EIDOS_BUTTON_STATE=4,
       EIDOS_DISMISS_OVERLAY=5, EIDOS_CONTEXT_MENU=6, EIDOS_NAVIGATION_KEY=7,
       EIDOS_SUGGESTION_CHOSEN=8, EIDOS_SUGGESTION_SUBMITTED=9, EIDOS_SUGGESTIONS_OPEN=10,
       EIDOS_SUGGESTIONS_ESCAPE=11, EIDOS_MIDDLE_CLICK=12, EIDOS_HOVER=13, EIDOS_COMPOSITION=14 };
/* Complete appearance snapshot. Unset bits restore native defaults.
 * Bits: 0 background, 1 foreground, 2 border, 3 font size, 4 border width,
 * 5 corner radius, 6 opacity, 7 enabled, 8 Android elevation, 9 macOS bezel,
 * 10 font family (UTF-8, borrowed for this batch), 11 weight (1..1000),
 * 12 italic (boolean), 13 button hover background, 14 leading button label,
 * 15 prominent, 16 plain, 17 destructive (mutually exclusive button variants),
 * 18 Apple glass button when supported, 19 trailing button label, 20 error text,
 * 21 tabular digits on TEXT when supported by the font,
 * 22 secondary foreground for TEXT, 23 system focus border for layout
 * containers (column, row, stack). The caller supplies the border width.
 * 24 single-line trailing character ellipsis on TEXT (keep the full value),
 * 25 secondary placeholder on INPUT, 26 inset-free single-line TEXT.
 * 27 paint layout container backgrounds inside the WinUI border,
 * 28 preserve disabled CONTENT_BUTTON content opacity on Apple platforms,
 * 29 use macOS labelColor for INPUT, ICON or CONTENT_BUTTON unless foreground is explicit.
 * 30 keep the normal text foreground for selected ranges in macOS INPUT.
 * 31 INPUT: select all on handled Return in macOS with ENABLE_SUBMIT.
 *    TEXT with bit 24: truncate in the middle when supported, else at the end.
 * Bit 26 clips unless bit 24 requests ellipsis. Clear to restore defaults.
 * Packed colors are 0xRRGGBBAA. Platform-only bits are ignored on other hosts. */
typedef struct {
  uint32_t mask, background_rgba, foreground_rgba, border_rgba;
  float font_size, border_width, corner_radius, opacity;
  uint8_t enabled;
  float android_elevation;
  uint32_t macos_bezel_style;
  uint32_t hover_background_rgba;
  EidosBytes font_family;
  uint32_t font_weight;
  uint8_t font_italic;
} EidosAppearance;
/* A logical scroll range; native hosts keep their physical scroll track bounded.
 * Virtual rows are direct children of the viewport, with rebased frame positions:
 * row_y - viewport_y is prefix_height(index) - logical_offset. A native scroll
 * document adds its own physical scroll offset when positioning these children. */
typedef struct {
  double extent, offset;
  float viewport_height;
  uint64_t item_count;
} EidosVirtual;
enum {
  EIDOS_DRAW_SAVE=0, EIDOS_DRAW_RESTORE=1, EIDOS_DRAW_TRANSFORM=2,
  EIDOS_DRAW_CLIP_RECT=3, EIDOS_DRAW_FILL_RECT=4, EIDOS_DRAW_STROKE_RECT=5,
  EIDOS_DRAW_FILL_ROUND_RECT=6, EIDOS_DRAW_STROKE_ROUND_RECT=7,
  EIDOS_DRAW_FILL_ELLIPSE=8, EIDOS_DRAW_STROKE_ELLIPSE=9,
  EIDOS_DRAW_PATH_BEGIN=10, EIDOS_DRAW_PATH_MOVE=11, EIDOS_DRAW_PATH_LINE=12,
  EIDOS_DRAW_PATH_QUAD=13, EIDOS_DRAW_PATH_CUBIC=14, EIDOS_DRAW_PATH_CLOSE=15,
  EIDOS_DRAW_PATH_FILL=16, EIDOS_DRAW_PATH_STROKE=17,
  EIDOS_DRAW_LINE=18, EIDOS_DRAW_TEXT=19, EIDOS_DRAW_PATH_CLIP=20
};
/* args by operation:
 * transform: a,b,c,d,tx,ty (concat affine); rect/ellipse: x,y,width,height;
 * stroked rect/ellipse: x,y,width,height,stroke_width;
 * round rect: x,y,width,height,radius[,stroke_width];
 * path move/line: x,y; quad: cx,cy,x,y; cubic: c1x,c1y,c2x,c2y,x,y;
 * path stroke: stroke_width; line: x1,y1,x2,y2,stroke_width;
 * text: x,y,font_size, with y at the TOP of the text box, native system font.
 * Text is single-line (no CR/LF/NUL); stroke widths are strictly positive.
 * Colors are packed 0xRRGGBBAA. Paths use nonzero winding. Path fill/stroke/clip
 * consume the current path. Drawing is retained; no Rust call occurs while painting.
 * Save/restore scopes transform and clipping. Lists have balanced save/restore. */
typedef struct { uint32_t op, color; float args[8]; EidosBytes text; } EidosDrawCommand;
typedef struct {
  float width, height;
  const EidosDrawCommand *commands;
  size_t len;
} EidosDrawing;
enum { EIDOS_POINTER_DOWN=0, EIDOS_POINTER_MOVE=1, EIDOS_POINTER_UP=2,
       EIDOS_POINTER_CANCEL=3, EIDOS_POINTER_HOVER=4, EIDOS_POINTER_LEAVE=5 };
/* Extension names and versions identify a host-registered native factory.
 * Properties are opaque binary full snapshots, never JSON or borrowed past a call.
 * Missing factories/versions are host errors, never silently substituted views. */
enum { EIDOS_UI_EXTENSION=9, EIDOS_SET_EXTENSION=8 };
typedef struct { EidosBytes name; uint32_t version; EidosBytes properties; } EidosExtension;
typedef struct {
  uint32_t op, id;
  int32_t parent;
  uint32_t kind;
  EidosBytes text;
  EidosBytes label;
  uint8_t checked;
  uint32_t index;
  EidosAppearance appearance;
  EidosVirtual virtual_info;
  EidosDrawing drawing;
  EidosExtension native_extension;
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
/* Application-defined binary messages, at most 1 MiB. Copy intent text before
 * releasing the batch and deliver later on the UI loop while the host is live. */
enum { EIDOS_HOST_INTENT=30 };
int32_t eidos_ui_snapshot(EidosUi *app, EidosBytes payload);
int32_t eidos_ui_updates(EidosUi *app, EidosCommands *out);
/* After ENABLE_PLAIN_TAB, ask synchronously on plain Tab outside composition.
 * Consume only on success with handled=1. Otherwise keep native navigation. */
int32_t eidos_ui_plain_tab(EidosUi *app, uint32_t id, uint8_t *handled);
int32_t eidos_ui_event(EidosUi *app, uint32_t id, uint32_t kind, EidosBytes text, uint8_t checked);
int32_t eidos_ui_layout(EidosUi *app, float width, float height, EidosUiMeasure measure, void *context, EidosFrames *out);
/* Commits changed frames at the proposed width. The reactive viewport height is
 * zero. If preferred->height is -1, apply pending updates and retry. */
int32_t eidos_ui_layout_intrinsic(EidosUi *app, float width, EidosUiMeasure measure, void *context, EidosFrames *out, EidosUiSize *preferred);
/* Query after layout settles. Returns nonnegative left/right outsets in
 * logical units, including ancestor layout padding and borders. Zero before
 * layout. Does not measure, change the viewport, or invalidate borrowed frames. */
typedef struct { float left, right; } EidosHorizontalOverflow;
int32_t eidos_ui_horizontal_overflow(EidosUi *app, EidosHorizontalOverflow *out);
int32_t eidos_ui_invalidate_measurements(EidosUi *app);
/* Report the width reserved by a SCROLL's vertical scrollbar in logical units
 * before layout. Use zero for overlay or absent scrollbars. */
int32_t eidos_ui_set_scrollbar_width(EidosUi *app, uint32_t id, float width);
/* Scroll offsets are logical f64 values, not the bounded native scrollbar offset.
 * Report actual viewport width/height. Layout can enqueue new rows and corrected
 * offsets after native measurement; apply updates and repeat layout until settled.
 * SET_DRAWING is a borrowed snapshot: copy commands AND text before the next call.
 * Canvas fitting is centered Contain of its logical viewBox. Pointer x/y are local
 * native-view logical units; Rust converts them to viewBox coordinates. Capture a
 * pressed pointer through up/cancel; buttons bits primary=1, secondary=2, middle=4;
 * modifier bits shift=1, control=2, alt=4, meta=8. */
int32_t eidos_ui_scroll(EidosUi *app, uint32_t id, double offset, float width, float height);
/* Versioned bounded interaction payloads; see native-interactions-contract.md. */
enum { EIDOS_SET_GESTURES=24, EIDOS_REMOVE_GESTURES=25,
       EIDOS_SET_DRAG_SOURCE=26, EIDOS_SET_DROP_TARGET=27,
       EIDOS_REMOVE_DRAG_SOURCE=28, EIDOS_REMOVE_DROP_TARGET=29 };
int32_t eidos_ui_pointer_v2(EidosUi *app, EidosBytes payload);
int32_t eidos_ui_gesture(EidosUi *app, EidosBytes payload);
int32_t eidos_ui_transfer(EidosUi *app, EidosBytes payload);
int32_t eidos_ui_pointer(EidosUi *app, uint32_t id, uint32_t phase, uint64_t pointer_id,
                        float x, float y, uint32_t buttons, uint32_t modifiers);
/* Extension CREATE carries initial properties. SET_EXTENSION replaces them.
 * Native factories own view resources until REMOVE or host teardown. The ordinary
 * measure callback measures extensions; invalidate_node requests new intrinsic size. */
int32_t eidos_ui_extension_event(EidosUi *app, uint32_t id, EidosBytes payload);
int32_t eidos_ui_invalidate_node(EidosUi *app, uint32_t id);
enum { EIDOS_LAUNCH=0, EIDOS_FOREGROUND=1, EIDOS_BACKGROUND=2,
       EIDOS_ACTIVATE=3, EIDOS_DEACTIVATE=4, EIDOS_CLOSING=5 };
int32_t eidos_ui_lifecycle(EidosUi *app, uint32_t event);
/* Environment uses little-endian u32 words. Both versions start with version,
 * u32 preferred color scheme (0=unknown, 1=light, 2=dark),
 * u32 reduced motion (0=unknown, 1=allow, 2=reduce).
 * Version 1 is exactly 12 bytes and clears any previous Windows palette.
 * Version 2 is exactly 24 bytes. It appends Windows high contrast (0=off,
 * 1=on), foreground and background (each 0xRRGGBBAA).
 * Deliver on the owning thread outside borrowed batches/layout. Changes may
 * mount/unmount views; drain native updates before measuring. Equal snapshots
 * are ignored; valid snapshots after Closing are ignored. */
int32_t eidos_ui_environment(EidosUi *app, EidosBytes snapshot);
/* Requests are deferred until borrowed updates/layout finish; focus never
 * activates another application or moves accessibility focus. REQUEST_FOCUS
 * index=0 requests focus only. index=1 selects all in an input or search field
 * even if already focused. Skip selection during native text composition. */
enum { EIDOS_REQUEST_FOCUS=13, EIDOS_OBSERVE_FOCUS=14 };
/* In command order, discard earlier deferred focus or selection requests for
 * id only. Leave current focus, composition and later requests intact. */
enum { EIDOS_CANCEL_PENDING_FOCUS=65 };
/* INPUT and SEARCH_FIELD. Report composition boundaries without text as
 * EIDOS_COMPOSITION (checked 1 begin, 0 cancel). TEXT_EDIT phase 0 or 2
 * ends composition with final text. A phase 1 edit also begins composition. */
enum { EIDOS_OBSERVE_COMPOSITION=75 };
/* Grid id, index = positive column count. Direct button children share
 * one tab stop. Navigation moves focus without invoking a button. */
enum { EIDOS_ICON_GRID_NAVIGATION=76 };
/* Container id, index = default button id, kind = cancel button id.
 * Both targets must remain mounted descendants of the container. */
enum { EIDOS_DIALOG_KEYS=77 };
/* Content button creation index 9 chooses a controlled toggle. Reveal (64)
 * checked=1 requests vertical centering. Input options: center=1, select all=2. */
enum { EIDOS_CONTENT_TOGGLE=81, EIDOS_CONTENT_EXPANDED=82, EIDOS_SCROLL_NAME=83,
       EIDOS_INPUT_OPTIONS=84, EIDOS_CHARACTER_PICKER=85, EIDOS_BUTTON_AX_HIDDEN=86,
       EIDOS_MACOS_ACCENT_FILL=87, EIDOS_WINDOWS_FONT_ICON=105 };
/* Windows standalone TEXT. Set AutomationProperties.LiveSetting to Polite.
 * No message, focus request or explicit automation event. */
enum { EIDOS_LIVE_POLITE=66 };
/* COLUMN, ROW or STACK. Observe pointer presence without claiming input.
 * HOVER carries checked=0/1 and no payload. */
enum { EIDOS_OBSERVE_HOVER=72 };
/* INPUT only. Borrowed UTF-8 text replaces the visible placeholder.
 * Empty clears it. The editor value and accessible name are independent. */
enum { EIDOS_INPUT_PLACEHOLDER=69 };
/* Windows INPUT only. index is the native TextBox.MaxLength, 0..INT32_MAX.
 * Zero removes the explicit limit. No text payload. */
enum { EIDOS_INPUT_MAX_LENGTH=67 };
/* Exactly 12 little-endian bytes: u32 version=1, u32 native input owner,
 * u32 hardware-navigation owner. Zero means none. Owners may differ; IDs stay
 * private to the bridge. Removed/unknown IDs are ignored; duplicates and order
 * do not change membership. Valid snapshots after Closing are ignored. */
int32_t eidos_ui_focus(EidosUi *app, EidosBytes snapshot);
/* Scoped shortcuts: UPSERT has id=registration, parent=container, index=1,
 * text=28 LE bytes (u64 revision, u32 key-kind, key-value, modifiers, enabled,
 * editing policy), and label=nonempty single-line UTF-8, at most 256 bytes.
 * Reject C0 (U+0000..001F), C1 (U+007F..009F), U+2028 and U+2029 in labels.
 * key-kind 0=printable ASCII U+0020..007E character, 1=Escape (value 0); modifiers 0=None,
 * 1=Primary, 2=PrimaryShift; enabled 0/1; editing 0=OutsideTextInput,1=AllowInTextInput.
 * ASCII letters are lowercase and require Primary/PrimaryShift; Escape requires None.
 * REMOVE has id=registration and empty operands. Registration IDs are private. */
enum { EIDOS_SHORTCUT_UPSERT=15, EIDOS_SHORTCUT_REMOVE=16 };
enum { EIDOS_KEYBOARD_UNKNOWN=0, EIDOS_KEYBOARD_NAVIGATION=1,
       EIDOS_KEYBOARD_TEXT_INPUT=2, EIDOS_KEYBOARD_COMPOSING=3 };
/* Invocation is 16 LE bytes: u32 version 1, u32 registration, u64 captured revision.
 * Consume synchronously natively, queue at most 64 pending invocations, and
 * revalidate focused origin/scope/composition before deferred delivery.
 * A stale consumed event cannot be replayed. */
int32_t eidos_ui_shortcut(EidosUi *app, EidosBytes invocation);

/* ALERT/CONFIRM text: u32 version1 followed by four interleaved u32 length +
 * UTF-8 fields: title, message, accept, cancel. Alert cancel empty. Title <=256,
 * message <=16384, button labels 1..128. No NUL; title/labels single-line;
 * message permits LF/tab. Confirm success exact LE u32 0/1; alert success empty.
 * Native dismissal is confirm false / alert success, explicit cancel suppresses.
 */
/* Native presentation capabilities: exact 8 LE bytes, version1 + flags.
 * Flags: anchored menus1, menu bar2, independent windows4. */
int32_t eidos_ui_host_capabilities(EidosUi *app, EidosBytes snapshot);
enum { EIDOS_MENU_UPSERT=17, EIDOS_MENU_SHOW=18, EIDOS_MENU_DISMISS=19,
       EIDOS_MENU_REMOVE=20, EIDOS_WINDOW_OPEN=21, EIDOS_WINDOW_ACTIVATE=22,
       EIDOS_WINDOW_CLOSE=23 };
/* Maximum 64 live menus per host. Bar state1 means installed; state0 ends
 * tracking without uninstalling. State2..5 disables action eligibility.
 * Menu event: 32 LE bytes: version,id,revision(u64),serial(u64),event,value. */
int32_t eidos_ui_menu(EidosUi *app, EidosBytes event);
/* Window tokens are process-local, never pointers. Claim once after batch release. */
EidosUi *eidos_window_claim(uint64_t token);
uint64_t eidos_ui_window_token(EidosUi *app);
/* 1 opened, 2 closed, 3 unsupported, 4 unavailable, 5 failed. */
int32_t eidos_window_event(uint64_t token, uint32_t event);
void eidos_windows_shutdown(void);

/* Wakes may run on producer threads. Callback MUST only enqueue a later UI-thread
 * dispatch; never call the bridge synchronously or wait for the UI thread.
 * clear_waker waits for in-flight callbacks. Call it before freeing context, then
 * cancel native queued deliveries before destroying the app/host. Destroy also
 * clears the callback. set/clear/dispatch themselves run on the owning UI thread.
 * dispatch processes at most 256 queued messages and rearms remaining work.
 * Apply ordinary updates/layout after dispatch. No polling is needed. */
typedef void (*EidosUiWake)(void *context);
int32_t eidos_ui_set_waker(EidosUi *app, EidosUiWake callback, void *context);
int32_t eidos_ui_clear_waker(EidosUi *app);
int32_t eidos_ui_dispatch(EidosUi *app);
#ifdef __cplusplus
}
#endif
#endif
