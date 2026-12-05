#define EIDOS_EXTERNAL_HOST
#include "main.cpp"
#include <cassert>
#include <cstdio>

static EidosHost::Node &find(EidosHost *host, const wchar_t *text) {
  for (auto &entry : host->nodes)
    if ((entry.second.kind == EIDOS_UI_BUTTON || entry.second.kind == EIDOS_UI_TEXT) && readText(entry.second.view) == text)
      return entry.second;
  std::abort();
}
static void resize_host(EidosHost *host, int width, int height) {
  UINT dpi = GetDpiForWindow(host->root);
  eidos_windows_host_resize(host, MulDiv(width, dpi, 96), MulDiv(height, dpi, 96));
  eidos_windows_host_drain(host);
}
int main() {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  assert(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
  HWND parent = CreateWindowExW(0, L"STATIC", L"Layout ordering check",
                               WS_OVERLAPPEDWINDOW, 0, 0, 800, 600, nullptr,
                               nullptr, GetModuleHandleW(nullptr), nullptr);
  assert(parent);
  auto *host = eidos_windows_host_create(parent, eidos_app_create(), nullptr);
  assert(host);
  for (auto &entry : host->nodes) {
    const auto kind = entry.second.kind;
    if (kind == EIDOS_UI_COLUMN || kind == EIDOS_UI_ROW || kind == EIDOS_UI_STACK) {
      const auto size = measure(host, entry.first, -1, -1);
      assert(size.width == 0 && size.height == 0);
    }
  }
  resize_host(host, 640, 480);
  eidos_windows_host_drain(host);
  if (wide(eidos_ui_identifier(host->app)) == L"dev.eidos.layoutlab") {
    auto click = [&](const wchar_t *label) {
      SendMessageW(find(host, label).view, BM_CLICK, 0, 0);
      eidos_windows_host_drain(host);
    };
    auto has = [&](const wchar_t *label) {
      for (auto &entry : host->nodes)
        if (readText(entry.second.view) == label) return true;
      return false;
    };
    HWND retained = find(host, L"Choose card 1").view;
    uint32_t a = find(host, L"Choose card 1").parent;
    uint32_t b = find(host, L"Choose card 2").parent;
    assert(host->lookup(b).frame.x > host->lookup(a).frame.x);
    click(L"Choose card 1");
    click(L"Reverse cards");
    click(L"Add card");
    assert(has(L"Choose card 7") && has(L"Card 1 taps: 1"));
    click(L"Remove last card");
    assert(!has(L"Choose card 7"));
    assert(find(host, L"Choose card 1").view == retained);
    resize_host(host, 360, 700);
    eidos_windows_host_drain(host);
    assert(std::abs(host->lookup(a).frame.x - host->lookup(b).frame.x) < 1);
    assert(host->lookup(a).frame.y != host->lookup(b).frame.y);
    click(L"Wrapping row");
    click(L"Item 1");
    assert(has(L"Item 1 selected."));
    click(L"Stack");
    click(L"Use base button");
    assert(has(L"Base button selected."));
    HWND badge = find(host, L"Overlay badge").view;
    assert(GetWindow(GetParent(badge), GW_CHILD) == badge);
  } else {
  HWND first = find(host, L"First ordinary").view;
  HWND second = find(host, L"Second ordinary").view;
  assert(GetNextDlgTabItem(host->root, first, FALSE) == second);
  assert(GetNextDlgTabItem(host->root, second, TRUE) == first);
  HWND base = find(host, L"Base layer").view;
  HWND top = find(host, L"Top layer").view;
  assert(GetParent(base) == GetParent(top));
  assert(GetWindow(GetParent(top), GW_CHILD) == top);
  assert(ChildWindowFromPoint(GetParent(top), POINT{5, 5}) == top);
  HWND layer1 = find(host, L"Keyed layer 1").view;
  HWND layer3 = find(host, L"Keyed layer 3").view;
  HWND wrapper1 = GetParent(layer1), wrapper3 = GetParent(layer3);
  HWND stack = GetParent(wrapper1);
  assert(GetParent(wrapper3) == stack);
  assert(GetWindow(stack, GW_CHILD) == wrapper3);
  SendMessageW(find(host, L"Reverse layers").view, BM_CLICK, 0, 0);
  eidos_windows_host_drain(host);
  assert(find(host, L"Keyed layer 1").view == layer1);
  assert(find(host, L"Keyed layer 3").view == layer3);
  assert(GetWindow(stack, GW_CHILD) == wrapper1);
  assert(ChildWindowFromPoint(stack, POINT{5, 5}) == wrapper1);
  assert(GetNextDlgTabItem(host->root, first, FALSE) == second);
  resize_host(host, 300, 480);
  eidos_windows_host_drain(host);
  assert(IsWindow(find(host, L"Narrow viewport control").view));
  }
  eidos_windows_host_dispose(host);
  DestroyWindow(parent);
  CoUninitialize();
  puts("PASS: hidden native stack creation/reorder, retained HWNDs, ordinary tab order, responsive mount");
}
