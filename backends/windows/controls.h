#pragma once
#include "native_extensions.h"
#include <algorithm>
#include <bit>
#include <stdexcept>
#include <cmath>
#include <cstring>
#include <set>
#include <vector>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.h>
namespace eidos_controls {
namespace xaml = winrt::Microsoft::UI::Xaml;
namespace ui = xaml::Controls;
constexpr int Positions = 1048576;
struct Reader {
  EidosBytes bytes;
  size_t offset = 0;
  bool valid = true;
  explicit Reader(EidosBytes value) : bytes(value) {
    valid = value.data && value.len <= 1048576;
  }
  uint64_t integer(size_t size) {
    if (!valid || size > bytes.len - offset) {
      valid = false;
      return 0;
    }
    uint64_t result = 0;
    for (size_t i = 0; i < size; ++i)
      result |= uint64_t(bytes.data[offset++]) << (i * 8);
    return result;
  }
  double number() {
    uint64_t bits = integer(8);
    double value;
    std::memcpy(&value, &bits, 8);
    return value;
  }
  std::wstring text(size_t size, size_t maximum, bool nonempty) {
    if (!valid || size > maximum || size > bytes.len - offset ||
        (nonempty && !size)) {
      valid = false;
      return {};
    }
    auto *data = reinterpret_cast<const char *>(bytes.data + offset);
    if (std::memchr(data, 0, size)) {
      valid = false;
      return {};
    }
    int count = size ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data,
                                           (int)size, nullptr, 0)
                     : 0;
    if (size && !count) {
      valid = false;
      return {};
    }
    std::wstring result(count, L'\0');
    if (count)
      MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data, (int)size,
                          result.data(), count);
    offset += size;
    return result;
  }
  bool done() const { return valid && offset == bytes.len; }
};
inline void setFontGlyph(ui::FontIcon const &icon, EidosCommand const &c, double size) {
  Reader familyBytes(c.text), glyphBytes(c.label);
  auto family = familyBytes.text(c.text.len, 4096, true);
  auto glyph = glyphBytes.text(c.label.len, 4, true);
  if (!familyBytes.done() || !glyphBytes.done() ||
      (glyph.size() != 1 && !(glyph.size() == 2 && IS_SURROGATE_PAIR(glyph[0], glyph[1]))))
    throw std::invalid_argument("Invalid font icon");
  icon.FontFamily(xaml::Media::FontFamily(winrt::hstring(family)));
  icon.FontSize(size);
  icon.IsTextScaleFactorEnabled(false);
  icon.Glyph(glyph);
}
inline void decorativeFontIcon(ui::FontIcon const &icon, EidosCommand const &c) {
  if (!c.index || c.index > 4096000)
    throw std::invalid_argument("Invalid decorative font size");
  setFontGlyph(icon, c, c.index / 1000.0);
  icon.MirroredWhenRightToLeft(false);
  icon.IsHitTestVisible(false);
  icon.IsTabStop(false);
  xaml::Automation::AutomationProperties::SetAccessibilityView(
      icon, xaml::Automation::Peers::AccessibilityView::Raw);
}

// Change the two independent presentation properties in place. In particular,
// do not replace the editor or disturb ItemsSource and the current selection.
inline void searchPresentation(ui::AutoSuggestBox const &box, EidosCommand const &c) {
  const float size = std::bit_cast<float>(c.index);
  if (!std::isfinite(size) || size <= 0)
    throw std::invalid_argument("Invalid search field dimension");
  if (c.op == EIDOS_SET_MAX_SUGGESTION_LIST_HEIGHT) {
    box.MaxSuggestionListHeight(size);
    return;
  }
  if (c.op != EIDOS_SET_QUERY_ICON)
    throw std::invalid_argument("Invalid search field icon");
  ui::FontIcon icon;
  setFontGlyph(icon, c, size);
  box.QueryIcon(icon);
}
inline void put(uint8_t *bytes, uint64_t value, size_t count) {
  for (size_t i = 0; i < count; ++i)
    bytes[i] = uint8_t(value >> (i * 8));
}

inline bool label(xaml::FrameworkElement const &view, EidosBytes bytes) {
  if (!bytes.len)
    return true;
  Reader reader(bytes);
  auto name = reader.text(bytes.len, 1048576, false);
  if (!reader.done())
    return false;
  xaml::Automation::AutomationProperties::SetName(view, name);
  return true;
}
struct Updating {
  bool &flag;
  bool previous;
  explicit Updating(bool &target)
      : flag(target), previous(std::exchange(target, true)) {}
  ~Updating() { flag = previous; }
};
template <class T> using Owner = std::shared_ptr<T>;
template <class T> T &state(void *data) {
  return **static_cast<Owner<T> *>(data);
}
template <class T> void dispose(void *data) {
  delete static_cast<Owner<T> *>(data);
}
enum class Kind { Slider, Progress, Choice, Segmented, Tabs, Toolbar };
struct Control {
  ui::Control view{nullptr};
  Kind kind;
  EidosNativeCallbacks callbacks{};
  uint64_t revision = 0;
  double min = 0, max = 1, value = 0, step = 0;
  bool updating = false, suspended = false, indeterminate = false;
  bool progressOptions = false, decorative = false;
  float choiceWidth = 0;
  double choiceFontSize = 0;
  winrt::hstring choiceFamily;
  int selected = -1;
  std::vector<std::wstring> keys, labels;
};
inline bool valid_range(double min, double max, double value, double step) {
  double width = max - min;
  if (!std::isfinite(min) || !std::isfinite(max) || !std::isfinite(value) ||
      !std::isfinite(width) || min >= max || value < min || value > max ||
      !std::isfinite(step) || step < 0)
    return false;
  if (step == 0)
    return true;
  double magnitude = std::max({std::abs(min), std::abs(max), width});
  double next = std::nextafter(magnitude, INFINITY);
  double spacing = std::isfinite(next)
                       ? next - magnitude
                       : magnitude - std::nextafter(magnitude, 0.);
  return std::ceil(width / step) <= Positions && step >= spacing &&
         min + step > min && max - step < max;
}
inline double increment(double min, double max, double step, bool page) {
  if (step)
    return step;
  double width = max - min,
         magnitude = std::max({std::abs(min), std::abs(max), width});
  double next = std::nextafter(magnitude, INFINITY);
  double spacing = std::isfinite(next)
                       ? next - magnitude
                       : magnitude - std::nextafter(magnitude, 0.);
  return std::min(width, std::max(width / (page ? 10. : 100.), spacing));
}
inline double snap(const Control &c, double value) {
  value = std::clamp(value, c.min, c.max);
  if (!c.step)
    return value;
  double index = std::floor((value - c.min) / c.step);
  double lower = std::clamp(c.min + index * c.step, c.min, c.max);
  double upper = std::clamp(c.min + (index + 1) * c.step, c.min, c.max);
  return value - lower < upper - value ? lower : upper;
}

inline void emit_slider(Control &c, double value, bool force = false) {
  if (c.updating || c.suspended || !c.view.IsEnabled() || !std::isfinite(value))
    return;
  value = snap(c, value);
  {
    Updating guard(c.updating);
    auto slider = c.view.as<ui::Slider>();
    if (value != slider.Value())
      slider.Value(value);
  }
  if (value == c.value && !force)
    return;
  c.value = value;
  uint8_t bytes[16];
  uint64_t bits;
  std::memcpy(&bits, &value, 8);
  put(bytes, c.revision, 8);
  put(bytes + 8, bits, 8);
  c.callbacks.emit(c.callbacks.context, {bytes, sizeof bytes});
}
inline bool update(void *data, EidosBytes bytes) {
  auto &c = state<Control>(data);
  Updating guard(c.updating);
  Reader reader(bytes);
  if (c.kind == Kind::Slider) {
    auto revision = reader.integer(8);
    double min = reader.number(), max = reader.number(),
           value = reader.number(), step = reader.number();
    if (!reader.done() || !revision || !valid_range(min, max, value, step))
      return false;

    c.revision = revision;
    c.min = min;
    c.max = max;
    c.value = value;
    c.step = step;
    auto slider = c.view.as<ui::Slider>();
    if (min > slider.Maximum())
      slider.Maximum(max);
    slider.Minimum(min);
    slider.Maximum(max);
    slider.SmallChange(increment(min, max, step, false));
    slider.LargeChange(increment(min, max, step, true));
    slider.StepFrequency(
        step ? step
             : std::max((max - min) / Positions,
                        std::numeric_limits<double>::denorm_min()));
    slider.Value(value);
  } else if (c.kind == Kind::Progress) {
    auto mode = reader.integer(4);
    double value = reader.number();
    const bool unknown = mode == 1 || mode == 3 || mode == 4;
    if (!reader.done() || mode > (c.progressOptions ? 4u : 1u) ||
        !std::isfinite(value) || value < 0 || value > 1 || (unknown && value != 0))
      return false;

    using AX = xaml::Automation::AutomationProperties;
    auto progress = c.view.as<ui::ProgressBar>();
    // Hide the range peer before showing an empty track, and restore it
    // only after the new value or indeterminate state is in place.
    if (mode >= 2 && !c.decorative)
      AX::SetAccessibilityView(progress, xaml::Automation::Peers::AccessibilityView::Raw);
    progress.Maximum(1);
    c.indeterminate = mode == 1 || mode == 3;
    progress.IsIndeterminate(!c.suspended && c.indeterminate);
    progress.Value(value);
    if (mode < 2 && c.decorative)
      progress.ClearValue(AX::AccessibilityViewProperty());
    c.decorative = mode >= 2;
  } else {
    auto revision = reader.integer(8), count = reader.integer(4),
         selected = reader.integer(4);
    if (!revision || count > 4096 ||
        (selected != UINT32_MAX && selected >= count))
      return false;
    std::vector<std::wstring> keys, labels;
    std::set<std::wstring> unique;
    for (uint64_t i = 0; i < count && reader.valid; ++i) {
      size_t keySize = reader.integer(4), labelSize = reader.integer(4);
      auto key = reader.text(keySize, 256, true),
           label = reader.text(labelSize, 4096, false);
      if (!unique.insert(key).second)
        return false;
      keys.push_back(std::move(key));
      labels.push_back(std::move(label));
    }
    if (!reader.done())
      return false;
    bool changed = keys != c.keys || labels != c.labels;
    if (c.revision && revision == c.revision && changed)
      return false;

    if (c.kind == Kind::Toolbar) {
      if (selected != UINT32_MAX) return false;
      if (!changed && c.revision == revision) return true;
      auto bar = c.view.as<ui::CommandBar>();
      bar.IsOpen(false);
      auto items = bar.PrimaryCommands();
      items.Clear();
      std::weak_ptr<Control> weak = *static_cast<Owner<Control> *>(data);
      for (uint32_t i = 0; i < labels.size(); ++i) {
        if (labels[i].empty()) {
          items.Append(ui::AppBarSeparator{});
          continue;
        }
        ui::AppBarButton button;
        button.Label(labels[i]);
        button.Click([weak, revision, i](auto const &, auto const &) {
          auto owner = weak.lock();
          if (!owner || owner->updating || owner->suspended ||
              !owner->view.IsEnabled() || owner->revision != revision) return;
          uint8_t bytes[12];
          put(bytes, revision, 8);
          put(bytes + 8, i, 4);
          owner->callbacks.emit(owner->callbacks.context, {bytes, sizeof bytes});
        });
        items.Append(button);
      }
      c.keys = std::move(keys);
      c.labels = std::move(labels);
      c.revision = revision;
      return true;
    }
    if (c.kind == Kind::Segmented || c.kind == Kind::Tabs) {
      auto bar = c.view.as<ui::SelectorBar>();
      auto items = bar.Items();
      if (changed) {
        items.Clear();
        for (auto const &name : labels) {
          ui::SelectorBarItem item;
          item.Text(name);
          items.Append(item);
        }
        c.keys = std::move(keys);
        c.labels = std::move(labels);
      }
      c.revision = revision;
      c.selected = selected == UINT32_MAX ? -1 : int(selected);
      bar.SelectedItem(c.selected < 0 ? ui::SelectorBarItem{nullptr} : items.GetAt(c.selected));
      return true;
    }
    auto choice = c.view.as<ui::ComboBox>();
    if (changed) {
      choice.IsDropDownOpen(false);
      auto items = choice.Items();
      items.Clear();
      for (auto const &name : labels)
        items.Append(winrt::box_value(winrt::hstring(name)));
      c.keys = std::move(keys);
      c.labels = std::move(labels);
      c.choiceWidth = 0;
    }
    c.revision = revision;
    c.selected = selected == UINT32_MAX ? -1 : int(selected);
    choice.SelectedIndex(c.selected);
  }
  return true;
}
inline EidosUiSize measure(void *data, float width, float) {
  auto &c = state<Control>(data);
  if (c.kind == Kind::Segmented || c.kind == Kind::Tabs || c.kind == Kind::Toolbar) {
    c.view.Measure({width < 0 ? INFINITY : width, INFINITY});
    auto size = c.view.DesiredSize();
    return {size.Width, size.Height};
  }
  float natural = 240;
  if (c.kind == Kind::Choice) {
    auto size = c.view.FontSize();
    auto family = c.view.FontFamily();
    if (!c.choiceWidth || size != c.choiceFontSize ||
        c.choiceFamily != family.Source()) {
      float measured = 112;
      ui::TextBlock text;
      text.FontSize(size);
      text.FontFamily(family);
      for (auto const &item : c.labels) {
        text.Text(item);
        text.Measure({INFINITY, INFINITY});
        measured = std::max(measured, text.DesiredSize().Width + 44);
      }
      c.choiceWidth = measured;
      c.choiceFamily = family.Source();
      c.choiceFontSize = size;
    }
    natural = c.choiceWidth;
  }
  return {width < 0 ? natural : std::min(width, natural),
          c.kind == Kind::Progress ? 16.f : 32.f};
}
inline void suspend(void *data, bool suspended) {
  auto &c = state<Control>(data);
  c.suspended = suspended;
  if (c.kind == Kind::Choice && suspended)
    c.view.as<ui::ComboBox>().IsDropDownOpen(false);
  if (c.kind == Kind::Progress)
    c.view.as<ui::ProgressBar>().IsIndeterminate(!suspended && c.indeterminate);
}
inline bool create(Kind kind, EidosBytes name, EidosBytes properties,
                   EidosNativeCallbacks callbacks, EidosNativeView *out,
                   bool progressOptions = false) {
  auto c = std::make_shared<Control>();
  c->progressOptions = progressOptions;
  c->kind = kind;
  c->callbacks = callbacks;
  std::weak_ptr<Control> weak = c;
  if (kind == Kind::Slider) {
    ui::Slider slider;
    c->view = slider;
    slider.ValueChanged([weak](auto const &, auto const &args) {
      if (auto c = weak.lock())
        emit_slider(*c, args.NewValue());
    });
  } else if (kind == Kind::Progress)
    c->view = ui::ProgressBar{};
  else if (kind == Kind::Toolbar) {
    ui::CommandBar bar;
    bar.IsDynamicOverflowEnabled(true);
    bar.DefaultLabelPosition(ui::CommandBarDefaultLabelPosition::Right);
    c->view = bar;
  } else if (kind == Kind::Segmented || kind == Kind::Tabs) {
    ui::SelectorBar bar;
    c->view = bar;
    bar.SelectionChanged([weak](ui::SelectorBar const &sender, auto const &) {
      auto c = weak.lock();
      if (!c || c->updating || c->suspended || !c->view.IsEnabled()) return;
      uint32_t index;
      auto item = sender.SelectedItem();
      if (!item || !sender.Items().IndexOf(item, index) || index >= c->keys.size() ||
          c->selected == int(index)) return;
      c->selected = int(index);
      uint8_t bytes[12];
      put(bytes, c->revision, 8);
      put(bytes + 8, index, 4);
      c->callbacks.emit(c->callbacks.context, {bytes, sizeof bytes});
    });
  } else {
    ui::ComboBox choice;
    c->view = choice;
    choice.SelectionChanged([weak](auto const &, auto const &) {
      auto c = weak.lock();
      if (!c || c->updating || c->suspended || !c->view.IsEnabled())
        return;
      auto index = c->view.as<ui::ComboBox>().SelectedIndex();
      if (index == c->selected || index < 0 || size_t(index) >= c->keys.size())
        return;
      c->selected = index;
      uint8_t bytes[12];
      put(bytes, c->revision, 8);
      put(bytes + 8, index, 4);
      c->callbacks.emit(c->callbacks.context, {bytes, sizeof bytes});
    });
  }
  c->view.MinWidth(0);
  if (!label(c->view, name) || !update(&c, properties))
    return false;
  *out = {c->view,          new Owner<Control>(c),
          update,           measure,
          dispose<Control>, nullptr,
          nullptr,          suspend};
  return true;
}
inline bool slider(void *, EidosBytes l, EidosBytes b, EidosNativeCallbacks c,
                   EidosNativeView *o) {
  return create(Kind::Slider, l, b, c, o);
}
inline bool progress(void *, EidosBytes l, EidosBytes b, EidosNativeCallbacks c,
                     EidosNativeView *o) {
  return create(Kind::Progress, l, b, c, o);
}
inline bool progressOptions(void *, EidosBytes l, EidosBytes b, EidosNativeCallbacks c,
                            EidosNativeView *o) {
  return create(Kind::Progress, l, b, c, o, true);
}
inline bool segmented(void *, EidosBytes l, EidosBytes b, EidosNativeCallbacks c,
                      EidosNativeView *o) {
  return create(Kind::Segmented, l, b, c, o);
}
inline bool tabs(void *, EidosBytes l, EidosBytes b, EidosNativeCallbacks c,
                  EidosNativeView *o) {
  return create(Kind::Tabs, l, b, c, o);
}
inline bool toolbar(void *, EidosBytes l, EidosBytes b, EidosNativeCallbacks c,
                  EidosNativeView *o) {
  return create(Kind::Toolbar, l, b, c, o);
}
inline bool choice(void *, EidosBytes l, EidosBytes b, EidosNativeCallbacks c,
                   EidosNativeView *o) {
  return create(Kind::Choice, l, b, c, o);
}

} // namespace eidos_controls
#include "progress_ring.h"
#include "separator.h"
#include "divider.h"
#include "editor.h"
#include "images.h"
#include "pickers.h"
inline void registerBuiltins(EidosNativeRegistry &registry,
                             eidos_images::Pool *images) {
  registry.add("dev.eidos.slider", 1, eidos_controls::slider);
  registry.add("dev.eidos.separator", 1, eidos_controls::Separator::create);
  registry.add("dev.eidos.progress", 1, eidos_controls::progress);
  registry.add("dev.eidos.progress-ring", 1, eidos_controls::ProgressRing::create);
  registry.add("dev.eidos.progress-options", 1, eidos_controls::progressOptions);
  registry.add("dev.eidos.segmented", 1, eidos_controls::segmented);
  registry.add("dev.eidos.tabs", 1, eidos_controls::tabs);
  registry.add("dev.eidos.toolbar", 1, eidos_controls::toolbar);
  registry.add("dev.eidos.choice", 1, eidos_controls::choice);
  registry.add("dev.eidos.editor", 1, eidos_editor::create);
  registry.add("dev.eidos.date-picker", 1, eidos_pickers::date);
  registry.add("dev.eidos.time-picker", 1, eidos_pickers::time);
  registry.add("dev.eidos.color-picker", 1, eidos_pickers::color);
  registry.add("dev.eidos.split-divider", 1, eidos_divider::create);
  registry.add("dev.eidos.image", 1, eidos_images::create, images);
}
