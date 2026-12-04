#define NOMINMAX
#include "../fixture.h"
#include "environment.h"
#include <cassert>
#include <gdiplus.h>
#include <windows.h>
#pragma comment(lib, "gdiplus.lib")
struct WindowsBaseline {
  void environment() { ::environment(); }
  int viewport_pixels(int width) {
    RECT client, outer;
    GetClientRect(viewport, &client);
    GetWindowRect(viewport, &outer);
    return (int)(width * scale) - (outer.right - outer.left - client.right);
  }
  float viewport_width(int width) {
    RECT client;
    GetClientRect(viewport, &client);
    assert(client.right == viewport_pixels(width));
    // Match the bridge's f32 conversion of the actual native client pixels.
    return client.right / scale;
  }
  float scale = 1;
  struct Row {
    HWND box, padding, label;
  };
  HWND window, container, viewport;
  HFONT font;
  ULONG_PTR token;
  Gdiplus::Bitmap *bitmap;
  Gdiplus::Graphics *graphics;
  static std::wstring wide(const std::string &s) {
    return std::wstring(s.begin(), s.end());
  }
  WindowsBaseline() {
    Gdiplus::GdiplusStartupInput input;
    assert(Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    window = CreateWindowW(L"STATIC", L"Native baseline", WS_OVERLAPPEDWINDOW,
                           0, 0, 360, 480, nullptr, nullptr,
                           GetModuleHandleW(nullptr), nullptr);
    assert(window);
    scale = GetDpiForWindow(window) / 96.f;
    container =
        CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
                      0, 0, (int)(360 * scale), (int)(480 * scale), window,
                      nullptr, GetModuleHandleW(nullptr), nullptr);
    viewport = CreateWindowW(
        L"STATIC", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_CLIPCHILDREN, 0,
        0, (int)(360 * scale), (int)(480 * scale), container, nullptr,
        GetModuleHandleW(nullptr), nullptr);
    font = CreateFontW(-(int)std::lround(14 * scale), 0, 0, 0, FW_NORMAL, FALSE,
                       FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH,
                       L"Segoe UI");
    bitmap = new Gdiplus::Bitmap(800, 600, PixelFormat32bppPARGB);
    graphics = new Gdiplus::Graphics(bitmap);
    graphics->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    graphics->SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
  }
  ~WindowsBaseline() {
    delete graphics;
    delete bitmap;
    DestroyWindow(window);
    DeleteObject(font);
    Gdiplus::GdiplusShutdown(token);
  }
  Row create(const std::string &caption) {
    Row r{};
    r.box = CreateWindowW(
        L"STATIC", L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, 0, 0,
        viewport, nullptr, GetModuleHandleW(nullptr), nullptr);
    r.padding = CreateWindowW(
        L"STATIC", L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, 0, 0,
        r.box, nullptr, GetModuleHandleW(nullptr), nullptr);
    r.label = CreateWindowW(L"STATIC", wide(caption).c_str(),
                            WS_CHILD | WS_VISIBLE, 4, 4, 0, 0, r.padding,
                            nullptr, GetModuleHandleW(nullptr), nullptr);
    assert(r.box && r.label);
    SendMessageW(r.label, WM_SETFONT, (WPARAM)font, FALSE);
    return r;
  }
  void remove(Row &r) { DestroyWindow(r.box); }
  void text(Row &r, const std::string &caption) {
    SetWindowTextW(r.label, wide(caption).c_str());
  }
  double measure(Row &r, int width) {
    HDC dc = GetDC(r.label);
    auto old = SelectObject(dc, font);
    wchar_t text[1024];
    int length = GetWindowTextW(r.label, text, 1024);
    RECT bounds{0, 0, viewport_pixels(width) - (LONG)(8 * scale), 0};
    DrawTextW(dc, text, length, &bounds,
              DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, old);
    ReleaseDC(r.label, dc);
    return bounds.bottom / scale + 8;
  }
  void place(Row &r, double y, int width, double height) {
    width = viewport_pixels(width);
    MoveWindow(r.box, 0, (int)(y * scale), width, (int)(height * scale), FALSE);
    MoveWindow(r.padding, 0, 0, width, (int)(height * scale), FALSE);
    MoveWindow(r.label, (int)(4 * scale), (int)(4 * scale),
               width - (int)(8 * scale), (int)((height - 8) * scale), FALSE);
  }
  void begin_layout(int width, int height, double extent, double offset) {
    MoveWindow(viewport, 0, 0, (int)(width * scale), (int)(height * scale),
               FALSE);
    int page = (int)(height * scale),
        track = (int)std::max((double)page, std::min(1000000., extent * scale));
    double range = std::max(0., extent - height);
    SCROLLINFO info{sizeof(info),
                    SIF_RANGE | SIF_PAGE | SIF_POS,
                    0,
                    track - 1,
                    (UINT)page,
                    range ? (int)(offset / range * (track - page)) : 0,
                    0};
    SetScrollInfo(viewport, SB_VERT, &info, TRUE);
  }
  void layout(int, int) {}
  void paint(size_t count, unsigned phase) {
    auto &g = *graphics;
    auto state = g.Save();
    g.Clear(Gdiplus::Color::White);
    g.SetClip(Gdiplus::RectF(0, 0, 800, 600));
    g.TranslateTransform((float)(phase % 2), 0);
    Gdiplus::SolidBrush fill(Gdiplus::Color(166, 38, 89, 179)),
        ellipse(Gdiplus::Color(179, 204, 51, 26)), ink(Gdiplus::Color::Black);
    Gdiplus::Pen pen(Gdiplus::Color(255, 26, 153, 51), 2);
    Gdiplus::Font textFont(L"Segoe UI", 14, Gdiplus::FontStyleRegular,
                           Gdiplus::UnitPixel);
    Gdiplus::StringFormat format(Gdiplus::StringFormat::GenericTypographic());
    for (size_t i = 0; i < count; i++) {
      float x = (i % 20) * 40.f, y = ((i / 20) % 15) * 40.f;
      g.FillRectangle(&fill, x, y, 30.f, 20.f);
      g.FillEllipse(&ellipse, x + 10, y + 9, 20.f, 12.f);
      Gdiplus::GraphicsPath path;
      path.AddBezier(x, y + 30, x + 10, y, x + 20, y + 40, x + 30, y + 10);
      g.DrawPath(&pen, &path);
      g.DrawString(L"Row", 3, &textFont, Gdiplus::PointF(x, y + 22), &format,
                   &ink);
    }
    g.Restore(state);
    g.Flush(Gdiplus::FlushIntentionSync);
    assert(g.GetLastStatus() == Gdiplus::Ok);
  }
};
int main() {
  WindowsBaseline platform;
  baseline::run(platform, "handwritten-win32-gdiplus");
}
