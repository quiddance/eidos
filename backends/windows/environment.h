#pragma once
#include "eidos_ui.h"
#include <array>
#include <atomic>
#include <memory>
#include <roapi.h>
#include <windows.h>
#include <windows.ui.viewmanagement.h>
#include <wrl.h>
#include <wrl/wrappers/corewrappers.h>
#pragma comment(lib, "runtimeobject.lib")

namespace eidos_environment {
namespace vm = ABI::Windows::UI::ViewManagement;
using Microsoft::WRL::ComPtr;
struct Wake {
  HWND window;
  UINT_PTR generation;
  std::atomic<bool> dirty{true}, closed{false};
  Wake(HWND value, UINT_PTR token) : window(value), generation(token) {}
  void mark() {
    if (!closed.load() && !dirty.exchange(true))
      PostMessageW(window, WM_APP + 2, generation, 0);
  }
};
struct Observation {
  std::shared_ptr<Wake> wake;
  ComPtr<vm::IUISettings> settings;
  ComPtr<vm::IUISettings3> colors;
  ComPtr<vm::IUISettings6> animations;
  EventRegistrationToken colorToken{}, motionToken{};
  bool colorAttached = false, motionAttached = false, initialized = false,
       delivered = false;
  std::array<uint8_t, 12> previous{};
  Observation(HWND window, UINT_PTR generation)
      : wake(std::make_shared<Wake>(window, generation)) {
    HRESULT result = RoInitialize(RO_INIT_SINGLETHREADED);
    if (result == RPC_E_CHANGED_MODE)
      result = RoInitialize(RO_INIT_MULTITHREADED);
    initialized = SUCCEEDED(result);
    if (!initialized)
      return;
    ComPtr<IInspectable> instance;
    if (FAILED(RoActivateInstance(
            Microsoft::WRL::Wrappers::HStringReference(
                RuntimeClass_Windows_UI_ViewManagement_UISettings)
                .Get(),
            &instance)) ||
        FAILED(instance.As(&settings)))
      return;
    instance.As(&colors);
    instance.As(&animations);
    std::weak_ptr<Wake> weak = wake;
    if (colors) {
      auto handler =
          Microsoft::WRL::Callback<ABI::Windows::Foundation::ITypedEventHandler<
              vm::UISettings *, IInspectable *>>(
              [weak](vm::IUISettings *, IInspectable *) -> HRESULT {
                if (auto state = weak.lock())
                  state->mark();
                return S_OK;
              });
      if (handler)
        colorAttached = SUCCEEDED(
            colors->add_ColorValuesChanged(handler.Get(), &colorToken));
    }
    if (animations) {
      auto handler =
          Microsoft::WRL::Callback<ABI::Windows::Foundation::ITypedEventHandler<
              vm::UISettings *,
              vm::UISettingsAnimationsEnabledChangedEventArgs *>>(
              [weak](vm::IUISettings *,
                     vm::IUISettingsAnimationsEnabledChangedEventArgs *)
                  -> HRESULT {
                if (auto state = weak.lock())
                  state->mark();
                return S_OK;
              });
      if (handler)
        motionAttached = SUCCEEDED(animations->add_AnimationsEnabledChanged(
            handler.Get(), &motionToken));
    }
  }
  std::array<uint8_t, 12> read() const {
    uint32_t color = 0, motion = 0;
    ABI::Windows::UI::Color foreground{};
    if (colors && SUCCEEDED(colors->GetColorValue(vm::UIColorType_Foreground,
                                                  &foreground))) {
      // Microsoft's documented Win32 UISettings foreground classification.
      color = 5u * foreground.G + 2u * foreground.R + foreground.B > 8u * 128u
                  ? 2
                  : 1;
    }
    boolean enabled = false;
    if (settings && SUCCEEDED(settings->get_AnimationsEnabled(&enabled)))
      motion = enabled ? 1 : 2;
    std::array<uint8_t, 12> bytes{};
    uint32_t values[]{1, color, motion};
    for (unsigned field = 0; field < 3; field++)
      for (unsigned i = 0; i < 4; i++)
        bytes[field * 4 + i] = uint8_t(values[field] >> (i * 8));
    return bytes;
  }
  int deliver(EidosUi *app) {
    if (wake->closed || !wake->dirty.exchange(false))
      return 1;
    auto bytes = read();
    if (delivered && previous == bytes)
      return 1;
    previous = bytes;
    delivered = true;
    return eidos_ui_environment(app, {bytes.data(), bytes.size()});
  }
  void close() {
    if (wake->closed.exchange(true))
      return;
    if (colorAttached)
      colors->remove_ColorValuesChanged(colorToken);
    if (motionAttached)
      animations->remove_AnimationsEnabledChanged(motionToken);
    colorAttached = motionAttached = false;
    animations.Reset();
    colors.Reset();
    settings.Reset();
    if (initialized) {
      RoUninitialize();
      initialized = false;
    }
  }
  ~Observation() { close(); }
};
} // namespace eidos_environment
