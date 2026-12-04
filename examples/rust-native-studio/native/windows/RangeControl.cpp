#include "native_extensions.h"
#include <commctrl.h>
#include <cmath>
#include <climits>
#include <cstring>
#include <stdexcept>
#pragma comment(lib, "comctl32.lib")
struct RangeControl {
  HWND view;
  EidosNativeCallbacks callbacks;
  double minimum = 0, maximum = 100, value = 0;
  bool updating = false;
};
static bool updateRange(void *state, EidosBytes bytes) {
  if (bytes.len != 24 || !bytes.data)
    return false;
  double values[3];
  std::memcpy(values, bytes.data, sizeof(values));
  if (!std::isfinite(values[0]) || !std::isfinite(values[1]) ||
      !std::isfinite(values[2]) || values[0] >= values[1] ||
      values[2] < values[0] || values[2] > values[1] || values[0] < INT_MIN ||
      values[1] > INT_MAX)
    return false;
  auto &range = *static_cast<RangeControl *>(state);
  range.minimum = values[0];
  range.maximum = values[1];
  range.value = values[2];
  range.updating = true;
  SendMessageW(range.view, TBM_SETRANGEMIN, FALSE,
               (LPARAM)std::ceil(range.minimum));
  SendMessageW(range.view, TBM_SETRANGEMAX, FALSE,
               (LPARAM)std::floor(range.maximum));
  SendMessageW(range.view, TBM_SETPOS, TRUE, (LPARAM)std::lround(range.value));
  range.updating = false;
  return true;
}
static LRESULT CALLBACK rangeProc(HWND view, UINT message, WPARAM wparam,
                                  LPARAM lparam, UINT_PTR, DWORD_PTR data) {
  auto &range = *reinterpret_cast<RangeControl *>(data);
  LRESULT result = DefSubclassProc(view, message, wparam, lparam);
  if (!range.updating && (message == WM_KEYUP || message == WM_LBUTTONUP ||
                          (message == WM_MOUSEMOVE && GetCapture() == view))) {
    double value = (LONG)SendMessageW(view, TBM_GETPOS, 0, 0);
    if (value != range.value) {
      range.value = value;
      range.callbacks.emit(
          range.callbacks.context,
          {reinterpret_cast<const uint8_t *>(&value), sizeof(value)});
    }
  }
  return result;
}
static EidosUiSize measureRange(void *, float, float) { return {200, 32}; }
static void disposeRange(void *state) {
  auto *range = static_cast<RangeControl *>(state);
  RemoveWindowSubclass(range->view, rangeProc, 1);
  delete range;
}
static bool createRange(void *, HWND parent, EidosBytes, EidosBytes properties,
                        EidosNativeCallbacks callbacks, EidosNativeView *out) {
  INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_BAR_CLASSES};
  if (!InitCommonControlsEx(&controls))
    return false;
  HWND view = CreateWindowExW(
      0, TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ, 0,
      0, 0, 0, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
  if (!view)
    return false;
  auto *range = new RangeControl{view, callbacks};
  if (!updateRange(range, properties) ||
      !SetWindowSubclass(view, rangeProc, 1, (DWORD_PTR)range)) {
    delete range;
    DestroyWindow(view);
    return false;
  }
  *out = {view, range, updateRange, measureRange, disposeRange};
  return true;
}
void register_range_control(EidosNativeRegistry *registry) {
  if (!registry->add("dev.eidos.example.range", 1, createRange))
    throw std::runtime_error("duplicate range registration");
}
