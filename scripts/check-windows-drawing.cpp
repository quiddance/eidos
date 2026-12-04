#define wWinMain eidos_application_main
#include EIDOS_WINDOWS_MAIN
#undef wWinMain
#include <cassert>
#include <cstdio>
static EidosHost::Node &find(EidosHost &h, uint32_t kind,
                             const wchar_t *text = nullptr) {
  for (auto &entry : h.nodes)
    if (entry.second.kind == kind &&
        (!text ||
         (kind == EIDOS_UI_TEXT ? readText(entry.second.view).find(text) == 0
                                : readText(entry.second.view) == text)))
      return entry.second;
  fwprintf(stderr, L"Missing drawing node: %ls\n", text ? text : L"canvas");
  std::abort();
}
int wmain() {
  _set_error_mode(_OUT_TO_STDERR);
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  WNDCLASSW cls{};
  cls.hInstance = GetModuleHandleW(nullptr);
  cls.lpfnWndProc = windowProc;
  cls.lpszClassName = L"DrawingCheck";
  RegisterClassW(&cls);
  cls.lpfnWndProc = containerProc;
  cls.lpszClassName = L"EidosContainer";
  RegisterClassW(&cls);
  HWND window =
      CreateWindowW(L"DrawingCheck", L"Drawing check", WS_OVERLAPPEDWINDOW, 0,
                    0, 1000, 900, nullptr, nullptr, cls.hInstance, nullptr);
  assert(window);
  auto *h = new EidosHost(window, eidos_app_create());
  SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)h);
  ShowWindow(window, SW_SHOWNOACTIVATE);
  h->layout();
  auto &n = find(*h, EIDOS_UI_CANVAS);
  SendMessageW(find(*h, EIDOS_UI_BUTTON, L"Next data point").view, BM_CLICK, 0,
               0);
  find(*h, EIDOS_UI_TEXT, L"Month 5: revenue");
  RECT rect;
  GetClientRect(n.view, &rect);
  float fit = std::min(rect.right / 800.f, rect.bottom / 600.f);
  int x = (int)((rect.right - 800 * fit) / 2 + 50 * fit),
      y = (int)((rect.bottom - 600 * fit) / 2 + 200 * fit);
  SendMessageW(n.view, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
  assert(GetCapture() == n.view);
  find(*h, EIDOS_UI_TEXT, L"Month 1: revenue");
  SendMessageW(n.view, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(3000, y));
  find(*h, EIDOS_UI_TEXT, L"Month 12: revenue");
  SendMessageW(n.view, WM_LBUTTONUP, 0, MAKELPARAM(3000, y));
  assert(!n.pointerActive);
  IAccessible *accessible = nullptr;
  assert(SUCCEEDED(AccessibleObjectFromWindow(
      n.view, OBJID_CLIENT, IID_IAccessible, (void **)&accessible)));
  VARIANT child{};
  child.vt = VT_I4;
  child.lVal = CHILDID_SELF;
  BSTR name = nullptr;
  assert(SUCCEEDED(accessible->get_accName(child, &name)));
  assert(name && wcsstr(name, L"Interactive revenue chart"));
  SysFreeString(name);
  accessible->Release();
  {
    Gdiplus::Bitmap bitmap(800, 600, PixelFormat32bppPARGB);
    Gdiplus::Graphics g(&bitmap);
    n.drawing.paint(g, 800, 600);
    Gdiplus::Color pixel;
    bitmap.GetPixel(10, 300, &pixel);
    assert(pixel.GetR() == 0x15 && pixel.GetG() == 0x22 &&
           pixel.GetB() == 0x38);
    CLSID png{0x557cf406,
              0x1a04,
              0x11d3,
              {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
    bitmap.Save(L"C:/Users/nick/eidos-build/windows-drawing-canvas.png", &png,
                nullptr);
  }
  EidosDrawCommand commands[5]{};
  commands[0].op = EIDOS_DRAW_FILL_RECT;
  commands[0].color = 0xffffffff;
  commands[0].args[2] = commands[0].args[3] = 100;
  commands[1].op = EIDOS_DRAW_SAVE;
  commands[2].op = EIDOS_DRAW_CLIP_RECT;
  for (int i = 0; i < 4; i++)
    commands[2].args[i] = 20;
  commands[3] = commands[0];
  commands[3].color = 0xff000080;
  commands[4].op = EIDOS_DRAW_RESTORE;
  NativeDrawing copy;
  copy.set(EidosDrawing{100, 100, commands, 5});
  commands[3].color = 0;
  {
    Gdiplus::Bitmap bitmap(100, 100, PixelFormat32bppPARGB);
    Gdiplus::Graphics g(&bitmap);
    copy.paint(g, 100, 100);
    Gdiplus::Color a, b;
    bitmap.GetPixel(10, 10, &a);
    bitmap.GetPixel(30, 30, &b);
    copy.paint(g, 0, 100);
    assert(g.GetLastStatus() == Gdiplus::Ok);
    EidosDrawCommand empty{};
    empty.op = EIDOS_DRAW_TEXT;
    empty.args[2] = 14;
    copy.set(EidosDrawing{100, 100, &empty, 1});
    copy.paint(g, 100, 100);
    assert(g.GetLastStatus() == Gdiplus::Ok);
    assert(a.GetR() == 255 && a.GetG() == 255 && b.GetR() == 255 &&
           abs((int)b.GetG() - 127) <= 1);
  }
  copy.set(EidosDrawing{});
  {
    EidosDrawCommand styles[5]{};
    styles[0].op = EIDOS_DRAW_FILL_RECT;
    styles[0].color = 0xffffffff;
    styles[0].args[2] = styles[0].args[3] = 100;
    for (int i = 1; i <= 3; ++i) {
      styles[i].op = EIDOS_DRAW_LINE;
      styles[i].color = i == 3 ? 0x0000ffff : 0xff0000ff;
      styles[i].args[0] = 10;
      styles[i].args[1] = styles[i].args[3] = 20.f * i;
      styles[i].args[2] = 90;
      styles[i].args[4] = i == 2 ? 8.f : 2.f;
    }
    styles[4].op = EIDOS_DRAW_FILL_ELLIPSE;
    styles[4].color = 0x00ff00ff;
    styles[4].args[0] = styles[4].args[1] = 70;
    styles[4].args[2] = styles[4].args[3] = 20;
    NativeDrawing original;
    original.set(EidosDrawing{100, 100, styles, 5});
    auto retained = original;
    original.set(EidosDrawing{});
    auto moved = std::move(retained);
    Gdiplus::Bitmap bitmap(100, 100, PixelFormat32bppPARGB);
    Gdiplus::Graphics graphics(&bitmap);
    moved.paint(graphics, 100, 100);
    auto pixel = [&](int x, int y) {
      Gdiplus::Color color;
      assert(bitmap.GetPixel(x, y, &color) == Gdiplus::Ok);
      return color.GetValue();
    };
    assert(pixel(50, 20) == 0xffff0000);
    assert(pixel(50, 23) == 0xffffffff);
    assert(pixel(50, 43) == 0xffff0000);
    assert(pixel(50, 60) == 0xff0000ff);
    assert(pixel(80, 80) == 0xff00ff00);
  }
  DestroyWindow(window);
  CoUninitialize();
  puts("PASS: Windows drawing button/pointer capture outside, canvas "
       "accessibility name, retained-copy, clip and alpha pixels");
}
