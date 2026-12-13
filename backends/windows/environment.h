#pragma once
#include "runtime.h"
#include <winrt/Windows.UI.ViewManagement.h>
struct Environment {
  winrt::Windows::UI::ViewManagement::UISettings settings;
  winrt::event_token theme{}, motion{}, scale{}, loaded{}, unloaded{},
      changed{};
  controls::Canvas root;
  xaml::XamlRoot tree{nullptr};
  double rasterScale = 0;
  void detach() {
    if (tree)
      tree.Changed(changed);
    tree = nullptr;
  }
  explicit Environment(EidosHost &host) : root(host.root) {
    // UISettings may notify a worker. Resolve the weak host only on its
    // dispatcher.
    auto invalidate = [weak = host.weak_from_this(),
                       queue = host.queue](auto const &, auto const &) {
      queue.TryEnqueue([weak] {
        if (auto h = weak.lock(); h && !h->stopped) {
          h->defer([](EidosHost &live) {
            live.environment->report(live);
            ++live.textEpoch;
            live.check(eidos_ui_invalidate_measurements(live.app));
            live.flush();
          });
        }
      });
    };
    // Detached controls can report text-only sizes before XAML applies
    // templates.
    loaded =
        root.Loaded([this, invalidate](auto const &sender, auto const &args) {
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
  }
  ~Environment() {
    detach();
    root.Loaded(loaded);
    root.Unloaded(unloaded);
    root.ActualThemeChanged(theme);
    settings.AnimationsEnabledChanged(motion);
    settings.TextScaleFactorChanged(scale);
  }
  void report(EidosHost &host) {
    uint32_t data[] = {1,
                       root.ActualTheme() == xaml::ElementTheme::Dark ? 2u : 1u,
                       settings.AnimationsEnabled() ? 1u : 2u};
    host.check(eidos_ui_environment(
        host.app, {reinterpret_cast<uint8_t *>(data), sizeof data}));
  }
};
