#pragma once
#include "host.h"
#include <commctrl.h>
#include <imm.h>
#include <stdexcept>
#pragma comment(lib, "imm32.lib")
static void check(EidosUi *, int);
namespace eidos_shortcuts {
struct Binding { uint32_t id, scope, kind, key, modifiers, enabled, editing; uint64_t revision; };
struct Invocation { uint32_t id; uint64_t revision; HWND origin; uint64_t editorEpoch; uint32_t owner; };
struct Coordinator {
  EidosHost *host;
  std::map<uint32_t, Binding> bindings;
  std::deque<Invocation> pending;
  std::unordered_map<HWND, uint32_t> editors; // 0 unknown, 1 idle, 2 composing
  uint64_t editorEpoch = 0;
  bool queued = false, draining = false;
  bool safeTranslation = false;
  explicit Coordinator(EidosHost *h) : host(h) {
    OSVERSIONINFOEXW version{}; version.dwOSVersionInfoSize = sizeof version;
    version.dwMajorVersion = 10; version.dwBuildNumber = 14393;
    DWORDLONG mask = VerSetConditionMask(0,VER_MAJORVERSION,VER_GREATER_EQUAL);
    mask = VerSetConditionMask(mask,VER_MINORVERSION,VER_GREATER_EQUAL);
    mask = VerSetConditionMask(mask,VER_BUILDNUMBER,VER_GREATER_EQUAL);
    safeTranslation = VerifyVersionInfoW(&version,VER_MAJORVERSION|VER_MINORVERSION|VER_BUILDNUMBER,mask) != FALSE;
  }
  static uint64_t integer(const uint8_t *p, unsigned n) {
    uint64_t value = 0; for (unsigned i = 0; i < n; ++i) value |= uint64_t(p[i]) << (8 * i); return value;
  }
  static bool editor(HWND window) {
    wchar_t name[64]{}; GetClassNameW(window, name, 64);
    return _wcsicmp(name, L"Edit") == 0 || _wcsicmp(name, L"RichEdit20W") == 0 || _wcsicmp(name, L"RICHEDIT50W") == 0;
  }
  static LRESULT CALLBACK editorProc(HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR context) {
    auto *self = reinterpret_cast<Coordinator *>(context);
    if (message == WM_DEADCHAR || message == WM_SYSDEADCHAR) { self->editors[window] = 2; ++self->editorEpoch; }
    if (message == WM_CHAR && self->editors[window] == 2 && !ImmIsIME(GetKeyboardLayout(0))) { self->editors[window] = 1; ++self->editorEpoch; }
    if (message == WM_IME_STARTCOMPOSITION) { self->editors[window] = 2; ++self->editorEpoch; }
    if (message == WM_IME_ENDCOMPOSITION) { self->editors[window] = 1; ++self->editorEpoch; }
    if (message == WM_SETFOCUS || message == WM_KILLFOCUS) { ++self->editorEpoch; self->pending.clear(); }
    if (message == WM_NCDESTROY) {
      self->editors.erase(window); ++self->editorEpoch;
      RemoveWindowSubclass(window, editorProc, id);
    }
    return DefSubclassProc(window, message, w, l);
  }
  void track(HWND window, bool beforeFocus = false) {
    if (!editor(window) || editors.count(window)) return;
    editors.emplace(window, beforeFocus || !ImmIsIME(GetKeyboardLayout(0)) ? 1u : 0u);
    if (!SetWindowSubclass(window, editorProc, reinterpret_cast<UINT_PTR>(this), reinterpret_cast<DWORD_PTR>(this))) editors.erase(window);
  }
  void trackTree(HWND window) {
    track(window, GetFocus() != window);
    for (HWND child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) trackTree(child);
  }
  EidosHost::Node *owner(HWND window) {
    if (!host || (window != host->root && !IsChild(host->root, window))) return nullptr;
    for (; window && window != host->root; window = GetParent(window)) {
      UINT_PTR token = reinterpret_cast<UINT_PTR>(GetPropW(window, L"EidosNode"));
      if (token) { auto it = host->nodes.find(static_cast<uint32_t>(token - 1));
        if (it != host->nodes.end() && it->second.view == window) return &it->second; }
    }
    for (auto &entry : host->nodes) if (entry.second.parent < 0) return &entry.second;
    return nullptr;
  }
  bool active(HWND origin) {
    if (!host || host->stopped || GetFocus() != origin || !origin) return false;
    HWND top = GetAncestor(host->root, GA_ROOT);
    if (top != GetForegroundWindow() || top != GetActiveWindow()) return false;
    for (HWND w = origin; w; w = GetParent(w)) {
      if (!IsWindowEnabled(w) || !IsWindowVisible(w)) return false;
      if (w == host->root) return true;
    }
    return false;
  }
  uint32_t keyboard(HWND origin, EidosHost::Node *node) {
    if (editor(origin)) {
      track(origin);
      if (!editors.count(origin)) return EIDOS_KEYBOARD_UNKNOWN;
      if (editors[origin] == 2) return EIDOS_KEYBOARD_COMPOSING;
      if (ImmIsIME(GetKeyboardLayout(0))) {
        HIMC context = ImmGetContext(origin);
        if (!context) return EIDOS_KEYBOARD_UNKNOWN;
        LONG length = ImmGetCompositionStringW(context, GCS_COMPSTR, nullptr, 0);
        ImmReleaseContext(origin, context);
        if (length > 0) return EIDOS_KEYBOARD_COMPOSING;
        if (length < 0 || editors[origin] == 0) return EIDOS_KEYBOARD_UNKNOWN;
      }
      return EIDOS_KEYBOARD_TEXT_INPUT;
    }
    if (node->kind == EIDOS_UI_EXTENSION) {
      if (node->native.keyboard_state) return node->native.keyboard_state(node->native.state);
      if (GetPropW(node->view, eidos_controls::Property)) return EIDOS_KEYBOARD_NAVIGATION;
      return EIDOS_KEYBOARD_UNKNOWN;
    }
    return EIDOS_KEYBOARD_NAVIGATION;
  }
  struct Context { HWND origin = nullptr; uint32_t owner = 0, state = 0; std::vector<uint32_t> scopes; };
  Context context(HWND origin) {
    Context result;
    if (!active(origin)) return result;
    auto *node = owner(origin); if (!node) return result;
    uint32_t id = node->id;
    uint32_t state = keyboard(origin,node);
    if (!host || !active(origin) || state == EIDOS_KEYBOARD_UNKNOWN || state >= EIDOS_KEYBOARD_COMPOSING) return result;
    node = owner(origin); if (!node || node->id != id) return result;
    while (node) {
      if (!IsWindowVisible(node->view) || !IsWindowEnabled(node->view) ||
          ((node->appearance.mask & 128) && !node->appearance.enabled)) return Context{};
      result.scopes.push_back(node->id);
      if (node->parent < 0) break;
      auto it = host->nodes.find(static_cast<uint32_t>(node->parent));
      if (it == host->nodes.end()) return Context{};
      node = &it->second;
    }
    result.origin = origin; result.owner = id; result.state = state; return result;
  }
  Binding winner(const Context &context, uint32_t kind, uint32_t key, uint32_t modifiers) {
    for (uint32_t scope : context.scopes) for (const auto &entry : bindings) {
      const Binding &b = entry.second;
      if (b.scope == scope && b.kind == kind && b.key == key && b.modifiers == modifiers && b.enabled &&
          (b.editing || context.state != EIDOS_KEYBOARD_TEXT_INPUT)) return b;
    }
    return {};
  }
  void capture(const EidosCommand &command) {
    if (!command.id) throw std::runtime_error("invalid shortcut registration");
    if (command.op == EIDOS_SHORTCUT_REMOVE) {
      if (command.text.len || command.label.len) throw std::runtime_error("invalid shortcut removal");
      bindings.erase(command.id);
      pending.erase(std::remove_if(pending.begin(), pending.end(), [&](const Invocation &p) { return p.id == command.id; }), pending.end());
      return;
    }
    if (command.index != 1 || command.parent < 0 || command.text.len != 28 || !command.text.data ||
        !command.label.data || !command.label.len || command.label.len > 256) throw std::runtime_error("invalid shortcut payload");
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, reinterpret_cast<const char *>(command.label.data), static_cast<int>(command.label.len), nullptr, 0);
    if (!count) throw std::runtime_error("invalid shortcut label");
    std::wstring label(count, 0);
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, reinterpret_cast<const char *>(command.label.data), static_cast<int>(command.label.len), label.data(), count);
    for (wchar_t c : label) if (c < 32 || (c >= 127 && c <= 159) || c == 0x2028 || c == 0x2029) throw std::runtime_error("invalid shortcut label");
    const uint8_t *p = command.text.data;
    Binding b{command.id, static_cast<uint32_t>(command.parent), static_cast<uint32_t>(integer(p+8,4)), static_cast<uint32_t>(integer(p+12,4)), static_cast<uint32_t>(integer(p+16,4)), static_cast<uint32_t>(integer(p+20,4)), static_cast<uint32_t>(integer(p+24,4)), integer(p,8)};
    bool character = b.kind == 0 && (b.key >= 32 && b.key <= 126 && !(b.key >= 'A' && b.key <= 'Z')) && (b.modifiers == 1 || b.modifiers == 2);
    if (!b.revision || b.enabled > 1 || b.editing > 1 || (!character && !(b.kind == 1 && !b.key && !b.modifiers)) ||
        (!bindings.count(b.id) && bindings.size() >= 1024)) throw std::runtime_error("invalid shortcut descriptor");
    bindings[b.id] = b;
  }
  void removeNode(uint32_t id) {
    for (auto it = bindings.begin(); it != bindings.end();) {
      if (it->second.scope == id) it = bindings.erase(it); else ++it;
    }
  }
  void schedule() {
    if (host && !host->stopped && !pending.empty() && !queued)
      queued = PostMessageW(host->root, WM_APP + 4, host->wakeToken.generation, 0) != FALSE;
  }
  bool match(uint32_t kind, uint32_t key, uint32_t modifiers, HWND origin) {
    if (!host || host->applying || host->settling || pending.size() >= 64) return false;
    Context current = context(origin);
    if (!host || !current.origin || pending.size() >= 64) return false;
    Binding b = winner(current,kind,key,modifiers);
    if (!b.id) return false;
    pending.push_back({b.id,b.revision,origin,editorEpoch,current.owner}); schedule(); return true;
  }
  bool preprocess(const MSG &message) {
    if (!host || message.message != WM_KEYDOWN) return false;
    HWND origin = GetFocus();
    if (message.hwnd != origin || !active(origin)) return false;
    BYTE state[256]; if (!GetKeyboardState(state)) return false;
    if ((state[VK_MENU] | state[VK_LWIN] | state[VK_RWIN] | state[VK_RMENU]) & 128) return false;
    bool control = (state[VK_CONTROL] & 128) != 0, shift = (state[VK_SHIFT] & 128) != 0;
    if (message.wParam == VK_ESCAPE) return !control && !shift && match(1,0,0,origin);
    if (!control || !safeTranslation) return false;
    state[VK_CONTROL] = state[VK_LCONTROL] = state[VK_RCONTROL] = 0;
    state[VK_SHIFT] = state[VK_LSHIFT] = state[VK_RSHIFT] = state[VK_CAPITAL] = 0;
    wchar_t text[8]{};
    int count = ToUnicodeEx(static_cast<UINT>(message.wParam), static_cast<UINT>((message.lParam >> 16) & 255), state, text, 8, 4, GetKeyboardLayout(0));
    if (count != 1) return false;
    uint32_t key = text[0]; if (key >= 'A' && key <= 'Z') key += 'a'-'A';
    if (!(key >= 32 && key <= 126)) return false;
    return match(0,key,shift ? 2 : 1,origin);
  }
  void drain() {
    queued = false;
    if (!host || draining || host->applying || host->settling || host->pumping) return;
    draining = true;
    while (host && !pending.empty()) {
      Invocation call = pending.front(); pending.pop_front();
      auto it = bindings.find(call.id);
      if (it == bindings.end() || it->second.revision != call.revision || call.editorEpoch != editorEpoch) continue;
      Binding b = it->second;
      Context current = context(call.origin);
      if (!host || !current.origin || current.owner != call.owner || call.editorEpoch != editorEpoch) continue;
      Binding selected = winner(current,b.kind,b.key,b.modifiers);
      if (selected.id != call.id || selected.revision != call.revision) continue;
      uint8_t bytes[16] = {1};
      for (unsigned i=0;i<4;++i) bytes[4+i] = static_cast<uint8_t>(call.id >> (8*i));
      for (unsigned i=0;i<8;++i) bytes[8+i] = static_cast<uint8_t>(call.revision >> (8*i));
      int result = eidos_ui_shortcut(host->app, {bytes,sizeof bytes});
      if (host) { check(host->app,result); host->schedule(); }
    }
    draining = false;
  }
  void close() {
    host = nullptr; pending.clear(); bindings.clear();
    for (const auto &editor : editors) RemoveWindowSubclass(editor.first, editorProc, reinterpret_cast<UINT_PTR>(this));
    editors.clear();
  }
  ~Coordinator() { close(); }
};
}
