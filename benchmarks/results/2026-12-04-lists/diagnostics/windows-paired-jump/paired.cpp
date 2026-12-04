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
#define main baseline_unused_main
#include "baseline.cpp"
#undef main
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
  printf("[");bool comma=false;
  for(size_t count : {1000,100000,1000000}) {
    WindowsBaseline native;baseline::List<WindowsBaseline> list(native,count);list.layout();auto *h=make(0,count);uint64_t samples[2][200];
    for(unsigned i=0;i<220;i++)for(unsigned pass=0;pass<2;pass++){
      unsigned role=(i+pass)%2;auto start=now();
      if(role==0)list.step(1,i);else{assert(eidos_bench_action(1,(double)(size_t)(count*(i%2?.25:.75))));settle(*h);}
      auto elapsed=now()-start;if(i>=20)samples[role][i-20]=elapsed;
    }
    printf("%s{\"count\":%zu,\"native\":",comma?",":"",count);values(samples[0]);printf(",\"eidos\":");values(samples[1]);printf("}");comma=true;DestroyWindow(h->root);
  }
  printf("]\n");CoUninitialize();return 0;
}
