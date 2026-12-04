#define EIDOS_EXTERNAL_HOST
#include EIDOS_WINDOWS_MAIN
#include <cassert>
#include <cstdio>
static HWND find(EidosHost *host, uint32_t kind, const wchar_t *text) {
  for (auto &entry : host->nodes)
    if (entry.second.kind == kind && readText(entry.second.view) == text)
      return entry.second.view;
  return nullptr;
}
static void click(EidosHost *host, const wchar_t *text) {
  HWND button = find(host, EIDOS_UI_BUTTON, text);
  assert(button);
  SendMessageW(button, BM_CLICK, 0, 0);
}
static void waitText(EidosHost *host, const wchar_t *text) {
  auto deadline = GetTickCount64() + 5000;
  while (!find(host, EIDOS_UI_TEXT, text)) {
    assert(GetTickCount64() < deadline);
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
      assert(message.message != WM_QUIT);
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
    if (!find(host, EIDOS_UI_TEXT, text))
      MsgWaitForMultipleObjectsEx(0, nullptr, 1000, QS_ALLINPUT,
                                  MWMO_INPUTAVAILABLE);
  }
}
int main() {
  assert(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
  HWND parent =
      CreateWindowW(L"STATIC", L"Eidos asynchronous embedding conformance",
                    WS_OVERLAPPEDWINDOW, 0, 0, 600, 650, nullptr, nullptr,
                    GetModuleHandleW(nullptr), nullptr);
  assert(parent);
  auto *host = eidos_windows_host_create(parent, eidos_app_create(), nullptr);
  assert(host);
  assert(eidos_windows_host_lifecycle(host, EIDOS_LAUNCH));
  click(host, L"Load catalog");
  waitText(host, L"Loaded 1000 records."); // Only native posted wakes drain
                                           // worker results.
  click(host, L"Load catalog");
  click(host, L"Cancel request");
  waitText(host, L"Request cancelled. Existing records retained.");
  HWND mount = find(host, EIDOS_UI_TOGGLE, L"Mount catalog");
  assert(mount);
  click(host, L"Load catalog");
  SendMessageW(mount, BM_CLICK, 0, 0);
  SendMessageW(mount, BM_CLICK, 0, 0);
  waitText(host, L"Choose Load catalog.");
  for (int i = 0; i < 10; i++) {
    click(host, L"Load catalog");
    eidos_windows_host_dispose(host);
    assert(IsWindow(parent));
    host = eidos_windows_host_create(parent, eidos_app_create(), nullptr);
    assert(host);
  }
  eidos_windows_host_dispose(host);
  auto deadline = GetTickCount64() + 300;
  while (GetTickCount64() < deadline) {
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
      assert(message.message != WM_QUIT);
      DispatchMessageW(&message);
    }
    MsgWaitForMultipleObjectsEx(0, nullptr, 20, QS_ALLINPUT,
                                MWMO_INPUTAVAILABLE);
  }
  DestroyWindow(parent);
  CoUninitialize();
  puts("PASS: native asynchronous wakes, typed results, cancellation/unmount, "
       "queued close and repeated host lifetime");
}
