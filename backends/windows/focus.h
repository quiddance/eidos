#pragma once
#include "host.h"
#include <commctrl.h>
#include <stdexcept>
static void check(EidosUi *, int);
namespace eidos_focus {
struct Observation {
  EidosHost *host;
  HWINEVENTHOOK hook = nullptr;
  HWND watched = nullptr;
  uint32_t request = 0, last = UINT32_MAX;
  bool dirty = true, draining = false, queued = false;
  inline static thread_local std::unordered_map<HWINEVENTHOOK, Observation *> observers;
  explicit Observation(EidosHost *owner) : host(owner) {
    hook = SetWinEventHook(EVENT_OBJECT_FOCUS, EVENT_OBJECT_FOCUS, nullptr,
                          event, GetCurrentProcessId(), GetCurrentThreadId(),
                          WINEVENT_OUTOFCONTEXT);
    if (!hook) throw std::runtime_error("could not observe native focus");
    try { observers.emplace(hook, this); }
    catch (...) { UnhookWinEvent(hook); hook = nullptr; throw; }
  }
  void schedule() {
    if (host && !host->stopped && !queued && (dirty || request))
      queued = PostMessageW(host->root, WM_APP + 3, host->wakeToken.generation, 0) != FALSE;
  }
  void mark() { dirty = true; schedule(); }
  static void CALLBACK event(HWINEVENTHOOK hook, DWORD, HWND, LONG, LONG,
                             DWORD, DWORD) {
    auto it = observers.find(hook);
    if (it != observers.end()) it->second->mark();
  }
  static LRESULT CALLBACK watch(HWND window, UINT message, WPARAM w, LPARAM l,
                                UINT_PTR id, DWORD_PTR context) {
    auto *self = reinterpret_cast<Observation *>(context);
    if (message == WM_SETFOCUS || message == WM_KILLFOCUS || message == WM_NCDESTROY)
      self->mark();
    if (message == WM_NCDESTROY) {
      self->watched = nullptr;
      RemoveWindowSubclass(window, watch, id);
    }
    return DefSubclassProc(window, message, w, l);
  }
  static bool ownerKind(uint32_t kind) {
    return kind != EIDOS_UI_COLUMN && kind != EIDOS_UI_ROW &&
           kind != EIDOS_UI_STACK && kind != EIDOS_UI_SCROLL &&
           kind != EIDOS_UI_VIRTUAL_LIST;
  }
  uint32_t owner(HWND window) {
    while (window && window != host->root) {
      auto token = reinterpret_cast<UINT_PTR>(GetPropW(window, L"EidosNode"));
      if (token) {
        auto it = host->nodes.find(static_cast<uint32_t>(token - 1));
        if (it != host->nodes.end() && it->second.view == window && ownerKind(it->second.kind))
          return it->first;
      }
      window = GetParent(window);
    }
    return 0;
  }
  bool enabled(HWND window) {
    for (; window; window = GetParent(window)) {
      if (!IsWindowEnabled(window)) return false;
      if (window == host->root) return true;
    }
    return false;
  }
  void capture(const EidosCommand &command) {
    if (command.op == EIDOS_REQUEST_FOCUS) request = command.id;
    dirty = true;
  }
  void drain() {
    queued = false;
    if (!host || draining || host->stopped || host->applying || host->settling || host->pumping) return;
    draining = true;
    if (request) {
      uint32_t target = std::exchange(request, 0);
      auto it = host->nodes.find(target);
      HWND top = GetAncestor(host->root, GA_ROOT);
      if (it != host->nodes.end() && top == GetForegroundWindow() && top == GetActiveWindow()) {
        auto &node = it->second;
        if (ownerKind(node.kind) && enabled(node.view) && IsWindowVisible(node.view) &&
            IsChild(host->root, node.view)) {
          if (node.native.request_focus) node.native.request_focus(node.native.state);
          else if (GetWindowLongPtrW(node.view, GWL_STYLE) & WS_TABSTOP) SetFocus(node.view);
        }
      }
      if (!host) { draining = false; return; }
      dirty = true;
    }
    if (dirty) {
      dirty = false;
      HWND current = GetFocus();
      if (current != watched) {
        if (watched) RemoveWindowSubclass(watched, watch, reinterpret_cast<UINT_PTR>(this));
        watched = nullptr;
        if (current && IsChild(host->root, current) &&
            SetWindowSubclass(current, watch, reinterpret_cast<UINT_PTR>(this), reinterpret_cast<DWORD_PTR>(this)))
          watched = current;
      }
      uint32_t value = owner(current);
      if (value != last) {
        last = value;
        uint8_t bytes[12] = {1};
        for (unsigned i = 0; i < 4; ++i) bytes[4 + i] = static_cast<uint8_t>(value >> (i * 8));
        int result = eidos_ui_focus(host->app, {bytes, sizeof bytes});
        if (host) { check(host->app, result); host->schedule(); }
      }
    }
    draining = false;
  }
  void close() {
    host = nullptr;
    if (watched) RemoveWindowSubclass(watched, watch, reinterpret_cast<UINT_PTR>(this));
    watched = nullptr;
    if (hook) { observers.erase(hook); UnhookWinEvent(hook); hook = nullptr; }
  }
  ~Observation() { close(); }
};
}
