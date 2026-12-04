#define EIDOS_EXTERNAL_HOST
#include EIDOS_WINDOWS_MAIN
#include <cassert>
#include <cstdio>
#include <commctrl.h>

static EidosHost::Node *find(EidosHost *host, uint32_t kind,
                             const wchar_t *text = nullptr) {
  for (auto &entry : host->nodes)
    if (entry.second.kind == kind &&
        (!text || readText(entry.second.view) == text))
      return &entry.second;
  return nullptr;
}
static void click(EidosHost *host, const wchar_t *text) {
  auto *node = find(host, EIDOS_UI_BUTTON, text);
  assert(node);
  SendMessageW(node->view, BM_CLICK, 0, 0);
  eidos_windows_host_drain(host);
}
static void toggle(EidosHost *host, const wchar_t *text) {
  auto *node = find(host, EIDOS_UI_TOGGLE, text);
  assert(node);
  SendMessageW(node->view, BM_CLICK, 0, 0);
  eidos_windows_host_drain(host);
}
int main() {
  assert(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  HWND parent = CreateWindowExW(0, L"STATIC", L"Eidos embedding conformance",
                                WS_OVERLAPPEDWINDOW, 0, 0, 600, 650, nullptr,
                                nullptr, GetModuleHandleW(nullptr), nullptr);
  assert(parent);
  EidosNativeRegistry empty;
  assert(!eidos_windows_host_create(parent, eidos_app_create(), &empty));
  assert(std::string(eidos_windows_host_error())
             .find("unsupported native extension") != std::string::npos);
  auto *first = eidos_windows_host_create(parent, eidos_app_create(), nullptr);
  auto *second = eidos_windows_host_create(parent, nullptr, nullptr);
  assert(first && second && IsWindow(parent));
  assert(GetParent(eidos_windows_host_root(first)) == parent);
  SetWindowPos(first->root, nullptr, 30, 40, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
  eidos_windows_host_resize(first, 500, 550);
  RECT position{};
  GetWindowRect(first->root, &position);
  MapWindowPoints(nullptr, parent, reinterpret_cast<POINT *>(&position), 2);
  assert(position.left == 30 && position.top == 40);
  auto *range = find(first, EIDOS_UI_EXTENSION);
  assert(range);
  assert(SendMessageW(range->view, TBM_GETPOS, 0, 0) == 25);
  click(first, L"Set value to 75");
  range = find(first, EIDOS_UI_EXTENSION);
  assert(SendMessageW(range->view, TBM_GETPOS, 0, 0) == 75);
  SendMessageW(range->view, TBM_SETPOS, TRUE, 42);
  SendMessageW(range->view, WM_KEYUP, VK_RIGHT, 0);
  assert(!first->extensionEvents.empty());
  eidos_windows_host_drain(first);
  assert(find(first, EIDOS_UI_TEXT, L"Value: 42.0"));
  // A native event queued before disable is a harmless stale delivery.
  SendMessageW(range->view, TBM_SETPOS, TRUE, 60);
  SendMessageW(range->view, WM_KEYUP, VK_RIGHT, 0);
  toggle(first, L"Enable native range");
  assert(find(first, EIDOS_UI_TEXT, L"Value: 42.0"));
  for (int i = 0; i < 20; i++) {
    toggle(first, L"Mount native range");
    assert(!find(first, EIDOS_UI_EXTENSION));
    toggle(first, L"Mount native range");
    assert(find(first, EIDOS_UI_EXTENSION));
  }
  HWND firstRoot = first->root;
  eidos_windows_host_dispose(first);
  assert(!IsWindow(firstRoot) && IsWindow(parent) && IsWindow(second->root));
  assert(eidos_windows_host_lifecycle(second, EIDOS_BACKGROUND));
  assert(eidos_windows_host_lifecycle(second, EIDOS_FOREGROUND));
  assert(!eidos_windows_host_lifecycle(
      second, 99)); // Fail closed, no exception through C.
  assert(std::string(eidos_windows_host_error()).find("invalid lifecycle") !=
         std::string::npos);
  eidos_windows_host_dispose(second);
  assert(IsWindow(parent));
  MSG message;
  while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
    assert(message.message != WM_QUIT);
    DispatchMessageW(&message);
  }
  DestroyWindow(parent);
  CoUninitialize();
  puts("PASS: two embedded native hosts, binary range events, deferred "
       "disabled events, remount, explicit errors and independent disposal");
}
