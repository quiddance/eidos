#pragma once
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Windows.System.h>
namespace eidos_divider {
using namespace eidos_controls;
struct Divider {
  ui::Grid view;
  ui::Slider slider;
  ui::Border handle;
  Control range;
  uint32_t axis = 0, collapsed = 0, pointer = 0;
  double first = 0, second = 0, origin = 0, start = 0;
  bool dragging = false;
};
inline void cancel(Divider &d) {
  if (d.dragging) {
    d.dragging = false;
    d.handle.ReleasePointerCaptures();
  }
}
inline bool update(void *context, EidosBytes bytes) {
  auto &d = state<Divider>(context);
  Reader r(bytes);
  uint64_t revision = r.integer(8);
  uint32_t axis = (uint32_t)r.integer(4), collapsed = (uint32_t)r.integer(4);
  double position = r.number(), first = r.number(), second = r.number();
  if (!r.done() || !revision || axis > 1 || collapsed > 2 ||
      !std::isfinite(position) || position < 0 || position > 1 ||
      !std::isfinite(first) || !std::isfinite(second) || first < 0 ||
      second < 0)
    return false;
  if (d.range.revision != revision)
    cancel(d);
  if (!d.range.revision || d.axis != axis) {
    namespace input = winrt::Microsoft::UI::Input;
    using Shape = input::InputSystemCursorShape;
    if (auto element = d.handle.try_as<xaml::IUIElementProtected>())
      element.ProtectedCursor(input::InputSystemCursor::Create(
          axis ? Shape::SizeNorthSouth : Shape::SizeWestEast));
  }
  d.axis = axis;
  d.collapsed = collapsed;
  d.first = first;
  d.second = second;
  Updating guard(d.range.updating);
  d.range.revision = revision;
  d.range.value = position;
  d.slider.Orientation(axis ? ui::Orientation::Vertical
                            : ui::Orientation::Horizontal);
  d.slider.IsDirectionReversed(axis != 0);
  d.slider.Value(position);
  return true;
}
inline EidosUiSize measure(void *context, float width, float height) {
  auto &d = state<Divider>(context);
  return {width >= 0 ? width : (d.axis ? 24.f : 8.f),
          height >= 0 ? height : (d.axis ? 8.f : 24.f)};
}
inline void suspend(void *context, bool value) {
  auto &divider = state<Divider>(context);
  divider.slider.IsEnabled(!value);
  if (value)
    cancel(divider);
}
inline void dispose(void *context) {
  std::unique_ptr<Owner<Divider>> owner(static_cast<Owner<Divider> *>(context));
  cancel(**owner);
}
inline bool focus(void *context) {
  return state<Divider>(context).slider.Focus(xaml::FocusState::Programmatic);
}
inline xaml::FrameworkElement splitParent(Divider const &divider) {
  // Appearance wrappers share the handle's frame. Drag deltas use the split's
  // layout canvas.
  auto parent = divider.view.Parent();
  while (parent && !parent.try_as<ui::Canvas>())
    parent = xaml::Media::VisualTreeHelper::GetParent(parent);
  return parent.try_as<xaml::FrameworkElement>();
}
inline bool create(void *, EidosBytes name, EidosBytes props,
                   EidosNativeCallbacks callbacks, EidosNativeView *out) {
  auto d = std::make_shared<Divider>();
  d->range.view = d->slider;
  d->range.callbacks = callbacks;
  d->slider.Minimum(0);
  d->slider.Maximum(1);
  d->slider.SmallChange(.01);
  d->slider.LargeChange(.1);
  d->slider.StepFrequency(.000001);
  d->slider.MinWidth(0);
  d->slider.MinHeight(0);
  d->slider.Opacity(0);
  d->handle.ManipulationMode(xaml::Input::ManipulationModes::None);
  d->view.Children().Append(d->slider);
  d->view.Children().Append(d->handle);
  d->handle.Background(xaml::Media::SolidColorBrush({64, 128, 128, 128}));
  if (!label(d->slider, name) || !update(&d, props))
    return false;
  std::weak_ptr<Divider> weak = d;
  d->slider.GotFocus([weak](auto const &, auto const &) {
    if (auto d = weak.lock())
      d->handle.Background(xaml::Media::SolidColorBrush({255, 64, 128, 224}));
  });
  d->slider.LostFocus([weak](auto const &, auto const &) {
    if (auto d = weak.lock())
      d->handle.Background(xaml::Media::SolidColorBrush({64, 128, 128, 128}));
  });
  d->slider.PreviewKeyDown(
      [weak](auto const &, xaml::Input::KeyRoutedEventArgs const &args) {
        auto d = weak.lock();
        if (!d || !d->slider.IsEnabled())
          return;
        using Key = winrt::Windows::System::VirtualKey;
        auto key = args.Key();
        double value = d->range.value;
        if (key == Key::Home)
          value = 0;
        else if (key == Key::End)
          value = 1;
        else if (key == (d->axis ? Key::Up : Key::Left))
          value -= .01;
        else if (key == (d->axis ? Key::Down : Key::Right))
          value += .01;
        else
          return;
        args.Handled(true);
        emit_slider(d->range, value, d->collapsed);
      });
  d->slider.ValueChanged([weak](auto const &, auto const &a) {
    if (auto d = weak.lock())
      emit_slider(d->range, a.NewValue(), d->collapsed);
  });
  d->handle.PointerPressed(
      [weak](auto const &, xaml::Input::PointerRoutedEventArgs const &a) {
        auto d = weak.lock();
        if (!d || !d->slider.IsEnabled() || d->dragging)
          return;
        auto parent = splitParent(*d);
        if (!parent)
          return;
        auto point = a.GetCurrentPoint(parent).Position();
        auto origin = d->view.TransformToVisual(parent).TransformPoint({0, 0});
        d->start = d->axis ? point.Y : point.X;
        d->origin = d->axis ? origin.Y : origin.X;
        d->pointer = a.Pointer().PointerId();
        d->dragging = d->handle.CapturePointer(a.Pointer());
        d->slider.Focus(xaml::FocusState::Pointer);
        a.Handled(true);
      });
  auto move = [weak](xaml::Input::PointerRoutedEventArgs const &a,
                     bool finish) {
    auto d = weak.lock();
    if (!d || !d->dragging || d->pointer != a.Pointer().PointerId())
      return;
    auto parent = splitParent(*d);
    if (!parent) {
      cancel(*d);
      return;
    }
    auto point = a.GetCurrentPoint(parent).Position();
    double span = (d->axis ? parent.ActualHeight() : parent.ActualWidth()) - 8 -
                  d->first - d->second;
    if (span > 0)
      emit_slider(
          d->range,
          (d->origin + (d->axis ? point.Y : point.X) - d->start - d->first) /
              span,
          d->collapsed);
    if (finish)
      cancel(*d);
    a.Handled(true);
  };
  d->handle.PointerMoved(
      [move](auto const &, auto const &a) { move(a, false); });
  d->handle.PointerReleased(
      [move](auto const &, auto const &a) { move(a, true); });
  d->handle.PointerCanceled([weak](auto const &, auto const &) {
    if (auto d = weak.lock())
      cancel(*d);
  });
  d->handle.PointerCaptureLost([weak](auto const &, auto const &) {
    if (auto d = weak.lock())
      d->dragging = false;
  });
  *out = {
      d->view, new Owner<Divider>(d), update, measure, dispose, focus, nullptr,
      suspend};
  return true;
}
} // namespace eidos_divider
