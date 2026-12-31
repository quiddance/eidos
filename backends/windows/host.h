#pragma once
#include "native_extensions.h"
#include <winrt/Microsoft.UI.Xaml.h>

#if defined(EIDOS_HOST_STATIC)
#define EIDOS_HOST_API
#elif defined(EIDOS_HOST_EXPORTS)
#define EIDOS_HOST_API __declspec(dllexport)
#else
#define EIDOS_HOST_API __declspec(dllimport)
#endif
struct EidosWindowsHost;
using EidosPreferredSizeChanged = void (*)(void *, EidosUiSize);
using EidosIntent = void (*)(void *, EidosBytes);
// The caller owns the WinUI Application, dispatcher, and XAML parent. All calls
// run on its UI thread. Creation consumes app even on failure. A null app uses
// the linked factory. Optional owner is the top-level window for system
// dialogs.
extern "C" {
EIDOS_HOST_API EidosWindowsHost *
eidos_windows_host_create(HWND owner, EidosUi *app,
                          const EidosNativeRegistry *registry);
// Returns a retained IFrameworkElement interface. Prefer eidos_windows_root().
EIDOS_HOST_API void *eidos_windows_host_root(EidosWindowsHost *host);
EIDOS_HOST_API int eidos_windows_host_measure(EidosWindowsHost *, float width,
                                              EidosUiSize *out);
// Read the last layout without draining pending work or measuring again.
EIDOS_HOST_API int eidos_windows_host_horizontal_overflow(
    EidosWindowsHost *, EidosHorizontalOverflow *out);
EIDOS_HOST_API int eidos_windows_host_resize(EidosWindowsHost *, float width,
                                             float height);
EIDOS_HOST_API int eidos_windows_host_callbacks(EidosWindowsHost *,
                                                void *context,
                                                EidosPreferredSizeChanged,
                                                EidosIntent);
EIDOS_HOST_API int eidos_windows_host_snapshot(EidosWindowsHost *, EidosBytes);
EIDOS_HOST_API int eidos_windows_host_drain(EidosWindowsHost *);
EIDOS_HOST_API int eidos_windows_host_lifecycle(EidosWindowsHost *,
                                                uint32_t event);
EIDOS_HOST_API void eidos_windows_host_dispose(EidosWindowsHost *);
EIDOS_HOST_API const char *eidos_windows_host_error();
}
inline winrt::Microsoft::UI::Xaml::FrameworkElement
eidos_windows_root(EidosWindowsHost *host) {
  return {eidos_windows_host_root(host), winrt::take_ownership_from_abi};
}
