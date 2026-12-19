#pragma once
#include "appearance.h"
#include "otp_edit.h"
#include <bit>
#include <winrt/Microsoft.UI.Input.h>

namespace eidos_otp {
using eidos_appearance::brush;
struct Code {
  controls::Canvas surface;
  struct Cell {
    controls::Border frame;
    controls::TextBlock glyph;
    double middle{};
  };
  std::vector<Cell> cells;
  std::vector<controls::Border> groups;
  uint32_t mask;
  bool masked;
  std::wstring digits;
  virtual ~Code() = default;
  virtual void set(std::wstring_view value) = 0;

  Code(uint32_t ends, bool secret)
      : cells(std::bit_width(ends)), groups(std::popcount(ends)), mask(ends),
        masked(secret) {
    if (!mask)
      throw std::runtime_error("Missing OTP groups");
    surface.Background(brush(0));
    for (auto &g : groups) {
      g.BorderThickness({1, 1, 1, 1});
      g.CornerRadius({8, 8, 8, 8});
      surface.Children().Append(g);
    }
    for (auto &c : cells) {
      c.glyph.HorizontalAlignment(xaml::HorizontalAlignment::Center);
      c.glyph.VerticalAlignment(xaml::VerticalAlignment::Center);
      xaml::Automation::AutomationProperties::SetAccessibilityView(
          c.glyph, xaml::Automation::Peers::AccessibilityView::Raw);
      c.frame.Child(c.glyph);
      surface.Children().Append(c.frame);
    }
  }
  void layout(double w, double h) {
    double gap = std::min(12., w / (2 * groups.size()));
    double step = (w - gap * (groups.size() - 1)) / cells.size();
    double x = 0, left = 0;
    size_t group = 0;
    for (size_t i = 0; i < cells.size(); ++i) {
      auto &c = cells[i];
      c.middle = x + step / 2;
      bool last = (mask >> i) & 1;
      double leading = x == left ? 1 : 0;
      c.frame.Width(std::max(0., step - leading - (last ? 1 : 0)));
      c.frame.Height(std::max(0., h - 2));
      controls::Canvas::SetLeft(c.frame, x + leading);
      controls::Canvas::SetTop(c.frame, 1);
      c.glyph.FontSize(std::max(1., std::min({26., step * .72, h * .58})));
      c.frame.BorderThickness({x == left ? 0. : 1., 0, 0, 0});
      c.frame.CornerRadius(
          {leading * 7, last ? 7. : 0., last ? 7. : 0., leading * 7});
      x += step;
      if (last) {
        auto &g = groups[group++];
        g.Width(x - left);
        g.Height(h);
        controls::Canvas::SetLeft(g, left);
        x += gap;
        left = x;
      }
    }
  }
  void draw(bool focused, size_t start, size_t len) {
    bool dark = surface.ActualTheme() == xaml::ElementTheme::Dark;
    auto stroke = brush(dark ? 0xffffff50 : 0x00000040);
    auto accent = brush(dark ? 0x76b9edff : 0x005a9eff);
    auto fill = brush(dark ? 0xffffff10 : 0x00000008);
    auto highlight = brush(dark ? 0x76b9ed55 : 0x005a9e30);
    auto ink = brush(dark ? 0xffffffff : 0x181818ff);
    bool active = false;
    size_t group = 0;
    for (size_t i = 0; i < cells.size(); ++i) {
      auto &c = cells[i];
      bool selected = focused && (len ? i >= start && i < start + len
                                      : i == std::min(start, cells.size() - 1));
      active |= selected;
      c.frame.BorderBrush(stroke);
      c.frame.Background(selected ? highlight : nullptr);
      c.glyph.Foreground(ink);
      c.glyph.Text(i < digits.size()
                       ? std::wstring(1, masked ? L'\u2022' : digits[i])
                       : L"");
      if ((mask >> i) & 1) {
        auto &g = groups[group++];
        g.BorderBrush(active ? accent : stroke);
        g.Background(fill);
        active = false;
      }
    }
  }
};

struct Display final : Code, std::enable_shared_from_this<Display> {
  std::wstring label;
  Display(uint32_t ends, std::wstring_view name)
      : Code(ends, false), label(name) {
    surface.IsHitTestVisible(false);
    surface.IsTabStop(false);
    // Expose one static-text peer for the whole code. All other glyphs stay
    // raw.
    xaml::Automation::AutomationProperties::SetAccessibilityView(
        cells.front().glyph,
        xaml::Automation::Peers::AccessibilityView::Content);
  }
  void attach() {
    surface.ActualThemeChanged(
        [weak = weak_from_this()](auto const &, auto const &) {
          if (auto self = weak.lock())
            self->draw(false, 0, 0);
        });
  }
  void set(std::wstring_view value) override {
    digits.assign(value.substr(0, cells.size()));
    std::wstring name = label;
    for (size_t i = 0; i < digits.size(); ++i) {
      if (!name.empty() && (i == 0 || ((mask >> (i - 1)) & 1)))
        name += L' ';
      name += digits[i];
    }
    draw(false, 0, 0);
    xaml::Automation::AutomationProperties::SetName(cells.front().glyph, name);
  }
};

struct Editor final : Code, std::enable_shared_from_this<Editor> {
  controls::TextBox box;
  bool writing = false;
  std::wstring pending;
  int pendingCaret = -1;
  uint32_t pointer{};
  int anchor{};
  std::function<void(std::string)> changed;

  Editor(uint32_t ends, bool secret) : Code(ends, secret) {
    box.Opacity(0);
    box.MinWidth(0);
    box.MinHeight(0);
    box.IsSpellCheckEnabled(false);
    box.IsTextPredictionEnabled(false);
    xaml::Input::InputScope scope;
    xaml::Input::InputScopeName name;
    name.NameValue(masked ? xaml::Input::InputScopeNameValue::NumericPin
                          : xaml::Input::InputScopeNameValue::Number);
    scope.Names().Append(name);
    box.InputScope(scope);
  }
  void paint() {
    surface.Opacity(box.IsEnabled() ? 1 : .5);
    draw(box.FocusState() != xaml::FocusState::Unfocused, box.SelectionStart(),
         box.SelectionLength());
  }
  int hit(double x) const {
    int i = 0;
    while (i < digits.size() && x >= cells[i].middle)
      ++i;
    return i;
  }
  void sync(size_t caret) {
    pendingCaret = -1;
    pending.clear();
    writing = true;
    box.Text(masked ? std::wstring(digits.size(), L'\u2022') : digits);
    box.Select(int(caret), 0);
    writing = false;
    paint();
  }
  void set(std::wstring_view value) override {
    if (value == digits)
      return;
    digits.assign(value.substr(0, cells.size()));
    sync(digits.size());
  }
  void commit() {
    if (pendingCaret < 0)
      return;
    if (!box.IsEnabled()) {
      pending.clear();
      pendingCaret = -1;
      return;
    }
    digits = std::move(pending);
    sync(pendingCaret);
    changed(winrt::to_string(digits));
  }
  void attach() {
    auto weak = weak_from_this();
    auto refresh = [weak](auto const &, auto const &) {
      if (auto self = weak.lock(); self && !self->writing)
        self->paint();
    };
    box.SelectionChanged(refresh);
    box.GotFocus(refresh);
    box.LostFocus(refresh);
    surface.ActualThemeChanged(refresh);
    box.IsEnabledChanged(refresh);
    box.BeforeTextChanging([weak](auto const &box, auto const &args) {
      auto self = weak.lock();
      if (!self || self->writing)
        return;
      // Cancel before the proposed string reaches the editor, UI Automation,
      // or undo history. Commit only sanitized digits (bullets when masked).
      args.Cancel(true);
      size_t start = box.SelectionStart();
      auto next = self->digits;
      if (!replace(next, self->cells.size(), box.Text(), args.NewText(), start,
                   box.SelectionLength()))
        return;
      // BeforeTextChanging forbids changing the same Text property inline.
      self->pending = std::move(next);
      self->pendingCaret = int(start);
      box.DispatcherQueue().TryEnqueue(
          winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::High,
          [weak] {
            if (auto s = weak.lock())
              s->commit();
          });
    });
    box.PreviewKeyDown(
        [weak](auto const &, xaml::Input::KeyRoutedEventArgs const &args) {
          auto self = weak.lock();
          auto key = uint32_t(args.Key());
          if (!self || args.Handled())
            return;
          // An edit must reach the signal before Return invokes on_submit.
          self->commit();
          if (key != VK_BACK && key != VK_DELETE)
            return;
          args.Handled(true);
          auto &b = self->box;
          int start = b.SelectionStart(), length = b.SelectionLength();
          if (!length) {
            if (key == VK_BACK)
              --start;
            if (start < 0 || start >= self->digits.size())
              return;
            length = 1;
          }
          self->digits.erase(start, length);
          self->sync(start);
          self->changed(winrt::to_string(self->digits));
        });
    surface.PointerPressed(
        [weak](auto const &, xaml::Input::PointerRoutedEventArgs const &args) {
          auto self = weak.lock();
          if (!self || !self->box.IsEnabled())
            return;
          self->box.Focus(xaml::FocusState::Pointer);
          self->anchor =
              self->hit(args.GetCurrentPoint(self->surface).Position().X);
          self->box.Select(self->anchor, 0);
          if (self->surface.CapturePointer(args.Pointer()))
            self->pointer = args.Pointer().PointerId();
          args.Handled(true);
        });
    surface.PointerMoved(
        [weak](auto const &, xaml::Input::PointerRoutedEventArgs const &args) {
          auto self = weak.lock();
          if (!self || !self->pointer ||
              self->pointer != args.Pointer().PointerId())
            return;
          auto i = self->hit(args.GetCurrentPoint(self->surface).Position().X);
          self->box.Select(std::min(i, self->anchor),
                           std::abs(i - self->anchor));
          args.Handled(true);
        });
    surface.PointerCaptureLost([weak](auto const &, auto const &) {
      if (auto self = weak.lock())
        self->pointer = 0;
    });
    paint();
  }
};
} // namespace eidos_otp
