#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#undef GetCurrentTime
#include "eidos_ui.h"
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <winrt/Microsoft.UI.Xaml.h>

// UI-thread callbacks. emit copies bytes and schedules a later delivery;
// invalidate schedules remeasurement. Stop all callbacks before dispose
// returns.
struct EidosNativeCallbacks {
  void *context;
  void (*emit)(void *, EidosBytes);
  void (*invalidate)(void *);
};
struct EidosNativeView {
  winrt::Microsoft::UI::Xaml::FrameworkElement view{nullptr};
  void *state = nullptr;
  bool (*update)(void *, EidosBytes) = nullptr;
  EidosUiSize (*measure)(void *, float, float) = nullptr;
  // The host detaches the element and releases its reference.
  void (*dispose)(void *) = nullptr;
  bool (*request_focus)(void *) = nullptr;
  uint32_t (*keyboard_state)(void *) = nullptr;
  void (*suspend)(void *, bool) = nullptr;
};
using EidosNativeFactory = bool (*)(void *, EidosBytes, EidosBytes,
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
