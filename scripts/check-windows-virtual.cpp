#define wWinMain eidos_application_main
#include EIDOS_WINDOWS_MAIN
#undef wWinMain
#include <cassert>
#include <cstdio>
static EidosHost::Node &find(EidosHost &h, uint32_t kind,
                             const wchar_t *text = nullptr) {
  for (auto &entry : h.nodes)
    if (entry.second.kind == kind &&
        (!text || readText(entry.second.view) == text))
      return entry.second;
  std::abort();
}
static void settle(EidosHost &h) {
  for (int i = 0; i < 64; i++) {
    h.flush();
    if (!h.pending)
      break;
    h.pump();
  }
  MSG msg;
  while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
    if (msg.message != WM_QUIT) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }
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
int wmain() {
  _set_error_mode(_OUT_TO_STDERR);
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  WNDCLASSW cls{};
  cls.hInstance = GetModuleHandleW(nullptr);
  cls.lpfnWndProc = windowProc;
  cls.lpszClassName = L"EidosCheck";
  RegisterClassW(&cls);
  cls.lpfnWndProc = containerProc;
  cls.lpszClassName = L"EidosContainer";
  RegisterClassW(&cls);
  HWND window =
      CreateWindowW(L"EidosCheck", L"Virtual check", WS_OVERLAPPEDWINDOW, 0, 0,
                    600, 1000, nullptr, nullptr, cls.hInstance, nullptr);
  assert(window);
  auto *h = new EidosHost(window, eidos_app_create());
  SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)h);
  ShowWindow(window, SW_SHOWNOACTIVATE);
  settle(*h);
  auto &v = find(*h, EIDOS_UI_VIRTUAL_LIST);
  SetWindowTextW(find(*h, EIDOS_UI_INPUT, L"100000").view, L"1000000");
  SendMessageW(find(*h, EIDOS_UI_BUTTON, L"Apply count").view, BM_CLICK, 0, 0);
  settle(*h);
  assert(v.virtualInfo.item_count == 1000000);
  SetWindowTextW(find(*h, EIDOS_UI_INPUT, L"99999").view, L"500000");
  SendMessageW(find(*h, EIDOS_UI_BUTTON, L"Jump").view, BM_CLICK, 0, 0);
  settle(*h);
  assert(anchor(*h, v) == 500000 && h->nodes.size() < 500);
  SCROLLINFO info{sizeof(info), SIF_RANGE};
  GetScrollInfo(v.view, SB_VERT, &info);
  assert(info.nMax <= 1000000);
  SendMessageW(find(*h, EIDOS_UI_TOGGLE, L"Narrow viewport (240 points)").view,
               BM_CLICK, 0, 0);
  settle(*h);
  assert(anchor(*h, v) == 500000);
  RECT client;
  GetClientRect(v.view, &client);
  assert(std::abs(v.sentWidth -
                  client.right / (GetDpiForWindow(window) / 96.f)) < .1);
  double previous = v.virtualInfo.offset;
  auto &descendant = find(*h, EIDOS_UI_TEXT);
  SetFocus(descendant.view);
  HWND target = descendant.view;
  for (auto &entry : h->nodes)
    if (entry.second.parent == (int32_t)v.id) {
      target = entry.second.view;
      break;
    }
  SendMessageW(target, WM_MOUSEWHEEL, MAKEWPARAM(0, (WORD)-60), 0);
  settle(*h);
  assert(v.virtualInfo.offset > previous &&
         v.virtualInfo.offset - previous < 150);
  SetFocus(v.view);
  SendMessageW(v.view, WM_KEYDOWN, VK_HOME, 0);
  settle(*h);
  assert(anchor(*h, v) == 0);
  SendMessageW(v.view, WM_KEYDOWN, VK_END, 0);
  settle(*h);
  assert(anchor(*h, v) > 999900 && h->nodes.size() < 500);
  DestroyWindow(window);
  CoUninitialize();
  puts("PASS: Windows million variable rows, bounded HWNDs/scrollbar, "
       "jump/resize anchor, actual gutter, logical wheel/end");
}
