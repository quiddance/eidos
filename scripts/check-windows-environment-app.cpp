#define EIDOS_EXTERNAL_HOST
#include "main.cpp"
#include <cassert>
#include <cstdio>
static bool has_text(EidosHost *host, const wchar_t *text) {
  for (auto &entry : host->nodes)
    if (readText(entry.second.view) == text)
      return true;
  return false;
}
int main() {
  assert(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
  HWND parent = CreateWindowExW(0, L"STATIC", L"Environment peer",
                                WS_OVERLAPPED, 0, 0, 560, 640, nullptr, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
  assert(parent);
  EidosHost *host =
      eidos_windows_host_create(parent, eidos_app_create(), nullptr);
  assert(host);
  assert(host->environment->delivered &&
         !has_text(host, L"Waiting for native preferences"));
  auto actual = host->environment->read();
  assert(actual[4] && actual[8]);
  for (unsigned i = 0; i < 12; i++)
    SendMessageW(host->root, WM_SETTINGCHANGE, 0, 0);
  assert(eidos_windows_host_drain(host) &&
         host->environment->previous == actual);
  // Exercise the public bridge with owned synthetic snapshots. No system
  // preference is written; native observation above is independently read.
  uint8_t dark[]{1, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0, 0};
  assert(eidos_ui_environment(host->app, {dark, sizeof dark}));
  assert(eidos_windows_host_drain(host));
  assert(has_text(host, L"Color preference: Dark\nMotion preference: Reduce"));
  uint8_t light[]{1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
  assert(eidos_ui_environment(host->app, {light, sizeof light}));
  assert(eidos_windows_host_drain(host));
  assert(has_text(host, L"Color preference: Light\nMotion preference: Allow"));
  auto generation = host->wakeToken.generation;
  auto late = host->environment->wake;
  late->mark();
  eidos_windows_host_dispose(host);
  late->mark();
  assert(late->closed);
  EidosHost *successor =
      eidos_windows_host_create(parent, eidos_app_create(), nullptr);
  assert(successor && successor->wakeToken.generation != generation);
  successor->environment->wake->dirty.store(true);
  SendMessageW(successor->root, WM_APP + 2, generation, 0);
  assert(successor->environment->wake->dirty);
  assert(eidos_windows_host_drain(successor));
  eidos_windows_host_dispose(successor);
  MSG message;
  while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
    TranslateMessage(&message);
    DispatchMessageW(&message);
  }
  DestroyWindow(parent);
  CoUninitialize();
  puts("PASS real Rust Windows environment: initial UISettings, owned "
       "notifications, injected bridge reactivity, late wake close");
  return 0;
}
