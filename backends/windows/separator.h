#pragma once
#include <winrt/Microsoft.UI.Xaml.Markup.h>

namespace eidos_controls {
struct Separator {
  bool vertical;
  ui::Grid root;
  ui::Border line = xaml::Markup::XamlReader::Load(
      LR"(<Border xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
                  Background="{ThemeResource DividerStrokeColorDefaultBrush}"/>)")
                        .as<ui::Border>();
  xaml::XamlRoot::Changed_revoker changed;

  void resize(double scale) {
    if (vertical)
      line.Width(1.0 / scale);
    else
      line.Height(1.0 / scale);
  }

  using State = std::shared_ptr<Separator>;
  static bool create(void *, EidosBytes, EidosBytes bytes, EidosNativeCallbacks,
                     EidosNativeView *out) {
    Reader reader(bytes);
    auto axis = reader.integer(4);
    if (!reader.done() || axis > 1)
      return false;
    auto s = std::make_shared<Separator>();
    s->vertical = axis == 1;
    for (xaml::FrameworkElement view : {s->root.as<xaml::FrameworkElement>(),
                                        s->line.as<xaml::FrameworkElement>()}) {
      view.IsHitTestVisible(false);
      view.IsTabStop(false);
      view.UseLayoutRounding(true);
      xaml::Automation::AutomationProperties::SetAccessibilityView(
          view, xaml::Automation::Peers::AccessibilityView::Raw);
    }
    if (s->vertical)
      s->line.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    else
      s->line.VerticalAlignment(xaml::VerticalAlignment::Center);
    s->resize(1);
    s->root.Children().Append(s->line);
    auto weak = std::weak_ptr(s);
    s->root.Loaded([weak](auto const &, auto const &) {
      if (auto state = weak.lock()) {
        if (auto tree = state->root.XamlRoot()) {
          state->resize(tree.RasterizationScale());
          state->changed = tree.Changed(winrt::auto_revoke,
              [weak](auto const &source, auto const &) {
                if (auto current = weak.lock())
                  current->resize(source.RasterizationScale());
              });
        }
      }
    });
    s->root.Unloaded([weak](auto const &, auto const &) {
      if (auto state = weak.lock())
        state->changed.revoke();
    });
    *out = {s->root, new State(s),
            [](void *data, EidosBytes bytes) {
              Reader reader(bytes);
              return reader.integer(4) == (*static_cast<State *>(data))->vertical &&
                     reader.done();
            },
            [](void *data, float, float) -> EidosUiSize {
              return (*static_cast<State *>(data))->vertical ? EidosUiSize{1, 0}
                                                            : EidosUiSize{0, 1};
            },
            [](void *data) { delete static_cast<State *>(data); },
            [](void *) { return false; }, nullptr, nullptr};
    return true;
  }
};
} // namespace eidos_controls
