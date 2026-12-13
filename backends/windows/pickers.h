#pragma once
#include <chrono>
#include <winrt/Windows.Globalization.h>
namespace eidos_pickers {
using namespace eidos_controls;
namespace globalization = winrt::Windows::Globalization;
using Calendar = globalization::Calendar;
using DateTime = winrt::Windows::Foundation::DateTime;
struct Picker {
  ui::Control view{nullptr};
  ui::Flyout flyout{nullptr};
  ui::ColorPicker color{nullptr};
  EidosNativeCallbacks callbacks{};
  uint64_t revision = 0;
  uint32_t kind = 0, value = 0, lower = 0, upper = 0;
  SYSTEMTIME date{};
  bool updating = false, suspended = false;
};
inline Calendar calendar() {
  Calendar c;
  c.ChangeCalendarSystem(globalization::CalendarIdentifiers::Gregorian());
  c.ChangeClock(globalization::ClockIdentifiers::TwentyFourHour());
  return c;
}
inline DateTime convert(SYSTEMTIME const &date) {
  auto c = calendar();
  c.Day(1);
  c.Year(date.wYear);
  c.Month(date.wMonth);
  c.Day(date.wDay);
  c.Hour(12);
  c.Minute(0);
  c.Second(0);
  c.Nanosecond(0);
  return c.GetDateTime();
}
inline bool validDate(const SYSTEMTIME &s) {
  if (s.wYear < 1601 || s.wYear > 9999 || s.wMonth < 1 || s.wMonth > 12)
    return false;
  static const unsigned days[] = {31, 28, 31, 30, 31, 30,
                                  31, 31, 30, 31, 30, 31};
  unsigned n = days[s.wMonth - 1];
  if (s.wMonth == 2 && s.wYear % 4 == 0 &&
      (s.wYear % 100 != 0 || s.wYear % 400 == 0))
    n++;
  return s.wDay >= 1 && s.wDay <= n;
}
inline uint32_t key(const SYSTEMTIME &s) {
  return s.wYear * 10000u + s.wMonth * 100u + s.wDay;
}
inline void emit(Picker &p) {
  if (p.suspended || p.updating || !p.view.IsEnabled())
    return;
  uint8_t bytes[20];
  eidos_controls::put(bytes, p.revision, 8);
  if (p.kind == 0) {
    eidos_controls::put(bytes + 8, p.date.wYear, 4);
    eidos_controls::put(bytes + 12, p.date.wMonth, 4);
    eidos_controls::put(bytes + 16, p.date.wDay, 4);
  } else
    eidos_controls::put(bytes + 8, p.value, 4);
  p.callbacks.emit(p.callbacks.context, {bytes, p.kind == 0 ? 20u : 12u});
}

inline void close(Picker &p) {
  if (p.kind == 0)
    p.view.as<ui::CalendarDatePicker>().IsCalendarOpen(false);
  if (p.flyout && p.flyout.IsOpen())
    p.flyout.Hide();
}
inline void swatch(Picker &p) {
  auto c = p.color.Color();
  p.view.as<ui::Button>().Content().as<ui::Border>().Background(
      xaml::Media::SolidColorBrush(c));
}
inline bool update(void *context, EidosBytes bytes) {
  auto p = *static_cast<Owner<Picker> *>(context);
  eidos_controls::Reader r(bytes);
  uint64_t revision = r.integer(8);
  uint32_t values[9]{};
  size_t count = p->kind == 0 ? 9 : p->kind == 1 ? 3 : 1;
  for (size_t i = 0; i < count; i++)
    values[i] = (uint32_t)r.integer(4);
  if (!r.done() || !revision)
    return false;
  SYSTEMTIME date{}, min{}, max{};
  if (p->kind == 0) {
    SYSTEMTIME *dates[] = {&date, &min, &max};
    for (size_t i = 0; i < 3; i++) {
      if (values[i * 3] > 9999 || values[i * 3 + 1] > 12 ||
          values[i * 3 + 2] > 31)
        return false;
      dates[i]->wYear = (WORD)values[i * 3];
      dates[i]->wMonth = (WORD)values[i * 3 + 1];
      dates[i]->wDay = (WORD)values[i * 3 + 2];
      if (!validDate(*dates[i]))
        return false;
    }
    if (key(min) > key(date) || key(date) > key(max))
      return false;
  } else if (p->kind == 1) {
    if (values[0] >= 1440 || values[1] > values[0] || values[0] > values[2] ||
        values[2] >= 1440)
      return false;
  } else if ((values[0] & 255) != 255)
    return false;
  if (p->revision == revision)
    return true;
  Updating guard(p->updating);
  close(*p);
  p->revision = revision;
  p->value = values[0];
  p->date = date;
  if (p->kind == 0) {
    auto picker = p->view.as<ui::CalendarDatePicker>();
    auto first = convert(min), last = convert(max);
    if (first > picker.MaxDate())
      picker.MaxDate(last);
    picker.MinDate(first);
    picker.MaxDate(last);
    picker.Date(convert(date));
  } else if (p->kind == 1) {
    p->lower = values[1];
    p->upper = values[2];
    p->view.as<ui::TimePicker>().Time(std::chrono::minutes(p->value));
  } else {
    p->color.Color({255, uint8_t(p->value >> 24), uint8_t(p->value >> 16),
                    uint8_t(p->value >> 8)});
    swatch(*p);
  }
  return true;
}
inline EidosUiSize measure(void *, float w, float h) {
  return {w >= 0 ? w : 180, h >= 0 ? h : 32};
}
inline void suspend(void *data, bool suspended) {
  auto &p = state<Picker>(data);
  p.suspended = suspended;
  if (suspended)
    close(p);
}
inline void dispose(void *data) {
  std::unique_ptr<Owner<Picker>> owned(static_cast<Owner<Picker> *>(data));
  (**owned).suspended = true;
  close(**owned);
}
inline bool create(uint32_t kind, EidosBytes name, EidosBytes props,
                   EidosNativeCallbacks callbacks, EidosNativeView *out) {
  auto p = std::make_shared<Picker>();
  p->kind = kind;
  p->callbacks = callbacks;
  std::weak_ptr<Picker> weak = p;
  if (kind == 0) {
    ui::CalendarDatePicker date;
    p->view = date;
    date.CalendarIdentifier(globalization::CalendarIdentifiers::Gregorian());
    date.DateChanged([weak](auto const &sender, auto const &) {
      auto p = weak.lock();
      if (!p || p->updating || p->suspended)
        return;
      auto value = sender.Date();
      if (!value) {
        Updating guard(p->updating);
        sender.Date(convert(p->date));
        return;
      }
      auto c = calendar();
      c.SetDateTime(value.Value());
      SYSTEMTIME day{};
      day.wYear = WORD(c.Year());
      day.wMonth = WORD(c.Month());
      day.wDay = WORD(c.Day());
      if (validDate(day) && key(day) != key(p->date)) {
        p->date = day;
        emit(*p);
      }
    });
  } else if (kind == 1) {
    ui::TimePicker time;
    p->view = time;
    time.ClockIdentifier(globalization::ClockIdentifiers::TwentyFourHour());
    time.TimeChanged([weak](auto const &, auto const &args) {
      auto p = weak.lock();
      if (!p || p->updating || p->suspended)
        return;
      auto minutes =
          std::chrono::duration_cast<std::chrono::minutes>(args.NewTime())
              .count();
      auto next = uint32_t(std::clamp<int64_t>(minutes, p->lower, p->upper));
      if (next != minutes) {
        Updating guard(p->updating);
        p->view.as<ui::TimePicker>().Time(std::chrono::minutes(next));
      }
      if (next != p->value) {
        p->value = next;
        emit(*p);
      }
    });
  } else {
    ui::Button button;
    p->view = button;
    ui::Border sample;
    sample.Height(16);
    sample.MinWidth(32);
    button.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
    button.Content(sample);
    p->flyout = ui::Flyout{};
    p->color = ui::ColorPicker{};
    p->color.IsAlphaEnabled(false);
    ui::StackPanel panel;
    panel.Children().Append(p->color);
    ui::Button accept;
    accept.Content(winrt::box_value(L"OK"));
    panel.Children().Append(accept);
    p->flyout.Content(panel);
    button.Flyout(p->flyout);
    p->flyout.Opening([weak](auto const &, auto const &) {
      if (auto p = weak.lock())
        p->color.Color({255, uint8_t(p->value >> 24), uint8_t(p->value >> 16),
                        uint8_t(p->value >> 8)});
    });
    accept.Click([weak](auto const &, auto const &) {
      auto p = weak.lock();
      if (!p || p->suspended || !p->view.IsEnabled())
        return;
      auto c = p->color.Color();
      p->value =
          uint32_t(c.R) << 24 | uint32_t(c.G) << 16 | uint32_t(c.B) << 8 | 255;
      swatch(*p);
      close(*p);
      emit(*p);
    });
  }
  p->view.MinWidth(0);
  if (!label(p->view, name) || !update(&p, props))
    return false;
  *out = {
      p->view, new Owner<Picker>(p), update, measure, dispose, nullptr, nullptr,
      suspend};
  return true;
}
inline bool date(void *, EidosBytes l, EidosBytes b, EidosNativeCallbacks c,
                 EidosNativeView *o) {
  return create(0, l, b, c, o);
}
inline bool time(void *, EidosBytes l, EidosBytes b, EidosNativeCallbacks c,
                 EidosNativeView *o) {
  return create(1, l, b, c, o);
}
inline bool color(void *, EidosBytes l, EidosBytes b, EidosNativeCallbacks c,
                  EidosNativeView *o) {
  return create(2, l, b, c, o);
}
} // namespace eidos_pickers
