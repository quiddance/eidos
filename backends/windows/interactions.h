#pragma once
#include "runtime.h"
#include "focus.h"
#include "shortcuts.h"
#include <winrt/Microsoft.UI.Input.h>
#include <set>
#include <array>
namespace eidos_interactions {
inline uint64_t integer(const uint8_t *p, unsigned n) {
  uint64_t value = 0;
  for (unsigned i = 0; i < n; i++)
    value |= uint64_t(p[i]) << (8 * i);
  return value;
}
inline void put(uint8_t *p, uint64_t value, unsigned n) {
  for (unsigned i = 0; i < n; i++)
    p[i] = uint8_t(value >> (8 * i));
}
inline void real(uint8_t *p, float value) {
  uint32_t bits;
  memcpy(&bits, &value, 4);
  put(p, bits, 4);
}
inline void real64(uint8_t *p, double value) {
  uint64_t bits;
  memcpy(&bits, &value, 8);
  put(p, bits, 8);
}

struct Canvas {
  uint32_t id, kinds = 0, flags = 0, supported = 0;
  uint64_t revision = 0;
  xaml::FrameworkElement view{nullptr};
  winrt::event_token down{}, move{}, up{}, cancelled{}, lost{}, leave{},
      wheel{}, start{}, delta{}, end{}, hold{}, unload{};
  std::set<uint32_t> contacts;
  std::set<uint64_t> delivered;
  uint32_t deliveredGestures = 0;
  bool cancelPending = false, capabilitiesPending = false;
  bool active[4]{};
  std::array<std::array<uint8_t, 16>, 4> last{}, lastDelivered{};
  bool hasLast[4]{};
  bool cancelling = false;

  ~Canvas() {
    if (!view)
      return;
    view.PointerPressed(down);
    view.PointerMoved(move);
    view.PointerReleased(up);
    view.PointerCanceled(cancelled);
    view.PointerCaptureLost(lost);
    view.PointerExited(leave);
    view.PointerWheelChanged(wheel);
    view.ManipulationStarted(start);
    view.ManipulationDelta(delta);
    view.ManipulationCompleted(end);
    view.Holding(hold);
    view.Unloaded(unload);
    try {
      view.ReleasePointerCaptures();
    } catch (...) {
    }
  }
};
struct Event {
  uint32_t id, type;
  uint64_t revision = 0;
  size_t size;
  std::array<uint8_t, 72> bytes{};
};
struct Coordinator : std::enable_shared_from_this<Coordinator> {
  EidosHost *host;
  std::unordered_map<uint32_t, std::unique_ptr<Canvas>> canvases;
  std::deque<Event> events;
  bool posted = false, overflow = false;
  size_t capabilities = 0;
  explicit Coordinator(EidosHost *h) : host(h) {}

  void schedule() {
    if (host && !host->stopped && !posted &&
        (!events.empty() || overflow || capabilities)) {
      posted = true;
      host->defer([weak = weak_from_this()](EidosHost &) {
        if (auto self = weak.lock())
          self->drain();
      });
    }
  }
  void queue(Event event) {
    auto canvas = canvases.find(event.id);
    if (!host || canvas == canvases.end())
      return;
    if (event.type && !integer(event.bytes.data() + 16, 4)) {
      if (!canvas->second->capabilitiesPending) {
        canvas->second->capabilitiesPending = true;
        capabilities++;
      }
      schedule();
      return;
    }
    if (overflow)
      return;
    bool movement = event.type ? integer(event.bytes.data() + 20, 4) == 1
                               : integer(event.bytes.data() + 8, 4) == 1;
    if (movement)
      for (auto it = events.rbegin(); it != events.rend(); ++it) {
        if (it->id != event.id || it->type != event.type)
          continue;
        if (integer(it->bytes.data() + 16, event.type ? 4 : 8) !=
            integer(event.bytes.data() + 16, event.type ? 4 : 8))
          continue;
        if ((event.type ? integer(it->bytes.data() + 20, 4)
                        : integer(it->bytes.data() + 8, 4)) == 1) {
          *it = std::move(event);
          return;
        }
        break;
      }
    if (events.size() >= 256) {
      overflow = true;
      events.clear();
      for (auto &entry : canvases) {
        auto &c = *entry.second;
        c.cancelPending = true;
        c.contacts.clear();
        c.cancelling = true;
        c.view.ReleasePointerCaptures();
        c.cancelling = false;
        std::fill(std::begin(c.active), std::end(c.active), false);
      }
    } else
      events.push_back(std::move(event));
    schedule();
  }
  void deliver(Event e) {
    if (!host)
      return;
    auto it = canvases.find(e.id);
    if (it == canvases.end() || (e.type && it->second->revision != e.revision))
      return;
    auto &c = *it->second;
    if (e.type) {
      uint32_t kind = (uint32_t)integer(e.bytes.data() + 16, 4),
               phase = (uint32_t)integer(e.bytes.data() + 20, 4);
      if (kind) {
        memcpy(c.lastDelivered[kind - 1].data(), e.bytes.data() + 32, 16);
        if (phase < 2)
          c.deliveredGestures |= 1u << (kind - 1);
        else
          c.deliveredGestures &= ~(1u << (kind - 1));
      }
    } else {
      uint32_t phase = (uint32_t)integer(e.bytes.data() + 8, 4);
      uint64_t id = integer(e.bytes.data() + 16, 8);
      if (phase == 0)
        c.delivered.insert(id);
      else if (phase == 2 || phase == 3)
        c.delivered.erase(id);
    }
    int result = e.type
                     ? eidos_ui_gesture(host->app, {e.bytes.data(), e.size})
                     : eidos_ui_pointer_v2(host->app, {e.bytes.data(), e.size});
    if (host && !result)
      throw std::runtime_error("Native interaction callback failed");
    if (host)
      host->flush();
  }
  void drain() {
    posted = false;
    if (!host)
      return;
    while (host && capabilities) {
      Canvas *c = nullptr;
      for (auto &entry : canvases)
        if (entry.second->capabilitiesPending) {
          c = entry.second.get();
          break;
        }
      if (!c) {
        capabilities = 0;
        break;
      }
      c->capabilitiesPending = false;
      capabilities--;
      Event event{c->id, 1, c->revision, 56};
      put(event.bytes.data(), 1, 4);
      put(event.bytes.data() + 4, c->id, 4);
      put(event.bytes.data() + 8, c->revision, 8);
      put(event.bytes.data() + 48, c->supported, 4);
      deliver(std::move(event));
    }
    while (host && overflow) {
      Canvas *c = nullptr;
      for (auto &entry : canvases)
        if (entry.second->cancelPending) {
          c = entry.second.get();
          break;
        }
      if (!c) {
        overflow = false;
        break;
      }
      c->contacts.clear();
      Event event{c->id, 0, 0, 72};
      put(event.bytes.data(), 1, 4);
      put(event.bytes.data() + 4, c->id, 4);
      if (!c->delivered.empty()) {
        auto id = *c->delivered.begin();
        c->delivered.erase(c->delivered.begin());
        put(event.bytes.data() + 8, 3, 4);
        put(event.bytes.data() + 16, id, 8);
      } else if (c->deliveredGestures) {
        unsigned kind = 1;
        while (!(c->deliveredGestures & (1u << (kind - 1))))
          kind++;
        c->deliveredGestures &= ~(1u << (kind - 1));
        event.type = 1;
        event.size = 56;
        event.revision = c->revision;
        put(event.bytes.data() + 8, c->revision, 8);
        put(event.bytes.data() + 16, kind, 4);
        put(event.bytes.data() + 20, 3, 4);
        memcpy(event.bytes.data() + 32, c->lastDelivered[kind - 1].data(), 16);
      } else {
        c->cancelPending = false;
        continue;
      }
      deliver(std::move(event));
    }
    while (host && !events.empty()) {
      Event event = std::move(events.front());
      events.pop_front();
      deliver(std::move(event));
    }
  }
  static uint32_t modifiers() {
    return (GetKeyState(VK_SHIFT) < 0 ? 1 : 0) |
           (GetKeyState(VK_CONTROL) < 0 ? 2 : 0) |
           (GetKeyState(VK_MENU) < 0 ? 4 : 0) |
           ((GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0) ? 8 : 0);
  }
  void pointer(Canvas &c, uint32_t phase, uint64_t contact, uint32_t device,
               float x, float y, uint32_t buttons, bool pressure = false,
               float force = 0, float dx = 0, float dy = 0) {
    Event e{c.id, 0, 0, 72};
    auto *p = e.bytes.data();
    put(p, 1, 4);
    put(p + 4, c.id, 4);
    put(p + 8, phase, 4);
    put(p + 12, device, 4);
    put(p + 16, contact, 8);
    real64(p + 24, GetTickCount64() / 1000.0);
    real(p + 32, x);
    real(p + 36, y);
    put(p + 40, buttons, 4);
    put(p + 44, modifiers(), 4);
    put(p + 48, pressure ? 1 : 0, 4);
    real(p + 52, force);
    real(p + 56, dx);
    real(p + 60, dy);
    queue(std::move(e));
  }
  void gesture(Canvas &c, uint32_t kind, uint32_t phase, float x = 0,
               float y = 0, float scale = 1, float rotation = 0) {
    if (!c.revision)
      return;
    Event e{c.id, 1, c.revision, 56};
    auto *p = e.bytes.data();
    put(p, 1, 4);
    put(p + 4, c.id, 4);
    put(p + 8, c.revision, 8);
    put(p + 16, kind, 4);
    put(p + 20, phase, 4);
    if (kind) {
      real64(p + 24, GetTickCount64() / 1000.0);

      auto &node = host->nodes.at(c.id);
      float factor =
          std::min(float(c.view.ActualWidth()) / node.drawingWidth,
                   float(c.view.ActualHeight()) / node.drawingHeight);
      if (!std::isfinite(factor) || factor <= 0)
        factor = 1;
      if (kind == 4) {
        x -= float(c.view.ActualWidth() - node.drawingWidth * factor) / 2;
        y -= float(c.view.ActualHeight() - node.drawingHeight * factor) / 2;
      }
      real(p + 32, x / factor);
      real(p + 36, y / factor);
      real(p + 40, scale);
      real(p + 44, rotation);
      if (phase == 3 && c.hasLast[kind - 1])
        memcpy(p + 32, c.last[kind - 1].data(), 16);
      else {
        memcpy(c.last[kind - 1].data(), p + 32, 16);
        c.hasLast[kind - 1] = true;
      }
    }
    put(p + 48, c.supported, 4);
    queue(std::move(e));
  }
  void cancel(Canvas &c) {
    if (c.cancelling)
      return;
    c.cancelling = true;
    auto contacts = std::move(c.contacts);
    c.contacts.clear();
    for (auto contact : contacts)
      pointer(c, 3, contact, 0, 0, 0, 0);
    if (!contacts.empty())
      c.view.ReleasePointerCaptures();
    for (unsigned i = 0; i < 4; i++)
      if (c.active[i]) {
        c.active[i] = false;
        gesture(c, i + 1, 3);
      }
    c.cancelling = false;
  }
  bool parentScroll(const Canvas &c) const {
    if (!host)
      return false;
    auto node = host->nodes.find(c.id);
    while (node != host->nodes.end() && node->second.parent >= 0) {
      node = host->nodes.find((uint32_t)node->second.parent);
      if (node != host->nodes.end() &&
          (node->second.kind == EIDOS_UI_SCROLL ||
           node->second.kind == EIDOS_UI_VIRTUAL_LIST))
        return true;
    }
    return false;
  }

  bool usable(Canvas &c) {
    if (!host || host->stopped)
      return false;
    auto it = host->nodes.find(c.id);
    return it != host->nodes.end() && eidos_focus::active(host, c.view) &&
           eidos_focus::enabled(host, it->second);
  }
  void input(Canvas &c, uint32_t phase,
             xaml::Input::PointerRoutedEventArgs const &args) {
    if (c.cancelling || (host->applying && phase != 3))
      return;
    if (!usable(c)) {
      cancel(c);
      return;
    }
    if (phase == 3) {
      auto pointer = args.Pointer();
      auto id = pointer.PointerDeviceType() ==
                        winrt::Microsoft::UI::Input::PointerDeviceType::Mouse
                    ? 0
                    : pointer.PointerId();
      if (c.contacts.count(id))
        cancel(c);
      return;
    }
    auto point = args.GetCurrentPoint(c.view);
    auto p = point.Position();
    auto props = point.Properties();
    using Device = winrt::Microsoft::UI::Input::PointerDeviceType;
    auto type = point.PointerDeviceType();
    uint32_t device = type == Device::Touch ? 2 : type == Device::Pen ? 3 : 1;
    uint32_t id = device == 1 ? 0 : point.PointerId();
    bool present = c.contacts.count(id) != 0;
    if (phase == 6) {
      bool horizontal = props.IsHorizontalMouseWheel();
      UINT lines = 3;
      SystemParametersInfoW(horizontal ? SPI_GETWHEELSCROLLCHARS
                                       : SPI_GETWHEELSCROLLLINES,
                            0, &lines, 0);
      float step = lines == WHEEL_PAGESCROLL ? float(c.view.ActualHeight())
                                             : float(lines) * 16;
      float delta = props.MouseWheelDelta() / 120.f * step;
      pointer(c, 6, id, device, p.X, p.Y, 0, false, 0, horizontal ? delta : 0,
              horizontal ? 0 : -delta);
      if (c.flags & 1)
        args.Handled(true);
      return;
    }
    if (props.IsCanceled()) {
      if (present)
        cancel(c);
      return;
    }
    if (phase == 5 && (present || device == 2))
      return;
    if (phase == 1 && !present) {
      if (device == 2 || point.IsInContact())
        return;
      phase = 4;
    }
    if (phase == 0) {
      if (present || c.contacts.size() >= 32)
        return;
      if (!c.view.CapturePointer(args.Pointer()))
        return;
      c.contacts.insert(id);
    } else if (phase == 2 && !c.contacts.erase(id))
      return;
    uint32_t buttons = (props.IsLeftButtonPressed() ? 1 : 0) |
                       (props.IsRightButtonPressed() ? 2 : 0) |
                       (props.IsMiddleButtonPressed() ? 4 : 0);
    // Windows substitutes 0.5 for devices without a pressure sensor.
    bool pressure = point.IsInContact() &&
                    (device == 3 || (device == 2 && props.Pressure() != 0.5f));
    pointer(c, phase, id, device, p.X, p.Y, buttons, pressure,
            pressure ? std::clamp(props.Pressure(), 0.f, 1.f) : 0.f);
    if (phase == 2)
      c.view.ReleasePointerCapture(args.Pointer());
    if (phase <= 2 && ((c.flags & 2) || !parentScroll(c)))
      args.Handled(true);
  }
  void manipulate(Canvas &c, uint32_t phase,
                  winrt::Microsoft::UI::Input::ManipulationDelta const &value) {
    if (host->applying || c.cancelling || !usable(c))
      return;
    for (unsigned i = 0; i < 3; ++i) {
      if (!(c.kinds & (1u << i)) || (phase && !c.active[i]))
        continue;
      c.active[i] = phase < 2;
      gesture(c, i + 1, phase, i == 0 ? value.Translation.X : 0,
              i == 0 ? value.Translation.Y : 0,
              i == 1 && value.Scale > 0 ? value.Scale : 1,
              i == 2 ? value.Rotation * 0.01745329252f : 0);
    }
  }
  void attach(EidosHost::Node &node) {
    auto item = std::make_unique<Canvas>();
    auto &c = *item;
    auto view = node.view;
    c.view = view;
    c.id = node.id;
    auto handler = [weak = weak_from_this(), id = node.id](auto callback) {
      return [weak, id, callback](auto const &, auto const &args) {
        auto self = weak.lock();
        if (!self || !self->host)
          return;
        auto it = self->canvases.find(id);
        if (it != self->canvases.end())
          callback(*self, *it->second, args);
      };
    };
    auto point = [&](uint32_t phase) {
      return handler([phase](Coordinator &s, Canvas &c, auto const &args) {
        s.input(c, phase, args);
      });
    };
    c.down = view.PointerPressed(point(0));
    c.move = view.PointerMoved(point(1));
    c.up = view.PointerReleased(point(2));
    c.cancelled = view.PointerCanceled(point(3));
    c.lost = view.PointerCaptureLost(point(3));
    c.leave = view.PointerExited(point(5));
    c.wheel = view.PointerWheelChanged(point(6));
    auto manipulation = [&](uint32_t phase) {
      return handler([phase](Coordinator &s, Canvas &c, auto const &args) {
        s.manipulate(c, phase, args.Cumulative());
      });
    };
    c.start = view.ManipulationStarted(manipulation(0));
    c.delta = view.ManipulationDelta(manipulation(1));
    c.end = view.ManipulationCompleted(manipulation(2));
    c.hold = view.Holding(
        handler([](Coordinator &s, Canvas &c,
                   xaml::Input::HoldingRoutedEventArgs const &args) {
          if (!(c.kinds & 8) || !s.usable(c))
            return;
          using State = winrt::Microsoft::UI::Input::HoldingState;
          uint32_t phase = args.HoldingState() == State::Started     ? 0
                           : args.HoldingState() == State::Completed ? 2
                                                                     : 3;
          if (phase && !c.active[3])
            return;
          c.active[3] = phase == 0;
          auto p = args.GetPosition(c.view);
          s.gesture(c, 4, phase, p.X, p.Y);
        }));
    c.unload = view.Unloaded(
        handler([](Coordinator &s, Canvas &c, auto const &) { s.cancel(c); }));
    canvases.emplace(c.id, std::move(item));
  }
  void capture(EidosCommand const &command) {
    auto &c = *canvases.at(command.id);
    using Modes = xaml::Input::ManipulationModes;
    if (command.op == 25) {
      if (command.text.len)
        throw std::runtime_error("Invalid gesture removal");
      cancel(c);
      c.view.ManipulationMode(Modes::System);
      c.view.IsHoldingEnabled(false);
      if (c.capabilitiesPending) {
        c.capabilitiesPending = false;
        --capabilities;
      }
      c.revision = 0;
      c.kinds = c.flags = 0;
      return;
    }
    if (command.index != 1 || command.text.len != 16 || !command.text.data)
      throw std::runtime_error("Invalid gesture registration");
    uint64_t revision = integer(command.text.data, 8);
    uint32_t kinds = (uint32_t)integer(command.text.data + 8, 4),
             flags = (uint32_t)integer(command.text.data + 12, 4);
    if (!revision || revision <= c.revision || (kinds & ~15u) || (flags & ~3u))
      throw std::runtime_error("Invalid gesture options");

    cancel(c);
    c.revision = revision;
    c.flags = flags;
    c.kinds = kinds;
    c.supported = 15;
    c.deliveredGestures = 0;
    Modes modes = Modes::None;
    if (kinds & 1)
      modes |= Modes::TranslateX | Modes::TranslateY;
    if (kinds & 2)
      modes |= Modes::Scale;
    if (kinds & 4)
      modes |= Modes::Rotate;
    if (!(flags & 2) && parentScroll(c))
      modes = Modes::System;
    c.view.ManipulationMode(modes);
    c.view.IsHoldingEnabled((kinds & 8) != 0);
    gesture(c, 0, 0);
  }
  void remove(uint32_t id) {
    auto found = canvases.find(id);
    if (found != canvases.end() && found->second->capabilitiesPending)
      capabilities--;
    canvases.erase(id);
    events.erase(std::remove_if(events.begin(), events.end(),
                                [&](const Event &e) { return e.id == id; }),
                 events.end());
  }
  void close() {
    host = nullptr;
    events.clear();
    canvases.clear();
  }
};
} // namespace eidos_interactions
#include "transfers.h"
#include "menus.h"

struct EidosInput : std::enable_shared_from_this<EidosInput> {
  EidosHost *host;
  std::shared_ptr<eidos_focus::Observation> focus;
  std::shared_ptr<eidos_shortcuts::Coordinator> shortcuts;
  std::shared_ptr<eidos_menus::Coordinator> menus;
  std::shared_ptr<eidos_interactions::Coordinator> interactions;
  std::shared_ptr<eidos_transfers::Coordinator> transfers;
  winrt::event_token got{}, lost{}, key{}, keyUp{}, loaded{};
  explicit EidosInput(EidosHost *h)
      : host(h), focus(std::make_shared<eidos_focus::Observation>(h)),
        shortcuts(std::make_shared<eidos_shortcuts::Coordinator>(h, focus)),
        menus(std::make_shared<eidos_menus::Coordinator>(h)),
        interactions(std::make_shared<eidos_interactions::Coordinator>(h)),
        transfers(std::make_shared<eidos_transfers::Coordinator>(h)) {
    auto changed = [f = std::weak_ptr(focus), keys = std::weak_ptr(shortcuts)](
                       auto const &, auto const &) {
      if (auto k = keys.lock())
        ++k->epoch;
      if (auto observer = f.lock())
        observer->schedule();
    };
    got = h->root.GotFocus(changed);
    lost = h->root.LostFocus(changed);
    loaded = h->root.Loaded(changed);
    keyUp = h->root.PreviewKeyUp(
        [weak = std::weak_ptr(shortcuts)](auto const &, auto const &args) {
          if (uint32_t(args.Key()) == VK_RETURN)
            if (auto k = weak.lock()) k->composition.releaseReturn();
        });
    key = h->root.PreviewKeyDown(
        [weak = std::weak_ptr(shortcuts)](
            auto const &, xaml::Input::KeyRoutedEventArgs const &args) {
          if (auto k = weak.lock())
            k->invoke(args);
        });
  }
  bool menuBarSupported() const { return host && bool(host->bar); }
  void attach(EidosHost::Node &node) {
    if (node.kind == EIDOS_UI_CANVAS)
      interactions->attach(node);
    focus->owners.emplace(node.view, node.id);
    if (node.kind == EIDOS_UI_OTP_INPUT || node.kind == EIDOS_UI_INPUT || node.kind == EIDOS_UI_SEARCH_FIELD || node.kind == EIDOS_UI_NUMBER_FIELD ||
        node.kind == EIDOS_UI_EXTENSION)
      shortcuts->attach(node);
  }
  void remove(uint32_t id) {
    menus->removeNode(id);
    shortcuts->removeNode(id);
    transfers->remove(id);
    interactions->remove(id);
    auto node = host->nodes.find(id);
    if (node != host->nodes.end())
      focus->owners.erase(node->second.view);
    focus->cancelPending(id);
  }
  void command(EidosCommand const &c) {
    if (c.op == EIDOS_CANCEL_PENDING_FOCUS)
      focus->cancelPending(c.id);
    else if (c.op == 13 || c.op == 14)
      focus->capture(c);
    else if (c.op == 15 || c.op == 16)
      shortcuts->capture(c);
    else if (c.op >= 17 && c.op <= 20)
      menus->capture(c);
    else if (c.op == 24 || c.op == 25)
      interactions->capture(c);
    else if (c.op >= 26 && c.op <= 29)
      transfers->capture(c);
    else
      throw std::runtime_error("Unknown input command");
  }
  void resume() {
    for (auto &[id, c] : interactions->canvases)
      if ((!c->contacts.empty() ||
           std::any_of(std::begin(c->active), std::end(c->active),
                       [](bool b) { return b; })) &&
          (!interactions->usable(*c) || c->view.Width() <= 0 ||
           c->view.Height() <= 0))
        interactions->cancel(*c);
  }
  void background() {
    ++shortcuts->epoch;
    shortcuts->composition.releaseReturn();
    for (auto &[id, c] : interactions->canvases)
      interactions->cancel(*c);
    if (menus->tracking)
      menus->menus.at(menus->tracking)->popup.Hide();
  }
  void close() {
    if (!host)
      return;
    host->root.GotFocus(got);
    host->root.LostFocus(lost);
    host->root.Loaded(loaded);
    host->root.PreviewKeyDown(key);
    host->root.PreviewKeyUp(keyUp);
    host = nullptr;
    focus->host = nullptr;
    focus->owners.clear();
    shortcuts->close();
    menus->close();
    transfers->close();
    interactions->close();
  }
};
