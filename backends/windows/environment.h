#pragma once
#include "runtime.h"
#include <cstdio>
#include <optional>
#include <string>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.UI.ViewManagement.h>

namespace eidos_environment {
template <class F>
auto withContext(char const *operation, F call) {
  try {
    return call();
  } catch (winrt::hresult_error const &error) {
    char code[11];
    std::snprintf(code, sizeof code, "0x%08X", static_cast<unsigned>(error.code()));
    auto detail = std::string(operation) + " (" + code + "): " +
                  winrt::to_string(error.message());
    throw winrt::hresult_error(error.code(), winrt::to_hstring(detail));
  }
}

template <class F>
std::optional<winrt::event_token> optionalSubscription(char const *operation,
                                                       F subscribe) {
  return withContext(operation, [&]() -> std::optional<winrt::event_token> {
    try {
      return subscribe();
    } catch (winrt::hresult_error const &error) {
      if (error.code() == HRESULT_FROM_WIN32(ERROR_NOT_FOUND))
        return std::nullopt;
      throw;
    }
  });
}
} // namespace eidos_environment

struct Environment {
  winrt::Windows::UI::ViewManagement::UISettings settings;
  winrt::Windows::UI::ViewManagement::AccessibilitySettings accessibility;
  std::optional<winrt::event_token> theme, motion, scale, loaded, unloaded,
      changed, contrast, colors;
  controls::Canvas root;
  xaml::XamlRoot tree{nullptr};
  double rasterScale = 0;
  bool pending = false;
  void detach() {
    if (changed)
      tree.Changed(*changed);
    changed.reset();
    tree = nullptr;
  }
  void unsubscribe() {
    detach();
    if (loaded) root.Loaded(*loaded);
    if (unloaded) root.Unloaded(*unloaded);
    if (theme) root.ActualThemeChanged(*theme);
    if (motion) settings.AnimationsEnabledChanged(*motion);
    if (scale) settings.TextScaleFactorChanged(*scale);
    if (contrast) accessibility.HighContrastChanged(*contrast);
    if (colors) settings.ColorValuesChanged(*colors);
  }
  explicit Environment(EidosHost &host) : root(host.root) {
    // Settings may notify a worker. Coalesce overlapping theme, contrast and
    // palette changes only after resolving the host on its UI dispatcher.
    auto invalidate = [weak = host.weak_from_this(),
                       queue = host.queue](auto const &, auto const &) {
      queue.TryEnqueue([weak] {
        auto h = weak.lock();
        if (!h || h->stopped || !h->environment || h->environment->pending)
          return;
        h->environment->pending = true;
        h->defer([](EidosHost &live) {
          live.environment->pending = false;
          live.environment->report(live);
          ++live.textEpoch;
          live.check(eidos_ui_invalidate_measurements(live.app));
          live.flush();
        });
      });
    };
    try {
      // Detached controls can report text-only sizes before XAML applies
      // templates.
      loaded = root.Loaded([this, invalidate](auto const &sender, auto const &args) {
        detach();
        tree = root.XamlRoot();
        if (tree) {
          rasterScale = tree.RasterizationScale();
          changed = tree.Changed(
              [this, invalidate](auto const &source, auto const &event) {
                if (rasterScale != source.RasterizationScale()) {
                  rasterScale = source.RasterizationScale();
                  invalidate(source, event);
                }
              });
        }
        invalidate(sender, args);
      });
      unloaded = root.Unloaded([this](auto const &, auto const &) { detach(); });
      theme = root.ActualThemeChanged(invalidate);
      motion = settings.AnimationsEnabledChanged(invalidate);
      scale = settings.TextScaleFactorChanged(invalidate);
      contrast = eidos_environment::optionalSubscription(
          "AccessibilitySettings.HighContrastChanged",
          [&] { return accessibility.HighContrastChanged(invalidate); });
      colors = eidos_environment::optionalSubscription(
          "UISettings.ColorValuesChanged",
          [&] { return settings.ColorValuesChanged(invalidate); });
    } catch (...) {
      unsubscribe();
      throw;
    }
  }
  ~Environment() { unsubscribe(); }
  void report(EidosHost &host) {
    using winrt::Windows::UI::ViewManagement::UIColorType;
    auto rgba = [this](UIColorType type) {
      auto c = eidos_environment::withContext(
          type == UIColorType::Foreground ? "UISettings.GetColorValue(Foreground)"
                                          : "UISettings.GetColorValue(Background)",
          [&] { return settings.GetColorValue(type); });
      return (uint32_t(c.R) << 24) | (uint32_t(c.G) << 16) |
             (uint32_t(c.B) << 8) | uint32_t(c.A);
    };
    auto highContrast = eidos_environment::withContext(
        "AccessibilitySettings.HighContrast", [&] { return accessibility.HighContrast(); });
    uint32_t data[] = {2,
                       root.ActualTheme() == xaml::ElementTheme::Dark ? 2u : 1u,
                       settings.AnimationsEnabled() ? 1u : 2u,
                       highContrast ? 1u : 0u,
                       rgba(UIColorType::Foreground),
                       rgba(UIColorType::Background)};
    host.check(eidos_ui_environment(
        host.app, {reinterpret_cast<uint8_t *>(data), sizeof data}));
  }
};
