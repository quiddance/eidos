#pragma once
#include <interactioncontext.h>
#include <set>
#include <windowsx.h>
#pragma comment(lib, "ninput.lib")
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
struct Coordinator;
struct Canvas {
  Coordinator *owner;
  uint32_t id, kinds = 0, flags = 0, supported = 0;
  uint64_t revision = 0;
  HWND window;
  HINTERACTIONCONTEXT context = nullptr;
  std::set<uint32_t> contacts;
  std::set<uint64_t> delivered;
  uint32_t deliveredGestures = 0;
  bool cancelPending = false, capabilitiesPending = false;
  bool active[4]{};
  std::array<std::array<uint8_t, 16>, 4> last{}, lastDelivered{};
  bool hasLast[4]{};
  bool cancelling = false;
  ~Canvas() {
    if (context)
      DestroyInteractionContext(context);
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
    if (host && !host->applying && !host->settling && !posted &&
        (!events.empty() || overflow || capabilities))
      posted = PostMessageW(host->root, WM_APP + 6, host->wakeToken.generation,
                            0) != 0;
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
        if (c.context)
          StopInteractionContext(c.context);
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
      host->schedule();
  }
  void drain() {
    posted = false;
    if (!host || host->applying || host->settling)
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
      float factor = 1;
      if (host) {
        auto node = host->nodes.find(c.id);
        if (node != host->nodes.end()) {
          RECT bounds;
          GetClientRect(c.window, &bounds);
          float dpi = GetDpiForWindow(c.window) / 96.f;
          factor = std::min(bounds.right / dpi / node->second.drawing.width,
                            bounds.bottom / dpi / node->second.drawing.height);
        }
      }
      if (!std::isfinite(factor) || factor <= 0)
        factor = 1;
      if (kind == 4 && host) {
        auto &n = host->lookup(c.id);
        RECT bounds;
        GetClientRect(c.window, &bounds);
        float dpi = GetDpiForWindow(c.window) / 96.f;
        x -= (bounds.right / dpi - n.drawing.width * factor) / 2;
        y -= (bounds.bottom / dpi - n.drawing.height * factor) / 2;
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
    if (c.context)
      StopInteractionContext(c.context);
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
  static void CALLBACK output(void *data,
                              const INTERACTION_CONTEXT_OUTPUT *output) {
    auto &c = *static_cast<Canvas *>(data);
    auto &s = *c.owner;
    if (!s.host || c.cancelling)
      return;
    uint32_t phase = (output->interactionFlags & INTERACTION_FLAG_CANCEL)  ? 3
                     : (output->interactionFlags & INTERACTION_FLAG_END)   ? 2
                     : (output->interactionFlags & INTERACTION_FLAG_BEGIN) ? 0
                                                                           : 1;
    float dpi = GetDpiForWindow(c.window) / 96.f;
    if (output->interactionId == INTERACTION_ID_MANIPULATION) {
      const auto &value = output->arguments.manipulation.cumulative;
      for (unsigned i = 0; i < 3; i++)
        if (c.kinds & (1u << i)) {
          c.active[i] = phase < 2;
          s.gesture(c, i + 1, phase, i == 0 ? value.translationX / dpi : 0,
                    i == 0 ? value.translationY / dpi : 0,
                    i == 1 ? value.scale : 1, i == 2 ? value.rotation : 0);
        }
    } else if (output->interactionId == INTERACTION_ID_HOLD && (c.kinds & 8)) {
      c.active[3] = phase < 2;
      POINT point{(LONG)output->x, (LONG)output->y};
      ScreenToClient(c.window, &point);
      s.gesture(c, 4, phase, point.x / dpi, point.y / dpi);
    }
  }
  Canvas &canvas(uint32_t id) {
    auto found = canvases.find(id);
    if (found != canvases.end())
      return *found->second;
    auto &node = host->lookup(id);
    if (node.kind != EIDOS_UI_CANVAS)
      throw std::runtime_error("Interaction target is not canvas");
    auto c = std::make_unique<Canvas>();
    c->owner = this;
    c->id = id;
    c->window = node.view;
    auto *result = c.get();
    canvases.emplace(id, std::move(c));
    return *result;
  }
  void capture(const EidosCommand &command) {
    auto &c = canvas(command.id);
    if (command.op == 25) {
      if (command.text.len)
        throw std::runtime_error("Invalid gesture removal");
      cancel(c);
      if (c.context) {
        DestroyInteractionContext(c.context);
        c.context = nullptr;
      }
      if (c.capabilitiesPending) {
        c.capabilitiesPending = false;
        capabilities--;
      }
      c.revision = 0;
      c.kinds = 0;
      c.flags = 0;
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
    if (c.context) {
      DestroyInteractionContext(c.context);
      c.context = nullptr;
    }
    c.revision = revision;
    c.kinds = kinds;
    c.flags = flags;
    c.supported = 0;
    if (SUCCEEDED(CreateInteractionContext(&c.context))) {
      INTERACTION_CONTEXT_CONFIGURATION configuration[2]{};
      configuration[0].interactionId = INTERACTION_ID_MANIPULATION;
      unsigned manipulation = INTERACTION_CONFIGURATION_FLAG_MANIPULATION;
      if (kinds & 1)
        manipulation |=
            INTERACTION_CONFIGURATION_FLAG_MANIPULATION_TRANSLATION_X |
            INTERACTION_CONFIGURATION_FLAG_MANIPULATION_TRANSLATION_Y;
      if (kinds & 2)
        manipulation |= INTERACTION_CONFIGURATION_FLAG_MANIPULATION_SCALING;
      if (kinds & 4)
        manipulation |= INTERACTION_CONFIGURATION_FLAG_MANIPULATION_ROTATION;
      configuration[0].enable = static_cast<INTERACTION_CONFIGURATION_FLAGS>(
          (kinds & 7) ? manipulation : 0);
      configuration[1].interactionId = INTERACTION_ID_HOLD;
      configuration[1].enable = static_cast<INTERACTION_CONFIGURATION_FLAGS>(
          (kinds & 8) ? INTERACTION_CONFIGURATION_FLAG_HOLD : 0);
      if (SUCCEEDED(SetPropertyInteractionContext(
              c.context, INTERACTION_CONTEXT_PROPERTY_MEASUREMENT_UNITS, 1)) &&
          SUCCEEDED(RegisterOutputCallbackInteractionContext(c.context, output,
                                                             &c)) &&
          SUCCEEDED(SetInteractionConfigurationInteractionContext(
              c.context, 2, configuration)))
        c.supported = 15;
      else {
        DestroyInteractionContext(c.context);
        c.context = nullptr;
      }
    }
    gesture(c, 0, 0, 0, 0, 0, 0);
  }
  bool input(uint32_t id, UINT message, WPARAM wparam, LPARAM lparam) {
    if (!host || host->applying)
      return false;
    Canvas &c = canvas(id);
    if (!IsWindowVisible(c.window) || !IsWindowEnabled(c.window)) {
      cancel(c);
      return false;
    }
    if (message == WM_POINTERCAPTURECHANGED) {
      cancel(c);
      return true;
    }
    if (message == WM_POINTERDOWN || message == WM_POINTERUPDATE ||
        message == WM_POINTERUP) {
      uint32_t pointerId = GET_POINTERID_WPARAM(wparam);
      POINTER_INFO info{};
      if (!GetPointerInfo(pointerId, &info))
        return false;
      if (info.pointerType == PT_MOUSE)
        return false;
      bool down = message == WM_POINTERDOWN;
      auto present = c.contacts.find(pointerId) != c.contacts.end();
      if (down && !present) {
        if (c.contacts.size() >= 32)
          return true;
        c.contacts.insert(pointerId);
        present = true;
      }
      bool delegate = parentScroll(c) && !(c.flags & 2);
      if (!present)
        return !delegate;
      POINT p = info.ptPixelLocation;
      ScreenToClient(c.window, &p);
      float dpi = GetDpiForWindow(c.window) / 96.f;
      bool pressure = false;
      float force = 0;
      uint32_t device = info.pointerType == PT_TOUCH ? 2
                        : info.pointerType == PT_PEN ? 3
                                                     : 0;
      if (device == 3) {
        POINTER_PEN_INFO pen{};
        if (GetPointerPenInfo(pointerId, &pen) &&
            (pen.penMask & PEN_MASK_PRESSURE)) {
          pressure = true;
          force = std::clamp(pen.pressure / 1024.f, 0.f, 1.f);
        }
      }
      if (device == 2) {
        POINTER_TOUCH_INFO touch{};
        if (GetPointerTouchInfo(pointerId, &touch) &&
            (touch.touchMask & TOUCH_MASK_PRESSURE)) {
          pressure = true;
          force = std::clamp(touch.pressure / 1024.f, 0.f, 1.f);
        }
      }
      uint32_t phase = (info.pointerFlags & POINTER_FLAG_CANCELED) ? 3
                       : down                                      ? 0
                       : message == WM_POINTERUP                   ? 2
                                                                   : 1;
      uint32_t buttons =
          (info.pointerFlags & POINTER_FLAG_FIRSTBUTTON ? 1 : 0) |
          (info.pointerFlags & POINTER_FLAG_SECONDBUTTON ? 2 : 0) |
          (info.pointerFlags & POINTER_FLAG_THIRDBUTTON ? 4 : 0);
      pointer(c, phase, pointerId, device, p.x / dpi, p.y / dpi, buttons,
              pressure, force);
      if (c.context && ((c.flags & 2) || !parentScroll(c))) {
        if (FAILED(
                BufferPointerPacketsInteractionContext(c.context, 1, &info)) ||
            FAILED(ProcessBufferedPacketsInteractionContext(c.context)))
          cancel(c);
      } else if (delegate && phase == 1)
        cancel(c);
      if (phase >= 2)
        c.contacts.erase(pointerId);
      return !delegate;
    }
    if (message == WM_MOUSEWHEEL || message == WM_MOUSEHWHEEL) {
      POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
      ScreenToClient(c.window, &point);
      float dpi = GetDpiForWindow(c.window) / 96.f;
      UINT lines = 3;
      SystemParametersInfoW(message == WM_MOUSEHWHEEL ? SPI_GETWHEELSCROLLCHARS
                                                      : SPI_GETWHEELSCROLLLINES,
                            0, &lines, 0);
      float step = lines == WHEEL_PAGESCROLL
                       ? float(host->lookup(id).frame.height)
                       : float(lines) * 16.f;
      float delta = GET_WHEEL_DELTA_WPARAM(wparam) / 120.f * step;
      pointer(c, 6, 0, 1, point.x / dpi, point.y / dpi, 0, false, 0,
              message == WM_MOUSEHWHEEL ? delta : 0,
              message == WM_MOUSEWHEEL ? -delta : 0);
      return (c.flags & 1) != 0;
    }
    return false;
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
