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
  // Native measurement ignores height probes but must track text/font/width.
  auto &label = find(*h, EIDOS_UI_TEXT);
  auto originalText = readText(label.view);
  auto originalAppearance = label.appearance;
  auto first = measure(h, label.id, 120, -1);
  auto repeated = measure(h, label.id, 120, 0);
  assert(first.width == repeated.width && first.height == repeated.height);
  SetWindowTextW(label.view,
                 L"A longer wrapped label with enough words to occupy several "
                 L"lines and verify text invalidation.");
  assert(!label.measurementValid);
  auto narrow = measure(h, label.id, 60, -1);
  auto wide = measure(h, label.id, 300, -1);
  assert(narrow.height > wide.height);
  EidosAppearance larger = originalAppearance;
  larger.mask |= 1u << 3;
  larger.font_size = 32;
  h->appearance(label, larger);
  assert(!label.measurementValid);
  auto large = measure(h, label.id, 300, -1);
  assert(large.height > wide.height);
  h->refreshMetrics();
  assert(!label.measurementValid);
  assert(h->textMeasures.empty() && h->textMeasureBytes == 0);
  SetWindowTextW(label.view, originalText.c_str());
  h->appearance(label, originalAppearance);

  // Destroy a native subtree once, retaining Node resources through callbacks.
  EidosCommand parent{};
  parent.id = 10000000;
  parent.parent = -1;
  parent.kind = EIDOS_UI_COLUMN;
  h->create(parent);
  EidosCommand child = parent;
  child.id++;
  child.parent = parent.id;
  child.kind = EIDOS_UI_TEXT;
  h->create(child);
  SetWindowTextW(h->lookup(child.id).view, L"A cached native text measurement");
  auto originalSize = measure(h, child.id, 150, -1);
  size_t cachedEntries = h->textMeasures.size();
  HWND parentView = h->lookup(parent.id).view;
  HWND childView = h->lookup(child.id).view;
  EidosCommand removals[]{child, parent};
  h->remove(removals, 2);
  assert(!IsWindow(parentView) && !IsWindow(childView));
  assert(!h->nodes.count(parent.id) && !h->nodes.count(child.id));
  h->create(parent);
  h->create(child);
  auto &replacement = h->lookup(child.id);
  auto *stableNode = &replacement;
  h->nodes.rehash(h->nodes.bucket_count() * 4);
  assert(&h->lookup(child.id) == stableNode);
  assert((EidosHost::Node *)GetWindowLongPtrW(replacement.view,
                                              GWLP_USERDATA) == stableNode);
  SendMessageW(replacement.view, WM_NULL, 0, 0);
  SetWindowTextW(replacement.view, L"A cached native text measurement");
  auto replacementSize = measure(h, child.id, 150, -1);
  assert(originalSize.width == replacementSize.width &&
         originalSize.height == replacementSize.height);
  assert(h->textMeasures.size() == cachedEntries);
  auto cached = h->textMeasures.end();
  for (auto it = h->textMeasures.begin(); it != h->textMeasures.end(); ++it)
    if (std::get<0>(it->first) == L"A cached native text measurement")
      cached = it;
  assert(cached != h->textMeasures.end());
  auto oldKey = cached->first;
  SendMessageW(window, WM_FONTCHANGE, 0, 0);
  assert(!replacement.measurementValid && !h->textMeasures.count(oldKey));
  for (unsigned i = 0; i < 150; i++) {
    auto text = L"Distinct native measurement " + std::to_wstring(i);
    SetWindowTextW(replacement.view, text.c_str());
    measure(h, child.id, 150, -1);
    assert(h->textMeasures.size() <= 128 && h->textMeasureBytes <= 65536);
  }
  for (unsigned i = 0; i < 12; i++) {
    auto text = std::wstring(4000, L'x') + std::to_wstring(i);
    SetWindowTextW(replacement.view, text.c_str());
    measure(h, child.id, 150, -1);
    assert(h->textMeasures.size() <= 128 && h->textMeasureBytes <= 65536);
  }
  cachedEntries = h->textMeasures.size();
  SetWindowTextW(replacement.view, std::wstring(35000, L'x').c_str());
  measure(h, child.id, 150, -1);
  assert(h->textMeasures.size() == cachedEntries);
  h->remove(removals, 2);
  DestroyWindow(window);
  CoUninitialize();
  puts("PASS: Windows million variable rows, bounded HWNDs/scrollbar, "
       "jump/resize anchor, actual gutter, logical wheel/end");
}
