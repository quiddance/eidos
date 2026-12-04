#include "generated_app.h"
#include "host.h"
#include <cstdlib>
#include <initguid.h>
#include <oleacc.h>
#include <shobjidl.h>
#pragma comment(                                                               \
    linker,                                                                    \
    "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
static std::wstring wide(const char *s) {
  int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, nullptr, 0);
  if (!n)
    return {};
  std::wstring result(n, L'\0');
  MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, result.data(), n);
  result.pop_back();
  return result;
}
static std::string narrow(const std::wstring &s) {
  int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0,
                              nullptr, nullptr);
  std::string result(n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), result.data(), n,
                      nullptr, nullptr);
  return result;
}
static void check(EidosApp *app, int ok) {
  if (!ok) {
    MessageBoxW(nullptr, wide(eidos_last_error(app)).c_str(), L"Eidos error",
                MB_ICONERROR);
    std::abort();
  }
}
EidosHost::EidosHost(HWND window) : app(eidos_create()), root(window) {
  check(app, eidos_configure(app));
  buildUI(*this);
  refreshMetrics();
  flush();
}
EidosHost::~EidosHost() {
  eidos_destroy(app);
  if (font)
    DeleteObject(font);
}
EidosHost::Node &EidosHost::lookup(uint32_t id) {
  if (id >= nodes.size() || nodes[id].id != id)
    std::abort();
  return nodes[id];
}
void EidosHost::node(uint32_t id, int32_t parent, uint32_t kind,
                     const char *text, const char *binding, int32_t action,
                     const char *state, const char *argument) {
  DWORD style = WS_CHILD | WS_VISIBLE;
  const wchar_t *type = L"STATIC";
  if (kind == EIDOS_BUTTON) {
    type = L"BUTTON";
    style |= BS_PUSHBUTTON | WS_TABSTOP;
  }
  if (kind == EIDOS_TOGGLE) {
    type = L"BUTTON";
    style |= BS_AUTOCHECKBOX | WS_TABSTOP;
  }
  if (kind == EIDOS_INPUT) {
    type = L"EDIT";
    style |= WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP;
  }
  HWND view = CreateWindowExW(0, type, wide(text).c_str(), style, 0, 0, 0, 0,
                              root, (HMENU)(UINT_PTR)(id + 100),
                              GetModuleHandleW(nullptr), nullptr);
  if (!view)
    std::abort();
  if (kind == EIDOS_INPUT) {
    IAccPropServices *properties = nullptr;
    if (FAILED(CoCreateInstance(CLSID_AccPropServices, nullptr,
                                CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&properties))))
      std::abort();
    auto label = wide(*text ? text : binding);
    HRESULT result = properties->SetHwndPropStr(
        view, OBJID_CLIENT, CHILDID_SELF, PROPID_ACC_NAME, label.c_str());
    properties->Release();
    if (FAILED(result))
      std::abort();
  }
  SendMessageW(view, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT),
               TRUE);
  if (id != nodes.size())
    std::abort();
  nodes.push_back({id, kind, parent, action, view, binding, state, argument});
}
static EidosSize measure(void *context, uint32_t id, float width,
                         float height) {
  (void)width;
  (void)height;
  auto &n = ((EidosHost *)context)->lookup(id);
  HDC dc = GetDC(n.view);
  HFONT font = (HFONT)SendMessageW(n.view, WM_GETFONT, 0, 0);
  HGDIOBJ old = SelectObject(dc, font);
  int length = GetWindowTextLengthW(n.view);
  std::wstring text(length + 1, L'\0');
  GetWindowTextW(n.view, text.data(), length + 1);
  SIZE size;
  GetTextExtentPoint32W(dc, text.data(), length, &size);
  SelectObject(dc, old);
  ReleaseDC(n.view, dc);
  float padding = n.kind == EIDOS_TEXT ? 0 : 24;
  float scale = GetDpiForWindow(((EidosHost *)context)->root) / 96.f;
  return {(float)size.cx / scale + padding,
          (float)size.cy / scale + (n.kind == EIDOS_TEXT ? 0 : 12)};
}
void EidosHost::refreshMetrics() {
  NONCLIENTMETRICSW metrics = {};
  metrics.cbSize = sizeof(metrics);
  if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics),
                                  &metrics, 0, GetDpiForWindow(root)))
    std::abort();
  HFONT next = CreateFontIndirectW(&metrics.lfMessageFont);
  if (!next)
    std::abort();
  for (auto &n : nodes)
    SendMessageW(n.view, WM_SETFONT, (WPARAM)next, TRUE);
  if (font)
    DeleteObject(font);
  font = next;
  check(app, eidos_invalidate_measurements(app));
}
void EidosHost::layout() {
  RECT bounds;
  GetClientRect(root, &bounds);
  float scale = GetDpiForWindow(root) / 96.f;
  check(app, eidos_layout(app, (float)bounds.right / scale,
                          (float)bounds.bottom / scale, measure, this));
  for (auto &n : nodes) {
    EidosRect r;
    check(app, eidos_rect(app, n.id, &r));
    int32_t parent = n.parent;
    while (parent >= 0) {
      EidosRect p;
      check(app, eidos_rect(app, parent, &p));
      r.x += p.x;
      r.y += p.y;
      parent = lookup(parent).parent;
    }
    MoveWindow(n.view, (int)(r.x * scale), (int)(r.y * scale),
               (int)(r.width * scale), (int)(r.height * scale), TRUE);
  }
}
void EidosHost::flush() {
  applying = true;
  uint32_t id;
  while (eidos_poll_dirty(app, &id)) {
    auto &n = lookup(id);
    const char *text = eidos_text(app, id);
    if (n.kind == EIDOS_TOGGLE)
      SendMessageW(n.view, BM_SETCHECK,
                   std::string(text) == "true" ? BST_CHECKED : BST_UNCHECKED,
                   0);
    else if (n.kind >= EIDOS_TEXT) {
      auto next = wide(text);
      int length = GetWindowTextLengthW(n.view);
      std::wstring current(length + 1, L'\0');
      GetWindowTextW(n.view, current.data(), length + 1);
      current.resize(length);
      if (current != next)
        SetWindowTextW(n.view, next.c_str());
    }
  }
  applying = false;
  layout();
}
void EidosHost::changed(uint32_t id, int notification) {
  if (applying)
    return;
  auto &n = lookup(id);
  if (n.kind == EIDOS_INPUT && notification != EN_CHANGE)
    return;
  if (n.kind != EIDOS_INPUT && notification != BN_CLICKED)
    return;
  if (!n.binding.empty()) {
    std::string value;
    if (n.kind == EIDOS_TOGGLE)
      value = SendMessageW(n.view, BM_GETCHECK, 0, 0) == BST_CHECKED ? "true"
                                                                     : "false";
    else {
      int length = GetWindowTextLengthW(n.view);
      std::wstring text(length + 1, L'\0');
      GetWindowTextW(n.view, text.data(), length + 1);
      text.resize(length);
      value = narrow(text);
    }
    check(app, eidos_set(app, n.binding.c_str(), value.c_str()));
  } else if (n.action >= 0)
    check(app,
          eidos_action(app, n.action, n.state.c_str(), n.argument.c_str()));
  flush();
}
static LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wparam,
                                   LPARAM lparam) {
  auto *host = (EidosHost *)GetWindowLongPtrW(window, GWLP_USERDATA);
  if (message == WM_DPICHANGED && host) {
    host->refreshMetrics();
    auto *rect = (RECT *)lparam;
    SetWindowPos(window, nullptr, rect->left, rect->top,
                 rect->right - rect->left, rect->bottom - rect->top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    host->layout();
    return 0;
  }
  if (message == WM_SETTINGCHANGE && host) {
    host->refreshMetrics();
    host->layout();
  }
  if (message == WM_SIZE && host) {
    host->layout();
    return 0;
  }
  if (message == WM_COMMAND && host && LOWORD(wparam) >= 100) {
    host->changed(LOWORD(wparam) - 100, HIWORD(wparam));
    return 0;
  }
  if (message == WM_DESTROY) {
    SetWindowLongPtrW(window, GWLP_USERDATA, 0);
    delete host;
    PostQuitMessage(0);
    return 0;
  }
  return DefWindowProcW(window, message, wparam, lparam);
}
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
  if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
    return 1;
  if (FAILED(SetCurrentProcessExplicitAppUserModelID(wide(EIDOS_APP_IDENTIFIER).c_str()))) return 1;
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  WNDCLASSW cls = {};
  cls.lpfnWndProc = windowProc;
  cls.hInstance = instance;
  cls.lpszClassName = L"EidosApp";
  cls.hCursor = LoadCursor(nullptr, IDC_ARROW);
  cls.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
  RegisterClassW(&cls);
  UINT dpi = GetDpiForSystem();
  RECT size = {0, 0, MulDiv(EIDOS_WIDTH, dpi, 96),
               MulDiv(EIDOS_HEIGHT, dpi, 96)};
  AdjustWindowRectExForDpi(&size, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
  HWND window = CreateWindowW(cls.lpszClassName, wide(EIDOS_TITLE).c_str(),
                              WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                              size.right - size.left, size.bottom - size.top,
                              nullptr, nullptr, instance, nullptr);
  if (!window)
    return 1;
  auto *host = new EidosHost(window);
  SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)host);
  ShowWindow(window, show);
  MSG message;
  while (GetMessageW(&message, nullptr, 0, 0) > 0) {
    if (!IsDialogMessageW(window, &message)) {
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
  }
  CoUninitialize();
  return (int)message.wParam;
}
