#pragma once
#include "focus.h"
#include "runtime.h"
#include <stdexcept>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.h>

namespace eidos_appearance {
enum Property : uint32_t {
  Background = 1,
  Foreground = 2,
  Border = 4,
  FontSize = 8,
  BorderWidth = 16,
  Radius = 32,
  Opacity = 64
};
inline xaml::Media::SolidColorBrush brush(uint32_t rgba) {
  return xaml::Media::SolidColorBrush({uint8_t(rgba), uint8_t(rgba >> 24),
                                       uint8_t(rgba >> 16),
                                       uint8_t(rgba >> 8)});
}
constexpr uint32_t Text = Foreground | FontSize;
constexpr uint32_t Stroke = Border | BorderWidth | Radius;

inline uint32_t changes(EidosAppearance const &before,
                        EidosAppearance const &value) {
  uint32_t changed = before.mask ^ value.mask;
  if (before.foreground_rgba != value.foreground_rgba)
    changed |= Foreground;
  if (before.background_rgba != value.background_rgba)
    changed |= Background;
  if (before.border_rgba != value.border_rgba)
    changed |= Border;
  if (before.font_size != value.font_size)
    changed |= FontSize;
  if (before.border_width != value.border_width)
    changed |= BorderWidth;
  if (before.corner_radius != value.corner_radius)
    changed |= Radius;
  if (before.opacity != value.opacity)
    changed |= Opacity;
  return changed & (before.mask | value.mask);
}
template <class T>
void text(T const &view, uint32_t changed, EidosAppearance const &value) {
  if (changed & Foreground) {
    if (value.mask & Foreground)
      view.Foreground(brush(value.foreground_rgba));
    else
      view.ClearValue(T::ForegroundProperty());
  }
  if (changed & FontSize) {
    if (value.mask & FontSize)
      view.FontSize(value.font_size);
    else
      view.ClearValue(T::FontSizeProperty());
  }
}
template <class T>
void stroke(T const &view, uint32_t changed, EidosAppearance const &value) {
  if (changed & Border) {
    if (value.mask & Border)
      view.BorderBrush(brush(value.border_rgba));
    else
      view.ClearValue(T::BorderBrushProperty());
  }
  if (changed & BorderWidth) {
    if (value.mask & BorderWidth) {
      double w = value.border_width;
      view.BorderThickness({w, w, w, w});
    } else
      view.ClearValue(T::BorderThicknessProperty());
  }
  if (changed & Radius) {
    if (value.mask & Radius) {
      double r = value.corner_radius;
      view.CornerRadius({r, r, r, r});
    } else
      view.ClearValue(T::CornerRadiusProperty());
  }
}
template <class T>
void background(T const &view, EidosAppearance const &value) {
  if (value.mask & Background)
    view.Background(brush(value.background_rgba));
  else
    view.ClearValue(T::BackgroundProperty());
}

// Keep the border outside the Taffy layout and out of the input tree. The
// original element remains the target for measurement, focus and events.
inline void decorate(EidosHost &host, EidosHost::Node &n) {
  auto parent = n.parent < 0 ? host.root : host.nodes.at(n.parent).content;
  auto children = parent.Children();
  uint32_t index;
  if (!children.IndexOf(n.view, index))
    throw std::runtime_error("Detached Eidos element");
  controls::Grid grid;
  controls::Border outline;
  outline.IsHitTestVisible(false);
  if (n.disabled) {
    grid.IsHitTestVisible(false);
    n.view.ClearValue(xaml::UIElement::IsHitTestVisibleProperty());
  }
  grid.Width(n.view.Width());
  grid.Height(n.view.Height());
  controls::Canvas::SetLeft(grid, controls::Canvas::GetLeft(n.view));
  controls::Canvas::SetTop(grid, controls::Canvas::GetTop(n.view));
  if (n.appearance.mask & Opacity)
    n.view.ClearValue(xaml::UIElement::OpacityProperty());
  // Adding the first border to a live layout can temporarily detach an
  // editor below it. Restore focus only when it belonged to this subtree.
  xaml::UIElement restore{nullptr};
  if (n.view.IsLoaded()) {
    auto focused = eidos_focus::focused(&host);
    for (auto cursor = focused; cursor; cursor = eidos_focus::parent(cursor)) {
      if (cursor == n.view) {
        restore = focused.try_as<xaml::UIElement>();
        break;
      }
    }
  }
  auto state = restore ? restore.FocusState() : xaml::FocusState::Unfocused;
  children.RemoveAt(index);
  grid.Children().Append(n.view);
  grid.Children().Append(outline);
  children.InsertAt(index, grid);
  n.decoration = grid;
  if (restore && state != xaml::FocusState::Unfocused &&
      restore.FocusState() == xaml::FocusState::Unfocused)
    restore.Focus(state);
}
} // namespace eidos_appearance

inline void appearance(EidosHost &host, EidosHost::Node &node,
                       EidosAppearance value) {
  using namespace eidos_appearance;
  auto changed = changes(node.appearance, value);
  // Independent opacity animation needs only the mounted element.
  if (changed & (Text | Stroke | Background)) {
    if (auto control = node.view.try_as<controls::Control>()) {
      text(control, changed, value);
      if (changed & Background)
        background(control, value);
      stroke(control, changed, value);
    } else {
      if (changed & Text)
        if (auto label = node.view.try_as<controls::TextBlock>())
          text(label, changed, value);
      auto panel = (changed & Background) ? node.view.try_as<controls::Panel>()
                                          : nullptr;
      if (!node.decoration &&
          (changed & value.mask & (Stroke | (panel ? 0u : Background)))) {
        decorate(host, node);
        // The old opacity was cleared when the wrapper took ownership.
        changed |= value.mask & Opacity;
      }
      if (changed & Background) {
        if (!panel)
          background(node.decoration.as<controls::Panel>(), value);
        else if (node.kind == EIDOS_UI_CANVAS && !(value.mask & Background))
          panel.Background(brush(0)); // Keep transparent pixels hit-testable.
        else
          background(panel, value);
      }
      if (node.decoration && (changed & Stroke)) {
        auto outline =
            node.decoration.Children().GetAt(1).as<controls::Border>();
        stroke(outline, changed, value);
        if (changed & Radius) {
          if (value.mask & Radius) {
            double r = value.corner_radius;
            node.decoration.CornerRadius({r, r, r, r});
          } else
            node.decoration.ClearValue(controls::Grid::CornerRadiusProperty());
        }
      }
    }
  }
  if (changed & Opacity) {
    if (!(value.mask & Opacity))
      node.mounted().ClearValue(xaml::UIElement::OpacityProperty());
    else if (node.decoration)
      node.decoration.Opacity(value.opacity);
    else
      node.view.Opacity(value.opacity);
  }
  node.appearance = value;
}

inline void syncEnabled(EidosHost &host) {
  for (auto &[id, node] : host.nodes) {
    bool enabled = eidos_focus::enabled(&host, node);
    if (node.disabled == !enabled)
      continue;
    node.disabled = !enabled;
    if (auto control = node.view.try_as<controls::Control>()) {
      if (enabled)
        control.ClearValue(controls::Control::IsEnabledProperty());
      else
        control.IsEnabled(false);
    } else {
      if (enabled)
        node.mounted().ClearValue(xaml::UIElement::IsHitTestVisibleProperty());
      else
        node.mounted().IsHitTestVisible(false);
    }
    if (node.native.suspend)
      node.native.suspend(node.native.state, !enabled);
  }
}
