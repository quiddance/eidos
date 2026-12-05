#define EIDOS_HOST_EXPORTS
#include "host.h"
#include "ApplicationNative.h"
#include <stdexcept>
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <unordered_set>
#include <initguid.h>
#include <oleacc.h>
#include "controls.h"
#include "editor.h"
#include "pickers.h"
#include "divider.h"
#include "images.h"
#include "environment.h"
#include "focus.h"
#include "shortcuts.h"
#include "interactions.h"
#include "transfers.h"
#include <shobjidl.h>
#include <windowsx.h>
#pragma comment(                                                               \
    linker,                                                                    \
    "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
static std::wstring wide(EidosBytes bytes) {
  if (!bytes.len)
    return {};
  int n =
      MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                          (const char *)bytes.data, (int)bytes.len, nullptr, 0);
  if (!n)
    std::abort();
  std::wstring result(n, L'\0');
  MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)bytes.data,
                      (int)bytes.len, result.data(), n);
  return result;
}
static std::wstring readText(HWND view) {
  int n = GetWindowTextLengthW(view);
  std::wstring text(n + 1, L'\0');
  GetWindowTextW(view, text.data(), n + 1);
  text.resize(n);
  return text;
}
static std::string narrow(const std::wstring &text) {
  int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(),
                              nullptr, 0, nullptr, nullptr);
  std::string result(n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), result.data(),
                      n, nullptr, nullptr);
  return result;
}
static thread_local std::string embeddingError;
static void check(EidosUi *app, int ok) {
  if (!ok) {
    auto error = eidos_ui_last_error(app);
    throw std::runtime_error(
        std::string(reinterpret_cast<const char *>(error.data), error.len));
  }
}
static void recordError(const char *error) { embeddingError = error; }

static bool serviceOwnerReady(HWND window, UINT_PTR generation) {
  auto *host = reinterpret_cast<EidosHost *>(GetWindowLongPtrW(window, GWLP_USERDATA));
  return host && host->wakeToken.generation == generation && !host->stopped &&
         !host->applying && !host->settling && !host->pumping;
}
static bool imageOwnerReady(HWND window, UINT_PTR generation) {
  auto *host = reinterpret_cast<EidosHost *>(GetWindowLongPtrW(window, GWLP_USERDATA));
  return host && host->wakeToken.generation == generation && !host->stopped &&
         !host->applying && !host->settling;
}
#include "system_services.h"
#include "menus.h"
static void captureWindowCommand(EidosHost *, const EidosCommand &);
static void wakeWindowCommands();

static COLORREF blend(uint32_t rgba, COLORREF base) {
  unsigned alpha = rgba & 255;
  return RGB(
      (((rgba >> 24) & 255) * alpha + GetRValue(base) * (255 - alpha)) / 255,
      (((rgba >> 16) & 255) * alpha + GetGValue(base) * (255 - alpha)) / 255,
      (((rgba >> 8) & 255) * alpha + GetBValue(base) * (255 - alpha)) / 255);
}
COLORREF EidosHost::backgroundColor(const Node &node) const {
  COLORREF base = node.parent < 0
                      ? GetSysColor(COLOR_WINDOW)
                      : backgroundColor(nodes.at((uint32_t)node.parent));
  if (node.appearance.mask & 1)
    return blend(node.appearance.background_rgba, base);
  return node.kind == EIDOS_UI_BUTTON  ? GetSysColor(COLOR_BTNFACE)
         : node.kind == EIDOS_UI_INPUT ? GetSysColor(COLOR_WINDOW)
                                       : base;
}
void EidosHost::release(Node &node) {
  node.fontOwner.reset();
  if (node.background)
    DeleteObject(node.background);
  node.customFont = nullptr;
  node.background = nullptr;
}
void EidosHost::clip(Node &node) {
  if (node.appearance.mask & (1u << 5)) {
    RECT bounds;
    GetWindowRect(node.view, &bounds);
    int diameter = (int)std::lround(node.appearance.corner_radius *
                                    GetDpiForWindow(root) / 96.f * 2.f);
    HRGN region =
        CreateRoundRectRgn(0, 0, bounds.right - bounds.left + 1,
                           bounds.bottom - bounds.top + 1, diameter, diameter);
    if (!SetWindowRgn(node.view, region, TRUE))
      DeleteObject(region);
  } else
    SetWindowRgn(node.view, nullptr, TRUE);
}
void EidosHost::appearance(Node &node, EidosAppearance value) {
  auto before = node.appearance;
  node.appearance = value;
  auto previous = std::move(node.fontOwner);
  node.customFont = nullptr;
  if (value.mask & (1u << 3)) {
    LOGFONTW description{};
    if (!GetObjectW(font, sizeof(description), &description))
      std::abort();
    description.lfHeight =
        -(int)std::lround(value.font_size * GetDpiForWindow(root) / 96.f);
    if (!recentFont || recentFontHeight != description.lfHeight) {
      HFONT created = CreateFontIndirectW(&description);
      if (!created)
        std::abort();
      recentFont = std::shared_ptr<void>(
          created, [](void *handle) { DeleteObject((HFONT)handle); });
      recentFontHeight = description.lfHeight;
    }
    node.fontOwner = recentFont;
    node.customFont = (HFONT)node.fontOwner.get();
  }
  // shortcut: RichEdit automatic foreground stays native; add an override only when it preserves explicit runs and undo.
  if (node.native.update == eidos_editor::update)
    eidos_editor::appearance(*static_cast<eidos_editor::Editor *>(node.native.state),
                            node.customFont ? node.customFont : font, backgroundColor(node));
  else
    SendMessageW(node.view, WM_SETFONT,
                 (WPARAM)(node.customFont ? node.customFont : font), TRUE);
  bool backgroundChanged = (before.mask & 1) != (value.mask & 1) ||
                           before.background_rgba != value.background_rgba;
  if (backgroundChanged && node.background) {
    DeleteObject(node.background);
    node.background = nullptr;
  }
  bool enabled = !(value.mask & (1u << 7)) || value.enabled;
  if (enabled != (!(before.mask & (1u << 7)) || before.enabled)) {
    EnableWindow(node.view, enabled);
    builtinStateDirty = true;
  }
  LONG_PTR extended = GetWindowLongPtrW(node.view, GWL_EXSTYLE);
  if ((value.mask & (1u << 6)) && value.opacity < 1.f) {
    SetWindowLongPtrW(node.view, GWL_EXSTYLE, extended | WS_EX_LAYERED);
    if (!SetLayeredWindowAttributes(
            node.view, 0, (BYTE)std::lround(value.opacity * 255.f), LWA_ALPHA))
      std::abort();
  } else if (extended & WS_EX_LAYERED) {
    SetWindowLongPtrW(node.view, GWL_EXSTYLE, extended & ~WS_EX_LAYERED);
  }
  if (node.kind == EIDOS_UI_INPUT) {
    LONG_PTR style = GetWindowLongPtrW(node.view, GWL_STYLE);
    bool customBorder = value.mask & ((1u << 2) | (1u << 4) | (1u << 5));
    LONG_PTR next = customBorder ? style & ~WS_BORDER : style | WS_BORDER;
    if (next != style) {
      SetWindowLongPtrW(node.view, GWL_STYLE, next);
      SetWindowPos(node.view, nullptr, 0, 0, 0, 0,
                   SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                       SWP_FRAMECHANGED);
    }
  }
  if ((before.mask | value.mask) & (1u << 5))
    clip(node);
  // Descendants without a background inherit the updated native parent color.
  for (auto &entry : nodes)
    if (backgroundChanged && entry.second.parent == (int32_t)node.id) {
      if (entry.second.background) {
        DeleteObject(entry.second.background);
        entry.second.background = nullptr;
      }
      InvalidateRect(entry.second.view, nullptr, TRUE);
    }
  if (backgroundChanged) for (auto &entry : nodes) {
    auto &child = entry.second;
    if (child.native.update != eidos_editor::update || child.id == node.id) continue;
    for (int32_t ancestor = child.parent; ancestor >= 0; ancestor = lookup((uint32_t)ancestor).parent) {
      if ((uint32_t)ancestor != node.id) continue;
      eidos_editor::appearance(*static_cast<eidos_editor::Editor *>(child.native.state),
                              child.customFont ? child.customFont : font, backgroundColor(child));
      break;
    }
  }
  RedrawWindow(node.view, nullptr, nullptr,
               RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}
HBRUSH EidosHost::color(HWND view, HDC dc) {
  UINT_PTR token = (UINT_PTR)GetPropW(view, L"EidosNode");
  if (!token) return nullptr;
  auto &node = lookup((uint32_t)(token - 1));
  COLORREF background = backgroundColor(node);
  LOGBRUSH existing{};
  if (node.background &&
      GetObjectW(node.background, sizeof(existing), &existing) &&
      existing.lbColor != background) {
    DeleteObject(node.background);
    node.background = nullptr;
  }
  if (!node.background)
    node.background = CreateSolidBrush(background);
  SetBkColor(dc, background);
  SetTextColor(dc, !IsWindowEnabled(view) ? GetSysColor(COLOR_GRAYTEXT)
                   : (node.appearance.mask & 2)
                       ? blend(node.appearance.foreground_rgba, background)
                       : GetSysColor(COLOR_WINDOWTEXT));
  return node.background;
}
void EidosHost::paint(Node &node, HDC dc, bool surface) {
  RECT bounds;
  GetClientRect(node.view, &bounds);
  auto value = node.appearance;
  float scale = GetDpiForWindow(root) / 96.f;
  COLORREF background = backgroundColor(node);
  if (surface) {
    HBRUSH brush = CreateSolidBrush(background);
    FillRect(dc, &bounds, brush);
    DeleteObject(brush);
  }
  bool button = node.kind == EIDOS_UI_BUTTON,
       toggle = node.kind == EIDOS_UI_TOGGLE;
  if (surface && (button || toggle)) {
    RECT content = bounds;
    UINT state = (UINT)SendMessageW(node.view, BM_GETSTATE, 0, 0);
    if (button &&
        !(value.mask & ((1u << 0) | (1u << 2) | (1u << 4) | (1u << 5)))) {
      DrawFrameControl(dc, &bounds, DFC_BUTTON,
                       DFCS_BUTTONPUSH |
                           ((state & BST_PUSHED) ? DFCS_PUSHED : 0) |
                           (!IsWindowEnabled(node.view) ? DFCS_INACTIVE : 0));
    }
    if (toggle) {
      RECT box = {bounds.left + 2,
                  bounds.top + (bounds.bottom - (int)(16 * scale)) / 2,
                  bounds.left + (int)(18 * scale),
                  bounds.top + (bounds.bottom + (int)(16 * scale)) / 2};
      DrawFrameControl(
          dc, &box, DFC_BUTTON,
          DFCS_BUTTONCHECK |
              (SendMessageW(node.view, BM_GETCHECK, 0, 0) == BST_CHECKED
                   ? DFCS_CHECKED
                   : 0) |
              (!IsWindowEnabled(node.view) ? DFCS_INACTIVE : 0));
      content.left += (LONG)(24 * scale);
    }
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, !IsWindowEnabled(node.view) ? GetSysColor(COLOR_GRAYTEXT)
                     : (value.mask & 2)
                         ? blend(value.foreground_rgba, background)
                         : GetSysColor(COLOR_BTNTEXT));
    HGDIOBJ old = SelectObject(dc, node.customFont ? node.customFont : font);
    auto label = readText(node.view);
    if (button && (state & BST_PUSHED))
      OffsetRect(&content, 1, 1);
    DrawTextW(dc, label.c_str(), (int)label.size(), &content,
              DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX |
                  (toggle ? DT_LEFT : DT_CENTER));
    SelectObject(dc, old);
    if (GetFocus() == node.view) {
      InflateRect(&content, -4, -4);
      DrawFocusRect(dc, &content);
    }
  }
  int border = value.mask & (1u << 4)
                   ? (int)std::lround(value.border_width * scale)
                   : (value.mask & (1u << 2) ? 1 : 0);
  if (border > 0 && bounds.right > 0 && bounds.bottom > 0) {
    COLORREF ink = value.mask & (1u << 2) ? blend(value.border_rgba, background)
                                          : GetSysColor(COLOR_WINDOWFRAME);
    HPEN pen = CreatePen(PS_SOLID, border, ink);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    int radius = value.mask & (1u << 5)
                     ? (int)std::lround(value.corner_radius * scale * 2)
                     : 0;
    int inset = (border + 1) / 2;
    RoundRect(dc, inset, inset, bounds.right - inset, bounds.bottom - inset,
              radius, radius);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
  }
}
static LRESULT CALLBACK controlProc(HWND window, UINT message, WPARAM wparam,
                                    LPARAM lparam) {
  auto *pointer = (EidosHost::Node *)GetWindowLongPtrW(window, GWLP_USERDATA);
  if (!pointer)
    return DefWindowProcW(window, message, wparam, lparam);
  auto &node = *pointer;
  if (message == WM_SETTEXT || message == WM_SETFONT)
    node.measurementValid = false;
  WNDPROC original = node.original;
  if ((message == WM_PAINT || message == WM_PRINTCLIENT) &&
      (node.kind == EIDOS_UI_BUTTON || node.kind == EIDOS_UI_TOGGLE) &&
      (node.appearance.mask &
       ((1u << 0) | (1u << 1) | (1u << 2) | (1u << 4) | (1u << 5)))) {
    auto *host = (EidosHost *)GetPropW(window, L"EidosHost");
    if (message == WM_PRINTCLIENT) {
      host->paint(node, (HDC)wparam, true);
      return 0;
    }
    PAINTSTRUCT paint;
    HDC dc = BeginPaint(window, &paint);
    host->paint(node, dc, true);
    EndPaint(window, &paint);
    return 0;
  }
  LRESULT result = CallWindowProcW(original, window, message, wparam, lparam);
  if ((message == WM_PAINT || message == WM_PRINTCLIENT) &&
      (node.appearance.mask & ((1u << 2) | (1u << 4)))) {
    auto *host = (EidosHost *)GetPropW(window, L"EidosHost");
    HDC dc = message == WM_PRINTCLIENT ? (HDC)wparam : GetDC(window);
    host->paint(node, dc, false);
    if (message == WM_PAINT)
      ReleaseDC(window, dc);
  }
  return result;
}
static LRESULT CALLBACK containerProcImpl(HWND window, UINT message,
                                          WPARAM wparam, LPARAM lparam) {
  auto *host = (EidosHost *)GetWindowLongPtrW(window, GWLP_USERDATA);
  if (host && host->stopped)
    return DefWindowProcW(window, message, wparam, lparam);
  if (host && (message == WM_CTLCOLORSTATIC || message == WM_CTLCOLOREDIT ||
               message == WM_CTLCOLORBTN || message == WM_CTLCOLORLISTBOX)) {
    HBRUSH brush = host->color((HWND)lparam, (HDC)wparam);
    if (brush)
      return (LRESULT)brush;
  }
  if (host && (message == WM_PAINT || message == WM_PRINTCLIENT)) {
    UINT_PTR token = (UINT_PTR)GetPropW(window, L"EidosNode");
    if (token) {
      PAINTSTRUCT paint;
      HDC dc =
          message == WM_PRINTCLIENT ? (HDC)wparam : BeginPaint(window, &paint);
      auto &node = host->lookup((uint32_t)(token - 1));
      if (node.kind == EIDOS_UI_CANVAS) {
        host->paint(node, dc, true);
        RECT bounds;
        GetClientRect(window, &bounds);
        Gdiplus::Graphics graphics(dc);
        node.drawing.paint(graphics, (float)bounds.right, (float)bounds.bottom);
      } else
        host->paint(node, dc, true);
      if (message == WM_PAINT)
        EndPaint(window, &paint);
      return 0;
    }
  }
  if (host && (message == WM_KEYDOWN || message == WM_GETDLGCODE)) {
    UINT_PTR token = (UINT_PTR)GetPropW(window, L"EidosNode");
    if (token &&
        host->lookup((uint32_t)(token - 1)).kind == EIDOS_UI_VIRTUAL_LIST) {
      if (message == WM_GETDLGCODE)
        return DLGC_WANTARROWS;
      int code = -1;
      switch (wparam) {
      case VK_UP:
        code = SB_LINEUP;
        break;
      case VK_DOWN:
        code = SB_LINEDOWN;
        break;
      case VK_PRIOR:
        code = SB_PAGEUP;
        break;
      case VK_NEXT:
        code = SB_PAGEDOWN;
        break;
      case VK_HOME:
        code = SB_TOP;
        break;
      case VK_END:
        code = SB_BOTTOM;
        break;
      }
      if (code >= 0) {
        host->scroll((uint32_t)(token - 1), code, 0);
        return 0;
      }
    }
  }
  if (host && (message == WM_POINTERDOWN || message == WM_POINTERUPDATE ||
      message == WM_POINTERUP || message == WM_POINTERCAPTURECHANGED ||
      message == WM_MOUSEWHEEL || message == WM_MOUSEHWHEEL)) {
    UINT_PTR token=(UINT_PTR)GetPropW(window,L"EidosNode");
    if (token && host->lookup((uint32_t)(token-1)).kind==EIDOS_UI_CANVAS) {
      if (!host->interactions) host->interactions=std::make_shared<eidos_interactions::Coordinator>(host);
      auto interactions=host->interactions;
      if (interactions->input((uint32_t)(token-1),message,wparam,lparam)) return 0;
    }
  }
  if (host && (message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN ||
               message == WM_MBUTTONDOWN || message == WM_LBUTTONUP ||
               message == WM_RBUTTONUP || message == WM_MBUTTONUP ||
               message == WM_MOUSEMOVE || message == WM_MOUSELEAVE ||
               message == WM_CAPTURECHANGED)) {
    UINT_PTR token = (UINT_PTR)GetPropW(window, L"EidosNode");
    if (token && host->lookup((uint32_t)(token - 1)).kind == EIDOS_UI_CANVAS) {
      host->pointer(host->lookup((uint32_t)(token - 1)), message, wparam,
                    lparam);
      return 0;
    }
  }
  if (host && message == WM_NOTIFY && lparam) {
    auto *header = reinterpret_cast<NMHDR *>(lparam);
    if (eidos_editor::notification(header->hwndFrom, header->code) ||
        eidos_pickers::notify(header->hwndFrom, header->code, header)) return 0;
  }
  if (host && message == WM_COMMAND && lparam &&
      (eidos_editor::notification((HWND)lparam, HIWORD(wparam)) ||
       eidos_pickers::notify((HWND)lparam, HIWORD(wparam)))) return 0;
  if (host && (message == WM_HSCROLL || message == WM_COMMAND) && lparam &&
      eidos_controls::notification((HWND)lparam, message, HIWORD(wparam))) return 0;
  if (host && message == WM_COMMAND && lparam) {
    host->changed((HWND)lparam, HIWORD(wparam));
    return 0;
  }
  if (host && (message == WM_VSCROLL || message == WM_MOUSEWHEEL)) {
    uint32_t id = (uint32_t)((UINT_PTR)GetPropW(window, L"EidosNode") - 1);
    auto &node = host->lookup(id);
    if (node.kind != EIDOS_UI_SCROLL && node.kind != EIDOS_UI_VIRTUAL_LIST)
      return DefWindowProcW(window, message, wparam, lparam);
    if (message == WM_MOUSEWHEEL) {
      double delta = -GET_WHEEL_DELTA_WPARAM(wparam) / 120.0 * 48;
      if (node.kind == EIDOS_UI_VIRTUAL_LIST) {
        RECT client;
        GetClientRect(window, &client);
        double page = client.bottom / (GetDpiForWindow(host->root) / 96.);
        node.requestedOffset =
            std::clamp((node.viewportPending ? node.requestedOffset
                                             : node.virtualInfo.offset) +
                           delta,
                       0., std::max(0., node.virtualInfo.extent - page));
        node.viewportPending = true;
        host->schedule();
      } else {
        node.wheelRemainder += delta;
        int whole = (int)node.wheelRemainder;
        node.wheelRemainder -= whole;
        if (whole)
          host->scroll(id, SB_LINEDOWN, whole);
      }
    } else {
      SCROLLINFO info = {sizeof(info), SIF_TRACKPOS};
      GetScrollInfo(window, SB_VERT, &info);
      host->scroll(id, LOWORD(wparam), info.nTrackPos);
    }
    return 0;
  }
  return DefWindowProcW(window, message, wparam, lparam);
}
static LRESULT CALLBACK containerProc(HWND window, UINT message, WPARAM wparam,
                                      LPARAM lparam) {
  try {
    return containerProcImpl(window, message, wparam, lparam);
  } catch (const std::exception &error) {
    recordError(error.what());
  } catch (...) {
    recordError("native container callback failed");
  }
  auto *host = (EidosHost *)GetWindowLongPtrW(window, GWLP_USERDATA);
  if (host)
    host->shutdown();
  return 0;
}
static std::atomic<UINT_PTR> nextWakeGeneration{1};
static void wakeHost(void *context) {
  auto *token = static_cast<EidosHost::WakeToken *>(context);
  PostMessageW(token->window, WM_APP + 2, token->generation, 0);
}
EidosHost::EidosHost(HWND window, EidosUi *application,
                     const EidosNativeRegistry *extensions, bool isEmbedded)
    : app(application), root(window), embedded(isEmbedded) {
  wakeToken = {window, nextWakeGeneration.fetch_add(1)};
  try {
    if (!SetPropW(root,L"EidosHostGeneration",reinterpret_cast<HANDLE>(wakeToken.generation)))
      throw std::runtime_error("Cannot register native host generation");
    if (extensions)
      registry = *extensions;
    else
      eidos_register_application_extensions(&registry);
    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&graphicsToken, &input, nullptr) != Gdiplus::Ok)
      throw std::runtime_error("GDI+ startup failed");
    services = std::make_shared<EidosServices>(app, root, wakeToken.generation, serviceOwnerReady);
    images = std::make_shared<eidos_images::Pool>(root, wakeToken.generation, imageOwnerReady);
    environment = std::make_unique<eidos_environment::Observation>(root, wakeToken.generation);
    refreshMetrics();
    check(app, eidos_ui_set_waker(app, wakeHost, &wakeToken));
    const uint8_t capabilities[8] = {1,0,0,0,uint8_t(embedded ? 1 : 7),0,0,0};
    check(app, eidos_ui_host_capabilities(app,{capabilities,sizeof capabilities}));
    flush();

  } catch (...) {
    // Preserve the construction failure before destroy retires the child token.
    const uint64_t token = eidos_ui_window_token(app);
    if (token) eidos_window_event(token, 5);
    shutdown();
    for (auto &entry : nodes) {
      if (IsWindow(entry.second.view))
        DestroyWindow(entry.second.view);
      release(entry.second);
    }
    if (font)
      DeleteObject(font);
    nodes.clear();
    if (graphicsToken)
      Gdiplus::GdiplusShutdown(graphicsToken);
    throw;
  }
}
void EidosHost::disposeExtension(Node &node) {
  if (node.extensionToken)
    node.extensionToken->live = false;
  if (node.native.dispose) {
    auto dispose = node.native.dispose;
    node.native.dispose = nullptr;
    dispose(node.native.state);
  }
}
void EidosHost::shutdown() noexcept {
  if (stopped)
    return;
  stopped = true;
  if (reinterpret_cast<UINT_PTR>(GetPropW(root,L"EidosHostGeneration")) == wakeToken.generation)
    RemovePropW(root,L"EidosHostGeneration");
  if (menus) menus->close();
  menus.reset();
  if (services) services->close();
  if (transfers) transfers->close();
  transfers.reset();
  if (interactions) interactions->close();
  interactions.reset();
  if (shortcuts) shortcuts->close();
  shortcuts.reset();
  if (focus) focus->close();
  focus.reset();
  if (environment) environment->close();
  if (images) images->close();
  if (!eidos_ui_lifecycle(app, EIDOS_CLOSING)) {
    auto error = eidos_ui_last_error(app);
    embeddingError.assign(reinterpret_cast<const char *>(error.data),
                          error.len);
  }
  eidos_ui_clear_waker(app);
  extensionEvents.clear();
  for (auto &entry : nodes) {
    try {
      disposeExtension(entry.second);
    } catch (...) {
      recordError("native extension disposal threw");
    }
  }
  eidos_ui_destroy(app);
  app = nullptr;
}
EidosHost::~EidosHost() {
  shutdown();
  for (auto &entry : nodes)
    release(entry.second);
  if (font)
    DeleteObject(font);
  nodes.clear();
  Gdiplus::GdiplusShutdown(graphicsToken);
}
void EidosHost::emitExtension(void *context, EidosBytes bytes) {
  auto *token = static_cast<ExtensionToken *>(context);
  if (!token->live || token->host->stopped)
    return;
  if (bytes.len && !bytes.data)
    throw std::runtime_error("null extension event");
  ExtensionEvent event{token->id, false, {}};
  if (bytes.len)
    event.bytes.assign(bytes.data, bytes.data + bytes.len);
  token->host->extensionEvents.push_back(std::move(event));
  token->host->schedule();
}
void EidosHost::invalidateExtension(void *context) {
  auto *token = static_cast<ExtensionToken *>(context);
  if (!token->live || token->host->stopped)
    return;
  token->host->extensionEvents.push_back({token->id, true, {}});
  token->host->schedule();
}
EidosHost::Node &EidosHost::lookup(uint32_t id) {
  auto found = nodes.find(id);
  if (found == nodes.end())
    std::abort();
  return found->second;
}
void EidosHost::create(const EidosCommand &c) {
  DWORD style = WS_CHILD | WS_VISIBLE;
  if (c.kind == EIDOS_UI_VIRTUAL_LIST)
    style |= WS_TABSTOP;
  if (c.kind < 2 || c.kind == EIDOS_UI_STACK ||
      (c.kind == EIDOS_UI_SCROLL || c.kind == EIDOS_UI_VIRTUAL_LIST))
    style |= WS_CLIPCHILDREN;
  const wchar_t *type = L"EidosContainer";
  if (c.kind == EIDOS_UI_TEXT)
    type = L"STATIC";
  if (c.kind == EIDOS_UI_BUTTON || c.kind == EIDOS_UI_TOGGLE) {
    type = L"BUTTON";
    style |= WS_TABSTOP |
             (c.kind == EIDOS_UI_BUTTON ? BS_PUSHBUTTON : BS_AUTOCHECKBOX);
  }
  if (c.kind == EIDOS_UI_INPUT) {
    type = L"EDIT";
    style |= WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP;
  }
  if ((c.kind == EIDOS_UI_SCROLL || c.kind == EIDOS_UI_VIRTUAL_LIST))
    style |= WS_VSCROLL | WS_CLIPCHILDREN;
  HWND parent = c.parent < 0 ? root : lookup(c.parent).view;
  HWND view = nullptr;
  EidosNativeView native{};
  std::unique_ptr<ExtensionToken> token;
  if (c.kind == EIDOS_UI_EXTENSION) {
    const auto &extension = c.native_extension;
    std::string name(reinterpret_cast<const char *>(extension.name.data),
                     extension.name.len);
    auto factory = registry.factories.find({name, extension.version});
    EidosNativeRegistry::Factory resolved = factory != registry.factories.end()
        ? factory->second : EidosNativeRegistry::Factory{eidos_controls::factory(name, extension.version), nullptr};
    if (!resolved.create && extension.version == 1) {
      if (name == "dev.eidos.editor") resolved = {eidos_editor::create, nullptr};
      else if (name == "dev.eidos.date-picker") resolved = {eidos_pickers::date, nullptr};
      else if (name == "dev.eidos.time-picker") resolved = {eidos_pickers::time, nullptr};
      else if (name == "dev.eidos.color-picker") resolved = {eidos_pickers::color, nullptr};
      else if (name == "dev.eidos.split-divider") resolved = {eidos_divider::create, nullptr};
    }
    if (!resolved.create && name == "dev.eidos.image" && extension.version == 1)
      resolved = {eidos_images::create, images.get()};
    if (!resolved.create)
      throw std::runtime_error("unsupported native extension: " + name +
                               " version " + std::to_string(extension.version));
    token = std::make_unique<ExtensionToken>(ExtensionToken{this, c.id});
    if (!resolved.create(
            resolved.context, parent, c.label, extension.properties,
            {token.get(), emitExtension, invalidateExtension}, &native) ||
        !native.view || !native.update || !native.measure || !native.dispose) {
      token->live = false;
      if (native.dispose)
        native.dispose(native.state);
      if (native.view)
        DestroyWindow(native.view);
      throw std::runtime_error("native extension factory failed: " + name);
    }
    view = native.view;
    SetWindowLongPtrW(view, GWLP_ID, (LONG_PTR)(c.id + 100));
  } else {
    view = CreateWindowExW(c.kind < 2 || c.kind == EIDOS_UI_STACK || (c.kind == EIDOS_UI_SCROLL ||
                                          c.kind == EIDOS_UI_VIRTUAL_LIST)
                               ? WS_EX_CONTROLPARENT
                               : 0,
                           type, wide(c.text).c_str(), style, 0, 0, 0, 0,
                           parent, (HMENU)(UINT_PTR)(c.id + 100),
                           GetModuleHandleW(nullptr), nullptr);
  }
  if (!view)
    std::abort();
  if (c.parent >= 0 && lookup(c.parent).kind == EIDOS_UI_STACK)
    SetWindowPos(view, HWND_TOP, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
  SetPropW(view, L"EidosNode", (HANDLE)(UINT_PTR)(c.id + 1));
  if (shortcuts) shortcuts->trackTree(view);
  eidos_controls::tag_choice_parts(view);
  if (c.kind < 2 || c.kind == EIDOS_UI_STACK || (c.kind >= EIDOS_UI_SCROLL && c.kind <= EIDOS_UI_CANVAS))
    SetWindowLongPtrW(view, GWLP_USERDATA, (LONG_PTR)this);
  if (c.kind == EIDOS_UI_INPUT || c.kind == EIDOS_UI_CANVAS ||
      c.kind == EIDOS_UI_EXTENSION) {
    IAccPropServices *properties = nullptr;
    if (FAILED(CoCreateInstance(CLSID_AccPropServices, nullptr,
                                CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&properties))))
      std::abort();
    HRESULT result =
        properties->SetHwndPropStr(view, OBJID_CLIENT, CHILDID_SELF,
                                   PROPID_ACC_NAME, wide(c.label).c_str());
    properties->Release();
    if (FAILED(result))
      std::abort();
  }
  if (native.update == eidos_editor::update)
    eidos_editor::appearance(*static_cast<eidos_editor::Editor *>(native.state),font,GetSysColor(COLOR_WINDOW));
  else
    SendMessageW(view, WM_SETFONT, (WPARAM)font, TRUE);
  if (c.kind == EIDOS_UI_TOGGLE)
    SendMessageW(view, BM_SETCHECK, c.checked ? BST_CHECKED : BST_UNCHECKED, 0);
  if (!nodes.emplace(c.id, Node{c.id, c.kind, c.parent, view}).second)
    std::abort();
  lookup(c.id).native = native;
  lookup(c.id).extensionToken = std::move(token);
  if (native.update == eidos_images::update) {
    auto *image = static_cast<eidos_images::View *>(native.state);
    image->appearanceContext = this;
    image->paintAppearance = [](void *context, HWND view, HDC dc, bool surface) {
      auto *host = static_cast<EidosHost *>(context);
      auto id = (uint32_t)((UINT_PTR)GetPropW(view, L"EidosNode") - 1);
      host->paint(host->lookup(id), dc, surface);
    };
  }
  bool builtin = GetPropW(view, eidos_controls::Property) != nullptr;
  builtinStateDirty |= builtin;
  if (builtin) {
    auto *control = reinterpret_cast<eidos_controls::Control *>(GetPropW(view, eidos_controls::Property));
    control->appearanceContext = this;
    control->paintBorder = [](void *context, HWND view, HDC dc) {
      auto *host = static_cast<EidosHost *>(context);
      auto id = (uint32_t)((UINT_PTR)GetPropW(view, L"EidosNode") - 1);
      host->paint(host->lookup(id), dc, false);
    };
  }
  if (c.kind >= EIDOS_UI_TEXT && c.kind <= EIDOS_UI_TOGGLE) {
    SetPropW(view, L"EidosHost", this);
    // Nodes remain alive through synchronous HWND destruction.
    SetWindowLongPtrW(view, GWLP_USERDATA, (LONG_PTR)&lookup(c.id));
    lookup(c.id).original =
        (WNDPROC)SetWindowLongPtrW(view, GWLP_WNDPROC, (LONG_PTR)controlProc);
  }
  if (c.parent >= 0 && lookup(c.parent).kind == EIDOS_UI_SCROLL)
    lookup(c.parent).content = c.id;
}
void EidosHost::remove(const EidosCommand *commands, size_t count) {
  std::unordered_set<uint32_t> removed;
  for (size_t i = 0; i < count; i++)
    removed.insert(commands[i].id);
  if (menus) for (size_t i = 0; i < count; ++i) menus->removeNode(commands[i].id);
  if (transfers) for(size_t i=0;i<count;++i) transfers->remove(commands[i].id);
  if (interactions) for(size_t i=0;i<count;++i) interactions->remove(commands[i].id);
  if (shortcuts) for (size_t i = 0; i < count; ++i) shortcuts->removeNode(commands[i].id);
  for (size_t i = 0; i < count; i++)
    disposeExtension(lookup(commands[i].id));
  for (size_t i = 0; i < count; i++) {
    auto &n = lookup(commands[i].id);
    if (n.parent >= 0 && removed.count((uint32_t)n.parent))
      continue;
    if (n.parent >= 0 && lookup(n.parent).kind == EIDOS_UI_SCROLL)
      lookup(n.parent).content = -1;
    // Win32 destroys the subtree. Keep every Node alive until its native
    // destruction callbacks have completed, then release owned resources.
    DestroyWindow(n.view);
  }
  for (size_t i = 0; i < count; i++) {
    auto &n = lookup(commands[i].id);
    release(n);
    nodes.erase(commands[i].id);
  }
}
static EidosUiSize measureImpl(void *context, uint32_t id, float width,
                               float height) {
  (void)height;
  auto *host = (EidosHost *)context;
  auto &n = host->lookup(id);
  if (n.kind == EIDOS_UI_COLUMN || n.kind == EIDOS_UI_ROW || n.kind == EIDOS_UI_STACK)
    return {0, 0};
  if (n.kind == EIDOS_UI_EXTENSION)
    return n.native.measure(n.native.state, width, height);
  float scale = GetDpiForWindow(host->root) / 96.f;
  // Native text wrapping depends on width, not Taffy's height probes.
  LONG constraint =
      n.kind == EIDOS_UI_TEXT && width >= 0 ? (LONG)(width * scale) : -1;
  if (n.measurementValid && n.measuredWidth == constraint)
    return n.measuredSize;
  auto text = readText(n.view);
  HFONT effectiveFont = n.customFont ? n.customFont : host->font;
  EidosHost::TextMeasureKey key;
  bool cacheText = n.kind == EIDOS_UI_TEXT &&
                   (text.capacity() + 1) * sizeof(wchar_t) <= 65536;
  if (cacheText) {
    LOGFONTW description{};
    if (!GetObjectW(effectiveFont, sizeof(description), &description))
      std::abort();
    std::get<0>(key) = text;
    std::get<1>(key) = constraint;
    std::memcpy(std::get<2>(key).data(), &description, sizeof(description));
    auto found = host->textMeasures.find(key);
    if (found != host->textMeasures.end()) {
      n.measuredWidth = constraint;
      n.measurementValid = true;
      return n.measuredSize = found->second;
    }
  }
  HDC dc = GetDC(n.view);
  HGDIOBJ old = SelectObject(dc, effectiveFont);
  RECT rect = {0, 0, width < 0 ? 0 : (LONG)(width * scale), 0};
  UINT flags = DT_CALCRECT | DT_NOPREFIX;
  if (n.kind == EIDOS_UI_TEXT && width >= 0)
    flags |= DT_WORDBREAK;
  else
    flags |= DT_SINGLELINE;
  DrawTextW(dc, text.data(), (int)text.size(), &rect, flags);
  TEXTMETRICW metrics;
  GetTextMetricsW(dc, &metrics);
  SelectObject(dc, old);
  ReleaseDC(n.view, dc);
  float padding = n.kind == EIDOS_UI_TEXT ? 0 : 24;
  n.measuredSize = {
      (rect.right - rect.left) / scale + padding,
      std::max((float)(rect.bottom - rect.top), (float)metrics.tmHeight) /
              scale +
          (n.kind == EIDOS_UI_TEXT ? 0 : 12)};
  n.measuredWidth = constraint;
  n.measurementValid = true;
  if (cacheText) {
    size_t bytes = (std::get<0>(key).capacity() + 1) * sizeof(wchar_t);
    if (bytes <= 65536) {
      // Bound both entry overhead and retained UTF-16 text. A full cache starts
      // fresh; nodes still keep their own most recent measurement.
      if (host->textMeasures.size() >= 128 ||
          host->textMeasureBytes + bytes > 65536) {
        host->textMeasures.clear();
        host->textMeasureBytes = 0;
      }
      host->textMeasures.emplace(std::move(key), n.measuredSize);
      host->textMeasureBytes += bytes;
    }
  }
  return n.measuredSize;
}
void EidosHost::refreshMetrics() {
  textMeasures.clear();
  textMeasureBytes = 0;
  NONCLIENTMETRICSW metrics = {};
  metrics.cbSize = sizeof(metrics);
  if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics),
                                  &metrics, 0, GetDpiForWindow(root)))
    std::abort();
  HFONT next = CreateFontIndirectW(&metrics.lfMessageFont);
  if (!next)
    std::abort();
  HFONT previous = font;
  font = next;
  recentFont.reset();
  for (auto &entry : nodes)
    appearance(entry.second, entry.second.appearance);
  if (previous)
    DeleteObject(previous);
  check(app, eidos_ui_invalidate_measurements(app));
}
static EidosUiSize measure(void *context, uint32_t id, float width,
                           float height) noexcept {
  try {
    return measureImpl(context, id, width, height);
  } catch (const std::exception &error) {
    recordError(error.what());
  } catch (...) {
    recordError("native measurement failed");
  }
  return {NAN,
          NAN}; // Rust reports invalid measurement after the callback returns.
}
void EidosHost::place(Node &n) {
  if(n.kind==EIDOS_UI_CANVAS && (n.frame.width<=0 || n.frame.height<=0) && interactions){auto canvas=interactions->canvases.find(n.id);if(canvas!=interactions->canvases.end())interactions->cancel(*canvas->second);}

  float scale = GetDpiForWindow(root) / 96.f;
  float x = n.frame.x, y = n.frame.y;
  if (n.parent >= 0) {
    auto &p = lookup(n.parent);
    x -= p.frame.x;
    y -= p.frame.y;
    if (p.kind == EIDOS_UI_SCROLL)
      y -= p.scroll / scale;
  }
  MoveWindow(n.view, (int)(x * scale), (int)(y * scale),
             (int)(n.frame.width * scale), (int)(n.frame.height * scale), TRUE);
  if (n.appearance.mask & (1u << 5))
    clip(n);
}
void EidosHost::updateScroll(Node &n) {
  RECT rect;
  GetClientRect(n.view, &rect);
  float scale = GetDpiForWindow(root) / 96.f;
  if (n.kind == EIDOS_UI_VIRTUAL_LIST) {
    double page = rect.bottom / scale,
           range = std::max(0., n.virtualInfo.extent - page);
    int extent = (int)std::max(
        (double)rect.bottom, std::min(1000000., n.virtualInfo.extent * scale));
    n.scroll = range ? (int)std::lround(n.virtualInfo.offset / range *
                                        (extent - rect.bottom))
                     : 0;
    SCROLLINFO info{sizeof(info),
                    SIF_RANGE | SIF_PAGE | SIF_POS,
                    0,
                    std::max(0, extent - 1),
                    (UINT)rect.bottom,
                    n.scroll,
                    0};
    SetScrollInfo(n.view, SB_VERT, &info, TRUE);
    float width = rect.right / scale, height = rect.bottom / scale;
    if (n.sentWidth != width || n.sentHeight != height) {
      n.viewportPending = true;
      n.requestedOffset = n.virtualInfo.offset;
      schedule();
    }
    return;
  }
  int extent = n.content < 0
                   ? 0
                   : (int)(lookup((uint32_t)n.content).frame.height * scale);
  SCROLLINFO info = {sizeof(info),
                     SIF_RANGE | SIF_PAGE | SIF_POS,
                     0,
                     std::max(0, extent - 1),
                     (UINT)rect.bottom,
                     n.scroll,
                     0};
  SetScrollInfo(n.view, SB_VERT, &info, TRUE);
  int next = GetScrollPos(n.view, SB_VERT);
  if (next != n.scroll) {
    n.scroll = next;
    if (n.content >= 0)
      place(lookup((uint32_t)n.content));
  }
}
void EidosHost::scroll(uint32_t id, int code, int track) {
  auto &n = lookup(id);
  RECT rect;
  GetClientRect(n.view, &rect);
  if (n.kind == EIDOS_UI_VIRTUAL_LIST) {
    float scale = GetDpiForWindow(root) / 96.f;
    double page = rect.bottom / scale,
           range = std::max(0., n.virtualInfo.extent - page),
           next = n.viewportPending ? n.requestedOffset : n.virtualInfo.offset;
    switch (code) {
    case SB_LINEUP:
      next -= 24;
      break;
    case SB_LINEDOWN:
      next += track ? track : 24;
      break;
    case SB_PAGEUP:
      next -= page;
      break;
    case SB_PAGEDOWN:
      next += page;
      break;
    case SB_TOP:
      next = 0;
      break;
    case SB_BOTTOM:
      next = range;
      break;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION: {
      SCROLLINFO info{sizeof(info), SIF_RANGE | SIF_PAGE};
      GetScrollInfo(n.view, SB_VERT, &info);
      double physical = std::max(0., (double)info.nMax + 1 - info.nPage);
      next = physical ? track / physical * range : 0;
      break;
    }
    default:
      return;
    }
    n.requestedOffset = std::max(0., std::min(range, next));
    n.viewportPending = true;
    schedule();
    return;
  }
  int next = n.scroll;
  switch (code) {
  case SB_LINEUP:
    next -= 24;
    break;
  case SB_LINEDOWN:
    next += track ? track : 24;
    break;
  case SB_PAGEUP:
    next -= rect.bottom;
    break;
  case SB_PAGEDOWN:
    next += rect.bottom;
    break;
  case SB_THUMBTRACK:
  case SB_THUMBPOSITION:
    next = track;
    break;
  case SB_TOP:
    next = 0;
    break;
  case SB_BOTTOM:
    next = INT_MAX;
    break;
  default:
    return;
  }
  SCROLLINFO info = {sizeof(info), SIF_POS};
  info.nPos = next;
  SetScrollInfo(n.view, SB_VERT, &info, TRUE);
  n.scroll = GetScrollPos(n.view, SB_VERT);
  if (n.content >= 0)
    place(lookup((uint32_t)n.content));
}
void EidosHost::layout() {
  RECT bounds;
  GetClientRect(root, &bounds);
  float scale = GetDpiForWindow(root) / 96.f;
  EidosFrames frames = {};
  check(app, eidos_ui_layout(app, bounds.right / scale, bounds.bottom / scale,
                             measure, this, &frames));
  for (size_t i = 0; i < frames.len; i++)
    lookup(frames.data[i].id).frame = frames.data[i];
  for (size_t i = 0; i < frames.len; i++)
    place(lookup(frames.data[i].id));
  for (auto &entry : nodes)
    if (entry.second.kind == EIDOS_UI_SCROLL ||
        entry.second.kind == EIDOS_UI_VIRTUAL_LIST)
      updateScroll(entry.second);
  if (!settling)
    schedule();
}
void EidosHost::flush() {
  if (settling)
    return;
  settling = true;
  if (environment) check(app, environment->deliver(app));
  for (unsigned pass = 0; pass < 64; pass++) {
    applying = true;
    EidosCommands batch = {};
    check(app, eidos_ui_updates(app, &batch));
    if (!batch.len) {
      if (pass == 0) {
        layout();
        applying = false;
        continue;
      }
      applying = false;
      break;
    }
    for (size_t i = 0; i < batch.len; i++) {
      const auto &c = batch.data[i];
      if (c.op>=26 && c.op<=29) {
        if (!transfers) transfers=std::make_shared<eidos_transfers::Coordinator>(this);
        transfers->capture(c);continue;
      }
      if (c.op==24 || c.op==25) {
        if (!interactions) interactions=std::make_shared<eidos_interactions::Coordinator>(this);
        interactions->capture(c); continue;
      }
      if (c.op >= 21 && c.op <= 23) { captureWindowCommand(this, c); continue; }
      if (c.op >= 17 && c.op <= 20) {
        if (!menus) menus = std::make_shared<eidos_menus::Coordinator>(this);
        menus->capture(c); continue;
      }
      if (c.op == EIDOS_SHORTCUT_UPSERT || c.op == EIDOS_SHORTCUT_REMOVE) {
        if (!shortcuts) {
          shortcuts = std::make_shared<eidos_shortcuts::Coordinator>(this);
          shortcuts->trackTree(root);
        }
        shortcuts->capture(c); continue;
      }
      if (c.op == EIDOS_REQUEST_FOCUS || c.op == EIDOS_OBSERVE_FOCUS) {
        if (!focus) focus = std::make_shared<eidos_focus::Observation>(this);
        focus->capture(c);
        continue;
      }
      if (c.op == EIDOS_IMAGE_REGISTER || c.op == EIDOS_IMAGE_RELEASE) {
        images->capture(c); schedule(); continue;
      }
      if (c.op == EIDOS_SERVICE_REQUEST || c.op == EIDOS_SERVICE_CANCEL) {
        services->capture(c);
        schedule();
        continue;
      }
      if (c.op == EIDOS_CREATE) {
        create(c);
        continue;
      }
      if (c.op == EIDOS_REMOVE) {
        size_t end = i + 1;
        while (end < batch.len && batch.data[end].op == EIDOS_REMOVE)
          end++;
        remove(batch.data + i, end - i);
        i = end - 1;
        continue;
      }
      auto &n = lookup(c.id);
      if (c.op == EIDOS_MOVE) {
        if (n.parent >= 0 && lookup(n.parent).kind == EIDOS_UI_STACK) {
          std::vector<HWND> siblings;
          for (HWND child = GetWindow(GetParent(n.view), GW_CHILD); child;
               child = GetWindow(child, GW_HWNDNEXT)) {
            if (child != n.view)
              siblings.push_back(child);
          }
          // Stack indices are bottom-first; ordinary containers keep native tab order.
          HWND above = c.index < siblings.size()
                           ? siblings[siblings.size() - 1 - c.index]
                           : HWND_TOP;
          SetWindowPos(n.view, above, 0, 0, 0, 0,
                       SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
          continue;
        }
        HWND parent = GetParent(n.view), previous = HWND_TOP;
        HWND child = GetWindow(parent, GW_CHILD);
        uint32_t index = 0;
        while (child && index < c.index) {
          if (child != n.view) {
            previous = child;
            index++;
          }
          child = GetWindow(child, GW_HWNDNEXT);
        }
        SetWindowPos(n.view, previous, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        continue;
      }
      if (c.op == EIDOS_SET_EXTENSION) {
        if (!n.native.update ||
            !n.native.update(n.native.state, c.native_extension.properties))
          throw std::runtime_error("native extension rejected properties");
        continue;
      }
      if (c.op == EIDOS_SET_VIRTUAL) {
        n.virtualInfo = c.virtual_info;
        updateScroll(n);
        continue;
      }
      if (c.op == EIDOS_SET_DRAWING) {
        n.drawing.set(c.drawing);
        InvalidateRect(n.view, nullptr, TRUE);
        continue;
      }
      if (c.op == EIDOS_SET_APPEARANCE) {
        appearance(n, c.appearance);
        continue;
      }
      if (c.op == EIDOS_SET_BOOL)
        SendMessageW(n.view, BM_SETCHECK,
                     c.checked ? BST_CHECKED : BST_UNCHECKED, 0);
      else if (c.op == EIDOS_SET_TEXT) {
        auto text = wide(c.text);
        if (readText(n.view) != text)
          SetWindowTextW(n.view, text.c_str());
      }
    }
    syncBuiltinState();
    layout();
    applying = false;
    if (pass == 63)
      schedule();
  }
  settling = false;
  if (images) images->drain();
  if (focus) focus->schedule();
  if (transfers) transfers->schedule();
  if (interactions) interactions->schedule();
  if (shortcuts) shortcuts->schedule();
  if (menus) menus->schedule();
  wakeWindowCommands();
}
void EidosHost::syncBuiltinState() {
  if (!builtinStateDirty) return;
  builtinStateDirty = false;
  for (auto &entry : nodes) {
    auto &node = entry.second;
    if (node.kind != EIDOS_UI_CANVAS && !GetPropW(node.view, eidos_controls::Property)) continue;
    bool active = true;
    for (Node *current = &node; current; current = current->parent < 0 ? nullptr : &lookup(current->parent)) {
      if ((current->appearance.mask & 128) && !current->appearance.enabled) { active = false; break; }
    }
    if (node.kind == EIDOS_UI_CANVAS && !active && interactions) {
      auto canvas=interactions->canvases.find(node.id);if(canvas!=interactions->canvases.end())interactions->cancel(*canvas->second);
    }
    if (bool(IsWindowEnabled(node.view)) != active) EnableWindow(node.view, active);
  }
}
void EidosHost::schedule() {
  if (!pending) {
    pending = true;
    PostMessageW(root, WM_APP + 1, 0, 0);
  }
}
void EidosHost::pump() {
  pending = false;
  if (stopped || applying || settling || pumping)
    return;
  pumping = true;
  struct PumpingGuard { EidosHost *host; ~PumpingGuard() {
    host->pumping = false;
    if (host->focus) host->focus->schedule();
    if (host->transfers) host->transfers->schedule();
    if (host->interactions) host->interactions->schedule();
    if (host->shortcuts) host->shortcuts->schedule();
  } } guard{this};
  check(app, eidos_ui_dispatch(app));
  flush();
  services->drain(app);
  flush();
  auto events = std::move(extensionEvents);
  extensionEvents.clear();
  for (auto &event : events) {
    auto found = nodes.find(event.id);
    if (found == nodes.end() || !found->second.extensionToken ||
        !found->second.extensionToken->live)
      continue;
    if (event.invalidate)
      check(app, eidos_ui_invalidate_node(app, event.id));
    else
      check(app, eidos_ui_extension_event(
                     app, event.id, {event.bytes.data(), event.bytes.size()}));
    flush();
  }
  std::vector<uint32_t> ids;
  for (auto &entry : nodes)
    if (entry.second.viewportPending)
      ids.push_back(entry.first);
  for (auto id : ids) {
    auto found = nodes.find(id);
    if (found == nodes.end())
      continue;
    auto &n = found->second;
    RECT r;
    GetClientRect(n.view, &r);
    float scale = GetDpiForWindow(root) / 96.f;
    n.viewportPending = false;
    n.sentWidth = r.right / scale;
    n.sentHeight = r.bottom / scale;
    check(app, eidos_ui_scroll(app, id, n.requestedOffset, n.sentWidth,
                               n.sentHeight));
    flush();
  }
  flush();
}
void EidosHost::pointer(Node &n, UINT message, WPARAM buttons, LPARAM point) {
  if (message != WM_CAPTURECHANGED && ((ULONG_PTR)GetMessageExtraInfo() & 0xffffff00u) == 0xff515700u) return;
  if (applying)
    return;
  for (HWND ancestor = n.view; ancestor; ancestor = GetParent(ancestor))
    if (!IsWindowEnabled(ancestor)) {
      n.pointerActive = false;
      if (GetCapture() == n.view)
        ReleaseCapture();
      return;
    }
  uint32_t id = n.id;
  HWND view = n.view;
  uint32_t phase = EIDOS_POINTER_HOVER;
  if (message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN ||
      message == WM_MBUTTONDOWN) {
    bool alreadyActive=n.pointerActive;
    n.pointerActive = true;
    SetCapture(view);
    auto alive = nodes.find(id);
    if (alive == nodes.end() || alive->second.view != view)
      return;
    phase = alreadyActive ? EIDOS_POINTER_MOVE : EIDOS_POINTER_DOWN;
  } else if (message == WM_LBUTTONUP || message == WM_RBUTTONUP ||
             message == WM_MBUTTONUP)
    phase = EIDOS_POINTER_UP;
  else if (message == WM_MOUSEMOVE) {
    phase = GetCapture() == n.view ? EIDOS_POINTER_MOVE : EIDOS_POINTER_HOVER;
    TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, n.view, 0};
    TrackMouseEvent(&track);
  } else if (message == WM_MOUSELEAVE)
    phase = EIDOS_POINTER_LEAVE;
  else if (message == WM_CAPTURECHANGED) {
    if (!n.pointerActive)
      return;
    n.pointerActive = false;
    phase = EIDOS_POINTER_CANCEL;
  }
  uint32_t state = (buttons & MK_LBUTTON ? 1 : 0) |
                   (buttons & MK_RBUTTON ? 2 : 0) |
                   (buttons & MK_MBUTTON ? 4 : 0);
  if (phase == EIDOS_POINTER_UP && state) phase=EIDOS_POINTER_MOVE;
  uint32_t mods =
      (GetKeyState(VK_SHIFT) < 0 ? 1 : 0) |
      (GetKeyState(VK_CONTROL) < 0 ? 2 : 0) |
      (GetKeyState(VK_MENU) < 0 ? 4 : 0) |
      ((GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0) ? 8 : 0);
  float scale = GetDpiForWindow(root) / 96.f;
  if (!interactions) interactions=std::make_shared<eidos_interactions::Coordinator>(this);
  auto &canvas=interactions->canvas(id);
  if (phase==EIDOS_POINTER_DOWN) canvas.contacts.insert(0);
  if (phase==EIDOS_POINTER_UP || phase==EIDOS_POINTER_CANCEL) canvas.contacts.erase(0);
  interactions->pointer(canvas,phase,0,1,GET_X_LPARAM(point)/scale,GET_Y_LPARAM(point)/scale,state);
  (void)mods;
  if (phase == EIDOS_POINTER_UP) {
    n.pointerActive = false;
    if (GetCapture() == n.view)
      ReleaseCapture();
  }
  flush();
}
void EidosHost::changed(HWND view, int notification) {
  if (applying)
    return;
  for (HWND ancestor = view; ancestor; ancestor = GetParent(ancestor))
    if (!IsWindowEnabled(ancestor))
      return;
  UINT_PTR token = (UINT_PTR)GetPropW(view, L"EidosNode");
  if (!token)
    return;
  auto &n = lookup((uint32_t)(token - 1));
  if (n.kind == EIDOS_UI_INPUT ? notification != EN_CHANGE
                               : notification != BN_CLICKED)
    return;
  if (n.kind == EIDOS_UI_INPUT)
    n.measurementValid = false;
  auto text = n.kind == EIDOS_UI_INPUT ? narrow(readText(view)) : std::string();
  uint8_t checked = n.kind == EIDOS_UI_TOGGLE &&
                    SendMessageW(view, BM_GETCHECK, 0, 0) == BST_CHECKED;
  check(app,
        eidos_ui_event(app, n.id,
                       n.kind == EIDOS_UI_INPUT    ? EIDOS_TEXT_EDIT
                       : n.kind == EIDOS_UI_TOGGLE ? EIDOS_TOGGLE_EDIT
                                                   : EIDOS_CLICK,
                       {(const uint8_t *)text.data(), text.size()}, checked));
  flush();
}
static void captureWindowCommand(EidosHost *, const EidosCommand &);
static void wakeWindowCommands();
static void registerApplicationWindow(HWND, bool);
static EidosHost *applicationHost(HWND);
static void retireApplicationWindow(HWND);
static LRESULT CALLBACK windowProcImpl(HWND window, UINT message, WPARAM wparam,
                                       LPARAM lparam) {
  auto *host = (EidosHost *)GetWindowLongPtrW(window, GWLP_USERDATA);
  if (host && host->stopped && message != WM_DESTROY && message != WM_NCDESTROY)
    return DefWindowProcW(window, message, wparam, lparam);
  if (host && (message == WM_CTLCOLORSTATIC || message == WM_CTLCOLOREDIT ||
               message == WM_CTLCOLORBTN || message == WM_CTLCOLORLISTBOX)) {
    HBRUSH brush = host->color((HWND)lparam, (HDC)wparam);
    if (brush)
      return (LRESULT)brush;
  }
  if (message==WM_APP+7 && host) {
    if(wparam==host->wakeToken.generation){auto transfers=host->transfers;if(transfers)transfers->drain();}
    return 0;
  }
  if (message==WM_APP+6 && host) {
    if(wparam==host->wakeToken.generation){auto interactions=host->interactions;if(interactions)interactions->drain();}
    return 0;
  }
  if (message==WM_ACTIVATEAPP && !wparam && host && host->interactions) {
    auto interactions=host->interactions;
    for(auto &entry:interactions->canvases) interactions->cancel(*entry.second);
  }
  if (message == WM_APP + 5 && host) {
    if (wparam == host->wakeToken.generation) { auto menus = host->menus; if (menus) menus->drain(); }
    return 0;
  }
  if ((message == WM_ENTERMENULOOP || message == WM_EXITMENULOOP) && host && host->menus && !wparam) {
    auto menus = host->menus; menus->barLoop(message == WM_ENTERMENULOOP);
  }
  if (message == WM_MENUCOMMAND && host && host->menus) {
    auto menus = host->menus; menus->selected((HMENU)lparam, (unsigned)wparam); return 0;
  }
  if (message == WM_APP + 4 && host) {
    if (wparam == host->wakeToken.generation) {
      auto shortcuts = host->shortcuts;
      if (shortcuts) shortcuts->drain();
    }
    return 0;
  }
  if (message == WM_APP + 3 && host) {
    if (wparam == host->wakeToken.generation) {
      auto focus = host->focus;
      if (focus) focus->drain();
    }
    return 0;
  }
  if (message == WM_APP + 2 && host) {
    if (wparam == host->wakeToken.generation)
      host->pump();
    return 0;
  }
  if (message == WM_ACTIVATE && host && !host->stopped) {
    host->environment->wake->mark();
    check(host->app, eidos_ui_lifecycle(host->app, LOWORD(wparam) == WA_INACTIVE
                                                       ? EIDOS_DEACTIVATE
                                                       : EIDOS_ACTIVATE));
    host->flush();
  }
  if (message == WM_SHOWWINDOW && host && !host->stopped) {
    check(host->app, eidos_ui_lifecycle(host->app, wparam ? EIDOS_FOREGROUND
                                                          : EIDOS_BACKGROUND));
    host->flush();
  }
  if (message == WM_APP + 1 && host) {
    host->pump();
    return 0;
  }
  if (message == WM_DPICHANGED && host) {
    host->refreshMetrics();
    auto *r = (RECT *)lparam;
    SetWindowPos(window, nullptr, r->left, r->top, r->right - r->left,
                 r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
    host->layout();
    return 0;
  }
  if ((message == WM_SETTINGCHANGE || message == WM_FONTCHANGE || message == WM_THEMECHANGED) && host) {
    host->environment->wake->mark();
    host->refreshMetrics();
    host->flush();
  }
  if (message == WM_SIZE && host) {
    host->layout();
    return 0;
  }
  if (host && message == WM_NOTIFY && lparam) {
    auto *header = reinterpret_cast<NMHDR *>(lparam);
    if (eidos_editor::notification(header->hwndFrom, header->code) ||
        eidos_pickers::notify(header->hwndFrom, header->code, header)) return 0;
  }
  if (host && message == WM_COMMAND && lparam &&
      (eidos_editor::notification((HWND)lparam, HIWORD(wparam)) ||
       eidos_pickers::notify((HWND)lparam, HIWORD(wparam)))) return 0;
  if (host && (message == WM_HSCROLL || message == WM_COMMAND) && lparam &&
      eidos_controls::notification((HWND)lparam, message, HIWORD(wparam))) return 0;
  if (message == WM_COMMAND && host && lparam) {
    host->changed((HWND)lparam, HIWORD(wparam));
    return 0;
  }
  if (message == WM_DESTROY) {
    if (host)
      host->shutdown();
    if (host && !host->embedded) retireApplicationWindow(window);
    return 0;
  }
  if (message == WM_NCDESTROY) {
    // Child controls finish destruction before their subclass host is released.
    SetWindowLongPtrW(window, GWLP_USERDATA, 0);
    delete host;
  }
  return DefWindowProcW(window, message, wparam, lparam);
}
static LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wparam,
                                   LPARAM lparam) {
  try {
    return windowProcImpl(window, message, wparam, lparam);
  } catch (const std::exception &error) {
    recordError(error.what());
  } catch (...) {
    recordError("native window callback failed");
  }
  auto *host = (EidosHost *)GetWindowLongPtrW(window, GWLP_USERDATA);
  if (host)
    host->shutdown();
  return 0;
}
#ifndef EIDOS_EXTERNAL_HOST
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
  if (FAILED(OleInitialize(nullptr)))
    return 1;
  EidosUi *app = eidos_app_create();
  if (!app)
    return 1;
  if (FAILED(SetCurrentProcessExplicitAppUserModelID(
          wide(eidos_ui_identifier(app)).c_str())))
    return 1;
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  WNDCLASSW cls = {};
  cls.lpfnWndProc = windowProc;
  cls.hInstance = instance;
  cls.lpszClassName = L"EidosApp";
  cls.hCursor = LoadCursor(nullptr, IDC_ARROW);
  cls.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
  RegisterClassW(&cls);
  cls.lpfnWndProc = containerProc;
  cls.lpszClassName = L"EidosContainer";
  cls.hbrBackground = nullptr;
  RegisterClassW(&cls);
  UINT dpi = GetDpiForSystem();
  EidosUiSize initial = eidos_ui_initial_size(app);
  RECT size = {0, 0, MulDiv((int)initial.width, dpi, 96),
               MulDiv((int)initial.height, dpi, 96)};
  AdjustWindowRectExForDpi(&size, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
  HWND window = CreateWindowW(L"EidosApp", wide(eidos_ui_title(app)).c_str(),
                              WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                              size.right - size.left, size.bottom - size.top,
                              nullptr, nullptr, instance, nullptr);
  if (!window)
    return 1;
  EidosHost *host = nullptr;
  try {
    host = new EidosHost(window, app);
  } catch (const std::exception &error) {
    MessageBoxA(window, error.what(), "Eidos startup error", MB_ICONERROR);
    DestroyWindow(window);
    OleUninitialize();
    return 1;
  }
  SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)host);
  registerApplicationWindow(window, true);
  eidos_windows_host_lifecycle(host, EIDOS_LAUNCH);
  ShowWindow(window, show);
  MSG message;
  while (GetMessageW(&message, nullptr, 0, 0) > 0) {
    HWND target = GetAncestor(message.hwnd, GA_ROOT);
    auto *targetHost = applicationHost(target);
    if (!eidos_windows_host_preprocess_message(targetHost, &message) && !(targetHost && IsDialogMessageW(target, &message))) {
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
  }
  eidos_windows_shutdown();
  OleUninitialize();
  return (int)message.wParam;
}

#endif

static void registerHostClasses() {
  WNDCLASSW cls{};
  cls.hInstance = GetModuleHandleW(nullptr);
  cls.hCursor = LoadCursor(nullptr, IDC_ARROW);
  cls.lpfnWndProc = windowProc;
  cls.lpszClassName = L"EidosEmbedded";
  cls.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
  RegisterClassW(&cls);
  cls.lpfnWndProc = containerProc;
  cls.lpszClassName = L"EidosContainer";
  cls.hbrBackground = nullptr;
  RegisterClassW(&cls);
}
#include "application_windows.h"

extern "C" EidosHost *
eidos_windows_host_create(HWND parent, EidosUi *app,
                          const EidosNativeRegistry *registry) {
  embeddingError.clear();
  if (!app)
    app = eidos_app_create();
  if (!app || !IsWindow(parent)) {
    embeddingError = "a live parent HWND and EidosUi are required";
    if (app)
      eidos_ui_destroy(app);
    return nullptr;
  }
  registerHostClasses();
  RECT bounds{};
  GetClientRect(parent, &bounds);
  HWND window = CreateWindowExW(WS_EX_CONTROLPARENT, L"EidosEmbedded", L"",
                                WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0,
                                bounds.right, bounds.bottom, parent, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
  if (!window) {
    embeddingError = "failed to create embedded root";
    eidos_ui_destroy(app);
    return nullptr;
  }
  try {
    auto *host = new EidosHost(window, app, registry, true);
    SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)host);
    return host;
  } catch (const std::exception &error) {
    embeddingError = error.what();
    // No host was installed; prevent an embedding failure from posting WM_QUIT.
    SetWindowLongPtrW(window, GWLP_WNDPROC, (LONG_PTR)DefWindowProcW);
    DestroyWindow(window);
    return nullptr;
  } catch (...) {
    recordError("native host construction failed");
    SetWindowLongPtrW(window, GWLP_WNDPROC, (LONG_PTR)DefWindowProcW);
    DestroyWindow(window);
    return nullptr;
  }
}
extern "C" HWND eidos_windows_host_root(EidosHost *host) {
  return host ? host->root : nullptr;
}
template <class F> static int embeddedCall(EidosHost *host, F call) noexcept {
  if (!host || host->stopped)
    return 0;
  try {
    call();
    return host->stopped ? 0 : 1;
  } catch (const std::exception &error) {
    recordError(error.what());
  } catch (...) {
    recordError("native host operation failed");
  }
  host->shutdown();
  return 0;
}
extern "C" int eidos_windows_host_resize(EidosHost *host, int width,
                                         int height) {
  return embeddedCall(host, [&] {
    SetWindowPos(host->root, nullptr, 0, 0, std::max(0, width),
                 std::max(0, height),
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  });
}
extern "C" int eidos_windows_host_drain(EidosHost *host) {
  return embeddedCall(host, [&] { host->pump(); });
}
extern "C" int eidos_windows_host_lifecycle(EidosHost *host, uint32_t event) {
  return embeddedCall(host, [&] {
    host->environment->wake->mark();
    check(host->app, eidos_ui_lifecycle(host->app, event));
    host->flush();
  });
}
extern "C" void eidos_windows_host_dispose(EidosHost *host) {
  if (host)
    DestroyWindow(host->root);
}
extern "C" const char *eidos_windows_host_error() {
  return embeddingError.c_str();
}

extern "C" int eidos_windows_host_preprocess_message(EidosHost *host, const MSG *message) {
  if (!host || !message || host->stopped || !host->shortcuts) return 0;
  auto shortcuts = host->shortcuts;
  try { return shortcuts->preprocess(*message) ? 1 : 0; }
  catch (const std::exception &error) { recordError(error.what()); }
  catch (...) { recordError("native shortcut preprocessing failed"); }
  if (shortcuts->host) shortcuts->host->shutdown();
  return 0;
}
