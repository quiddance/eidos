#include "native_extensions.h"
#include <climits>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

struct RangeControl {
  winrt::Microsoft::UI::Xaml::Controls::Slider view;
  EidosNativeCallbacks callbacks;
  double minimum = 0, maximum = 100, value = 0;
  bool updating = false;
};
static bool updateRange(void *state, EidosBytes bytes) {
  if (bytes.len != 24 || !bytes.data)
    return false;
  double values[3];
  std::memcpy(values, bytes.data, sizeof(values));
  if (!std::isfinite(values[0]) || !std::isfinite(values[1]) ||
      !std::isfinite(values[2]) || values[0] >= values[1] ||
      values[2] < values[0] || values[2] > values[1] || values[0] < INT_MIN ||
      values[1] > INT_MAX)
    return false;
  auto &range = **static_cast<std::shared_ptr<RangeControl> *>(state);
  range.minimum = values[0];
  range.maximum = values[1];
  range.value = values[2];
  range.updating = true;

  if (range.minimum > range.view.Maximum())
    range.view.Maximum(range.maximum);
  range.view.Minimum(range.minimum);
  range.view.Maximum(range.maximum);
  range.view.Value(range.value);
  range.updating = false;
  return true;
}
static EidosUiSize measureRange(void *, float, float) { return {200, 32}; }
static void disposeRange(void *state) {
  delete static_cast<std::shared_ptr<RangeControl> *>(state);
}
static bool createRange(void *, EidosBytes name, EidosBytes properties,
                        EidosNativeCallbacks callbacks, EidosNativeView *out) {
  auto range = std::make_shared<RangeControl>();
  range->callbacks = callbacks;
  if (!updateRange(&range, properties))
    return false;
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(
      range->view, winrt::to_hstring(std::string_view(
                       reinterpret_cast<char const *>(name.data), name.len)));
  range->view.ValueChanged(
      [weak = std::weak_ptr(range)](auto const &, auto const &args) {
        auto range = weak.lock();
        if (!range || range->updating || !range->view.IsEnabled())
          return;
        double value = args.NewValue();
        if (value == range->value)
          return;
        range->value = value;
        range->callbacks.emit(
            range->callbacks.context,
            {reinterpret_cast<const uint8_t *>(&value), sizeof value});
      });
  *out = {range->view, new std::shared_ptr<RangeControl>(range), updateRange,
          measureRange, disposeRange};
  return true;
}
void register_range_control(EidosNativeRegistry *registry) {
  if (!registry->add("dev.eidos.example.range", 1, createRange))
    throw std::runtime_error("duplicate range registration");
}
