#define wWinMain eidos_application_main
#include EIDOS_WINDOWS_MAIN
#undef wWinMain
#include "environment.h"
#include <cassert>
#include <chrono>
#include <cstdio>
extern "C" int32_t eidos_bench_config(uint32_t, uint64_t);
extern "C" int32_t eidos_bench_action(uint32_t, double);
static uint64_t now() {
  return (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}
static void values(uint64_t *v) {
  printf("[");
  for (unsigned i = 0; i < 200; i++)
    printf("%s%llu", i ? "," : "", (unsigned long long)v[i]);
  printf("]");
}
static void settle(EidosHost &h) {
  for (unsigned i = 0; i < 64; i++) {
    h.flush();
    if (!h.pending)
      break;
    h.pump();
  }
}
static EidosHost::Node &kind(EidosHost &h, uint32_t kind) {
  for (auto &entry : h.nodes)
    if (entry.second.kind == kind)
      return entry.second;
  std::abort();
}
static size_t anchor(EidosHost &h, EidosHost::Node &v) {
  for (auto &entry : h.nodes) {
    auto *n = &entry.second;
    if (n->kind != EIDOS_UI_TEXT)
      continue;
    auto *p = n;
    while (p->parent >= 0 && p->parent != (int32_t)v.id)
      p = &h.lookup(p->parent);
    if (p->parent == (int32_t)v.id && p->frame.y <= v.frame.y + .1 &&
        p->frame.y + p->frame.height > v.frame.y + .1) {
      size_t i;
      assert(swscanf(readText(n->view).c_str(), L"Row %zu:", &i) == 1);
      return i;
    }
  }
  std::abort();
}
static EidosHost *make(unsigned kindValue, size_t count) {
  assert(eidos_bench_config(kindValue, count));
  UINT dpi = GetDpiForSystem();
  RECT bounds{0, 0, MulDiv(kindValue ? 800 : 360, dpi, 96),
              MulDiv(kindValue ? 600 : 480, dpi, 96)};
  AdjustWindowRectExForDpi(&bounds, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
  HWND window =
      CreateWindowW(L"EidosBench", L"Eidos benchmark", WS_OVERLAPPEDWINDOW, 0,
                    0, bounds.right - bounds.left, bounds.bottom - bounds.top,
                    nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
  assert(window);
  auto *h = new EidosHost(window, eidos_app_create());
  SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)h);
  settle(*h);
  return h;
}
int main() {
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  WNDCLASSW cls{};
  cls.hInstance = GetModuleHandleW(nullptr);
  cls.lpfnWndProc = windowProc;
  cls.lpszClassName = L"EidosBench";
  RegisterClassW(&cls);
  cls.lpfnWndProc = containerProc;
  cls.lpszClassName = L"EidosContainer";
  RegisterClassW(&cls);
  printf("{");
  environment();
  printf(
      "\"implementation\":\"eidos-win32-gdiplus\",\"unit\":\"ns\",\"warmup\":"
      "20,\"samples\":200,\"presentation_measured\":false,\"list\":[");
  bool comma = false;
  const char *names[] = {"forward", "jump", "expand", "resize"};
  for (size_t count : {1000, 100000, 1000000})
    for (unsigned op = 0; op < 4; op++) {
      auto *h = make(0, count);
      auto &v = kind(*h, EIDOS_UI_VIRTUAL_LIST);
      uint64_t samples[200];
      size_t maximum = 0;
      for (unsigned i = 0; i < 220; i++) {
        size_t first = op == 2 ? anchor(*h, v) : 0;
        uint64_t start = now();
        if (op == 0)
          check(h->app, eidos_ui_scroll(h->app, v.id, v.virtualInfo.offset + 80,
                                        v.sentWidth, v.sentHeight));
        if (op == 1)
          assert(eidos_bench_action(
              1, (double)(size_t)(count * (i % 2 ? .25 : .75))));
        if (op == 2)
          assert(eidos_bench_action(2, (double)first));
        if (op == 3)
          assert(eidos_bench_action(3, i % 2 ? 360 : 240));
        settle(*h);
        auto elapsed = now() - start;
        if (i >= 20)
          samples[i - 20] = elapsed;
        maximum = std::max(maximum, h->nodes.size());
      }
      printf("%s{\"records\":%zu,\"operation\":\"%s\",\"viewport\":[%.0f,%.0f],"
             "\"max_native_views\":%zu,\"raw\":",
             comma ? "," : "", count, names[op], v.sentWidth, v.sentHeight,
             maximum);
      values(samples);
      printf("}");
      comma = true;
      DestroyWindow(h->root);
    }
  printf("],\"drawing\":[");
  comma = false;
  for (size_t count : {100, 1000, 10000}) {
    auto *h = make(1, count);
    auto &canvas = kind(*h, EIDOS_UI_CANVAS);
    uint64_t update[200], paint[200];
    {
      Gdiplus::Bitmap bitmap(800, 600, PixelFormat32bppPARGB);
      Gdiplus::Graphics graphics(&bitmap);
      for (unsigned i = 0; i < 220; i++) {
        auto start = now();
        assert(eidos_bench_action(4, i));
        settle(*h);
        auto elapsed = now() - start;
        if (i >= 20)
          update[i - 20] = elapsed;
        start = now();
        canvas.drawing.paint(graphics, 800, 600);
        graphics.Flush(Gdiplus::FlushIntentionSync);
        elapsed = now() - start;
        if (i >= 20)
          paint[i - 20] = elapsed;
        assert(graphics.GetLastStatus() == Gdiplus::Ok);
      }
    }
    printf("%s{\"groups\":%zu,\"bitmap\":[800,600],\"update_raw\":",
           comma ? "," : "", count);
    values(update);
    printf(",\"raw\":");
    values(paint);
    printf("}");
    comma = true;
    DestroyWindow(h->root);
  }
  puts("]}");
  CoUninitialize();
  return 0;
}
