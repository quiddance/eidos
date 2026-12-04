#define EIDOS_EXTERNAL_HOST
#include EIDOS_WINDOWS_MAIN
#include <cassert>
#include <cstdio>
extern "C" size_t eidos_test_cleanup_count();
extern "C" size_t eidos_test_cancelled_count();
int main() {
  assert(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
  HWND parent = CreateWindowW(L"STATIC", L"Eidos failing Closing conformance",
                              WS_OVERLAPPEDWINDOW, 0, 0, 400, 200, nullptr,
                              nullptr, GetModuleHandleW(nullptr), nullptr);
  assert(parent);
  const size_t cleaned = eidos_test_cleanup_count(),
               cancelled = eidos_test_cancelled_count();
  for (int i = 0; i < 5; i++) {
    auto *host = eidos_windows_host_create(parent, nullptr, nullptr);
    assert(host);
    eidos_windows_host_dispose(host);
    assert(IsWindow(parent));
    assert(eidos_test_cleanup_count() == cleaned + i + 1);
    assert(std::string(eidos_windows_host_error()).find("panicked") !=
           std::string::npos);
  }
  const auto deadline = GetTickCount64() + 3000;
  while (eidos_test_cancelled_count() != cancelled + 5) {
    assert(GetTickCount64() < deadline);
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
      assert(message.message != WM_QUIT);
      DispatchMessageW(&message);
    }
    MsgWaitForMultipleObjectsEx(0, nullptr, 10, QS_ALLINPUT,
                                MWMO_INPUTAVAILABLE);
  }
  DestroyWindow(parent);
  CoUninitialize();
  puts("PASS: failing Rust Closing callback preserves external parent, "
       "releases scopes and cancels workers");
}
