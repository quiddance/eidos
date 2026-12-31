#pragma once
#include "runtime.h"
#include <optional>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.UI.ViewManagement.h>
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
      contrast = accessibility.HighContrastChanged(invalidate);
      colors = settings.ColorValuesChanged(invalidate);
    } catch (...) {
      unsubscribe();
      throw;
    }
  }
  ~Environment() { unsubscribe(); }
  void report(EidosHost &host) {
    using winrt::Windows::UI::ViewManagement::UIColorType;
    auto rgba = [this](UIColorType type) {
      auto c = settings.GetColorValue(type);
      return (uint32_t(c.R) << 24) | (uint32_t(c.G) << 16) |
             (uint32_t(c.B) << 8) | uint32_t(c.A);
    };
    uint32_t data[] = {2,
                       root.ActualTheme() == xaml::ElementTheme::Dark ? 2u : 1u,
                       settings.AnimationsEnabled() ? 1u : 2u,
                       accessibility.HighContrast() ? 1u : 0u,
                       rgba(UIColorType::Foreground),
                       rgba(UIColorType::Background)};
    host.check(eidos_ui_environment(
        host.app, {reinterpret_cast<uint8_t *>(data), sizeof data}));
  }
};
