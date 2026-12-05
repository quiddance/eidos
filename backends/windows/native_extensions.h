#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "eidos_ui.h"
#include <map>
#include <string>
#include <utility>

// UI-thread callbacks. emit copies bytes and schedules a later delivery;
// invalidate schedules remeasurement. Stop all callbacks before dispose
// returns.
struct EidosNativeCallbacks {
  void *context;
  void (*emit)(void *, EidosBytes);
  void (*invalidate)(void *);
};
struct EidosNativeView {
  HWND view = nullptr;
  void *state = nullptr;
  bool (*update)(void *, EidosBytes) = nullptr;
  EidosUiSize (*measure)(void *, float, float) = nullptr;
  // Releases extension state, not HWND; the host destroys the native view.
  void (*dispose)(void *) = nullptr;
  bool (*request_focus)(void *) = nullptr;
  uint32_t (*keyboard_state)(void *) = nullptr;
};
using EidosNativeFactory = bool (*)(void *, HWND, EidosBytes, EidosBytes,
                                    EidosNativeCallbacks, EidosNativeView *);
struct EidosNativeRegistry {
  struct Factory {
    EidosNativeFactory create;
    void *context;
  };
  std::map<std::pair<std::string, uint32_t>, Factory> factories;
  bool add(std::string name, uint32_t version, EidosNativeFactory factory,
           void *context = nullptr) {
    return !name.empty() && version && factory &&
           factories
               .emplace(std::make_pair(std::move(name), version),
                        Factory{factory, context})
               .second;
  }
};
struct EidosHost;
// Existing applications initialize COM on their UI thread and own the parent
// and event loop. create transfers app ownership, including failure. Host owns
// Pass null app to construct the linked application factory. Host owns
// only a child HWND; disposing it does not terminate the embedding
// application's loop.
#ifdef EIDOS_HOST_EXPORTS
#define EIDOS_HOST_API __declspec(dllexport)
#else
#define EIDOS_HOST_API __declspec(dllimport)
#endif
extern "C" {
EIDOS_HOST_API EidosHost *
eidos_windows_host_create(HWND parent, EidosUi *app,
                          const EidosNativeRegistry *registry);
EIDOS_HOST_API HWND eidos_windows_host_root(EidosHost *host);
EIDOS_HOST_API int eidos_windows_host_resize(EidosHost *host, int width_pixels,
                                             int height_pixels);
EIDOS_HOST_API int eidos_windows_host_drain(EidosHost *host);
EIDOS_HOST_API int eidos_windows_host_preprocess_message(EidosHost *host, const MSG *message);
EIDOS_HOST_API int eidos_windows_host_lifecycle(EidosHost *host,
                                                uint32_t event);
EIDOS_HOST_API void eidos_windows_host_dispose(EidosHost *host);
EIDOS_HOST_API const char *eidos_windows_host_error();
}
