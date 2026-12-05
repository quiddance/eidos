#define EIDOS_EXTERNAL_HOST
#ifndef EIDOS_WINDOWS_MAIN
#define EIDOS_WINDOWS_MAIN "main.cpp"
#endif
#include EIDOS_WINDOWS_MAIN
#include <cassert>
#include <cstdio>
static EidosHost::Node *serviceFind(EidosHost *host, uint32_t kind, const wchar_t *value) {
  for (auto &entry : host->nodes)
    if (entry.second.kind == kind && readText(entry.second.view) == value)
      return &entry.second;
  return nullptr;
}
static void serviceWait(EidosHost *host, const wchar_t *value) {
  ULONGLONG end = GetTickCount64() + 5000;
  while (!serviceFind(host, EIDOS_UI_TEXT, value) && GetTickCount64() < end) {
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
      assert(message.message != WM_QUIT);
      TranslateMessage(&message); DispatchMessageW(&message);
    }
    assert(eidos_windows_host_drain(host));
    Sleep(1);
  }
  assert(serviceFind(host, EIDOS_UI_TEXT, value));
}
static void serviceClick(EidosHost *host, const wchar_t *title) {
  auto *button = serviceFind(host, EIDOS_UI_BUTTON, title);
  assert(button);
  SendMessageW(button->view, BM_CLICK, 0, 0);
}
static EidosHost *serviceHost(HWND parent) {
  auto *host = eidos_windows_host_create(parent, nullptr, nullptr);
  assert(host && eidos_windows_host_lifecycle(host, EIDOS_LAUNCH));
  return host;
}
int main() {
  assert(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
  HWND parent = CreateWindowExW(0, L"STATIC", L"Eidos service conformance", WS_OVERLAPPEDWINDOW,
                                0, 0, 600, 850, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
  assert(parent);
  std::wstring fixture = L"native-fixture-" + std::to_wstring(GetCurrentProcessId()) +
                         L"-" + std::to_wstring(GetTickCount64());
  auto *host = serviceHost(parent);
  serviceClick(host, L"Check capabilities");
  serviceWait(host, L"ReadClipboardText: true; WriteClipboardText: true; OpenUrl: true; ReadPreference: true; WritePreference: true; RemovePreference: true");
  auto *key = serviceFind(host, EIDOS_UI_INPUT, L"greeting");
  auto *value = serviceFind(host, EIDOS_UI_INPUT, L"Saved by Eidos");
  assert(key && value);
  SetWindowTextW(key->view, fixture.c_str());
  SetWindowTextW(value->view, L"persisted UTF-8: \u00e9");
  serviceClick(host, L"Save preference");
  serviceWait(host, L"Preference saved. Close and reopen the app, then load it.");
  std::weak_ptr<EidosServices> retired = host->services;
  eidos_windows_host_dispose(host);
  host = serviceHost(parent);
  key = serviceFind(host, EIDOS_UI_INPUT, L"greeting");
  assert(key);
  SetWindowTextW(key->view, fixture.c_str());
  serviceClick(host, L"Load preference");
  serviceWait(host, L"Preference loaded.");
  assert(serviceFind(host, EIDOS_UI_INPUT, L"persisted UTF-8: \u00e9"));
  serviceClick(host, L"Remove preference");
  serviceWait(host, L"Preference removed.");
  serviceClick(host, L"Load preference");
  serviceWait(host, L"Preference is absent.");
  serviceClick(host, L"Read then unmount demo");
  serviceWait(host, L"Demo unmounted; its queued read and callback were cancelled.");
  assert(host->services->requests.empty());
  serviceClick(host, L"Check capabilities");
  std::weak_ptr<EidosServices> finalRetired = host->services;
  eidos_windows_host_dispose(host);
  ULONGLONG end = GetTickCount64() + 5000;
  while ((!retired.expired() || !finalRetired.expired()) && GetTickCount64() < end) Sleep(1);
  assert(retired.expired() && finalRetired.expired());
  MSG message;
  while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
    assert(message.message != WM_QUIT);
    DispatchMessageW(&message);
  }
  assert(IsWindow(parent));
  DestroyWindow(parent);
  CoUninitialize();
  puts("PASS real Rust Windows services: capabilities, persistence/reopen/remove, scope cancellation, queued close");
}
