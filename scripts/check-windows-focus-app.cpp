#define EIDOS_EXTERNAL_HOST
#include "main.cpp"
#include <cassert>
#include <cstdio>
static HWND named(EidosHost *host, const wchar_t *label) {
  for (auto &entry : host->nodes) if (readText(entry.second.view) == label) return entry.second.view;
  return nullptr;
}
static void settle(EidosHost *host) {
  MSG message;
  for (unsigned i = 0; i < 100 && PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE); ++i) {
    TranslateMessage(&message); DispatchMessageW(&message);
  }
  assert(eidos_windows_host_drain(host));
}
static void click(EidosHost *host, const wchar_t *label) {
  HWND view = named(host, label); assert(view);
  SendMessageW(view, BM_CLICK, 0, 0); settle(host);
}
static bool composite_update(void *, EidosBytes) { return true; }
static void composite_dispose(void *) {}
static EidosUiSize composite_measure(void *, float, float) { return {200, 30}; }
static EidosHost *close_on_focus;
static bool composite_focus(void *context) {
  if (close_on_focus) {
    EidosHost *host = close_on_focus; close_on_focus = nullptr;
    eidos_windows_host_dispose(host); return false;
  }
  HWND editor = static_cast<HWND>(context); SetFocus(editor); return GetFocus() == editor;
}
static bool composite(void *, HWND parent, EidosBytes, EidosBytes, EidosNativeCallbacks, EidosNativeView *out) {
  HWND box = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE, 0, 0, 200, 30, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
  HWND editor = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 200, 30, box, nullptr, GetModuleHandleW(nullptr), nullptr);
  if (!box || !editor) return false;
  *out = {box, editor, composite_update, composite_measure, composite_dispose, composite_focus}; return true;
}
int main(int argc, char **) {
  assert(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
  HWND window = CreateWindowExW(0, L"STATIC", L"Focus fixture", WS_OVERLAPPEDWINDOW,
                                0, 0, 560, 1000, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
  assert(window);
  EidosNativeRegistry registry; assert(registry.add("dev.eidos.slider", 1, composite, nullptr));
  EidosHost *host = eidos_windows_host_create(window, eidos_app_create(), &registry);
  if (!host) { fprintf(stderr, "Host creation failed: %s\n", eidos_windows_host_error()); return 3; }
  assert(eidos_windows_host_resize(host, 560, 1000));
  assert(host->focus);
  settle(host);
  click(host, L"Focus name"); assert(named(host, L"Name focused: false"));
  if (argc > 1) {
    ShowWindow(window, SW_SHOW); SetForegroundWindow(window); settle(host);
    if (GetForegroundWindow() != window || GetActiveWindow() != window) {
      puts("BLOCKED: owned window activation refused"); return 2;
    }
    click(host, L"Focus name"); assert(named(host, L"Name focused: true"));
    click(host, L"Focus notes"); assert(named(host, L"Notes focused: true"));
    click(host, L"Enable name field"); click(host, L"Focus name");
    assert(named(host, L"Name focused: false"));
    click(host, L"Focus level"); assert(named(host, L"Level focused: true"));
    assert(GetParent(GetFocus()) != host->root);
    click(host, L"Focus conditional"); assert(named(host, L"Conditional focused: true"));
    click(host, L"Remove conditional target"); assert(!named(host, L"Conditional focused: true"));
  }
  auto generation = host->wakeToken.generation;
  host->focus->mark();
  if (argc > 1) {
    close_on_focus = host;
    SendMessageW(named(host, L"Focus level"), BM_CLICK, 0, 0);
    MSG queued;
    for (unsigned i = 0; i < 100 && PeekMessageW(&queued, nullptr, 0, 0, PM_REMOVE); ++i)
      DispatchMessageW(&queued);
    assert(!close_on_focus);
  } else eidos_windows_host_dispose(host);
  EidosHost *successor = eidos_windows_host_create(window, eidos_app_create(), &registry);
  assert(successor && successor->wakeToken.generation != generation);
  SendMessageW(successor->root, WM_APP + 2, generation, 0);
  eidos_windows_host_dispose(successor); DestroyWindow(window);
  MSG message; while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
  CoUninitialize(); puts("PASS Windows Focus Lab: inactive refusal, queued close; visible cases only with argument");
}
