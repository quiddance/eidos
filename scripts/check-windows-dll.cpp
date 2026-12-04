#include <windows.h>
#include <cassert>
#include <cstdio>
int wmain(int argc, wchar_t **argv) {
  assert(argc == 2);
  assert(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
  HMODULE library = LoadLibraryW(argv[1]);
  assert(library);
  auto create = (void *(*)(HWND, void *, const void *))GetProcAddress(
      library, "eidos_windows_host_create");
  auto root =
      (HWND (*)(void *))GetProcAddress(library, "eidos_windows_host_root");
  auto resize = (int (*)(void *, int, int))GetProcAddress(
      library, "eidos_windows_host_resize");
  auto lifecycle = (int (*)(void *, unsigned))GetProcAddress(
      library, "eidos_windows_host_lifecycle");
  auto dispose =
      (void (*)(void *))GetProcAddress(library, "eidos_windows_host_dispose");
  assert(create && root && resize && lifecycle && dispose);
  HWND parent = CreateWindowW(L"STATIC", L"Eidos external DLL conformance",
                              WS_OVERLAPPEDWINDOW, 0, 0, 800, 600, nullptr,
                              nullptr, GetModuleHandleW(nullptr), nullptr);
  assert(parent);
  void *one = create(parent, nullptr, nullptr),
       *two = create(parent, nullptr, nullptr);
  assert(one && two && GetParent(root(one)) == parent &&
         GetParent(root(two)) == parent);
  SetWindowPos(root(one), nullptr, 15, 20, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
  assert(resize(one, 300, 400));
  assert(lifecycle(one, 0));
  RECT bounds{};
  GetWindowRect(root(one), &bounds);
  MapWindowPoints(nullptr, parent, reinterpret_cast<POINT *>(&bounds), 2);
  assert(bounds.left == 15 && bounds.top == 20);
  dispose(one);
  assert(IsWindow(parent) && IsWindow(root(two)));
  dispose(two);
  assert(IsWindow(parent));
  MSG message;
  while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
    assert(message.message != WM_QUIT);
    DispatchMessageW(&message);
  }
  DestroyWindow(parent);
  FreeLibrary(library);
  CoUninitialize();
  puts("PASS: external DLL creates two independent embedded hosts and "
       "preserves owner placement/lifetime");
}
