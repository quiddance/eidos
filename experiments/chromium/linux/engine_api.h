#pragma once
#include <stdint.h>

// All calls and notifications run on Chromium's UI/GLib thread.
// Strings in notifications are borrowed for the duration of the callback.
typedef void (*EidosChromiumNotify)(void *context, uint8_t flags,
                                   const char *url, const char *title,
                                   const char *error);
typedef struct {
  uint32_t version;
  void *(*create)(uint32_t parent_xid, int x, int y, int width, int height,
                  EidosChromiumNotify notify, void *context);
  void (*bounds)(void *page, int x, int y, int width, int height);
  void (*visible)(void *page, int visible);
  void (*focus)(void *page);
  void (*command)(void *page, uint8_t opcode, const char *url);
  void (*destroy)(void *page);
  void (*quit)(void);
} EidosChromiumApi;

// The UI library owns its EidosHost and returns zero if initialization fails.
typedef int (*EidosChromiumStart)(const EidosChromiumApi *api);
typedef void (*EidosChromiumStop)(void);
