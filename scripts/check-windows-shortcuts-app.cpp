#define EIDOS_EXTERNAL_HOST
#define eidos_ui_shortcut fixture_shortcut_bridge
#include "main.cpp"
#undef eidos_ui_shortcut
#include <cassert>
#include <cstdio>
extern "C" int32_t eidos_ui_shortcut(EidosUi *, EidosBytes);
static EidosHost *close_on_delivery, *close_on_query;
extern "C" int32_t fixture_shortcut_bridge(EidosUi *app, EidosBytes bytes) {
  if (close_on_delivery) { auto *host=close_on_delivery; close_on_delivery=nullptr; eidos_windows_host_dispose(host); return 1; }
  return eidos_ui_shortcut(app,bytes);
}
static uint32_t query_close(void *) {
  auto *host=close_on_query; close_on_query=nullptr; eidos_windows_host_dispose(host); return EIDOS_KEYBOARD_NAVIGATION;
}
static HWND named(EidosHost *host, const wchar_t *label) {
  for (auto &entry:host->nodes) if (readText(entry.second.view)==label) return entry.second.view;
  return nullptr;
}
static void events() { MSG message; for (unsigned i=0;i<200 && PeekMessageW(&message,nullptr,0,0,PM_REMOVE);++i) DispatchMessageW(&message); }
static void settle(EidosHost *host) { events(); assert(eidos_windows_host_drain(host)); events(); }
static void click(EidosHost *host,const wchar_t *label) { HWND target=named(host,label); assert(target); SendMessageW(target,BM_CLICK,0,0); settle(host); }
static bool key(EidosHost *host,UINT vk,bool control=true,bool shift=false,bool alt=false,bool repeat=false) {
  BYTE previous[256],state[256]{}; assert(GetKeyboardState(previous));
  state[VK_CONTROL]=control?128:0; state[VK_SHIFT]=shift?128:0; state[VK_MENU]=alt?128:0;
  assert(SetKeyboardState(state));
  MSG message{}; message.hwnd=GetFocus(); message.message=WM_KEYDOWN; message.wParam=vk;
  message.lParam=1|(static_cast<LPARAM>(MapVirtualKeyExW(vk,MAPVK_VK_TO_VSC,GetKeyboardLayout(0)))<<16)|(repeat?(1LL<<30):0);
  bool handled=eidos_windows_host_preprocess_message(host,&message)!=0;
  assert(SetKeyboardState(previous)); return handled;
}
static EidosHost *create(HWND window) {
  auto *host=eidos_windows_host_create(window,eidos_app_create(),nullptr);
  if (!host) { fprintf(stderr,"Host: %s\n",eidos_windows_host_error()); std::abort(); }
  assert(host->shortcuts); assert(eidos_windows_host_resize(host,560,1000)); settle(host); return host;
}
int main() {
  assert(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)));
  HWND window=CreateWindowExW(0,L"STATIC",L"Shortcut fixture",WS_OVERLAPPEDWINDOW,0,0,560,1000,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr); assert(window);
  auto *host=create(window); assert(!key(host,'K'));
  ShowWindow(window,SW_SHOW); SetForegroundWindow(window); settle(host);
  if (GetForegroundWindow()!=window || GetActiveWindow()!=window) { eidos_windows_host_dispose(host); DestroyWindow(window); puts("BLOCKED: owned activation refused"); return 2; }
  click(host,L"Focus root target"); assert(key(host,'K')); settle(host); assert(named(host,L"Root actions: 1"));
  assert(key(host,'K',true,false,false,true)); settle(host); assert(named(host,L"Root actions: 2"));
  SHORT comma=VkKeyScanExW(L',',GetKeyboardLayout(0)); assert(comma != -1);
  assert(key(host,LOBYTE(comma))); settle(host); assert(named(host,L"Comma actions: 1"));
  assert(!key(host,'K',true,false,true));
  click(host,L"Focus root editor"); assert(!key(host,'K'));
  click(host,L"Allow shortcut in text input"); click(host,L"Focus root editor"); assert(key(host,'K')); settle(host); assert(named(host,L"Root actions: 3"));
  SendMessageW(GetFocus(),WM_IME_STARTCOMPOSITION,0,0); assert(!key(host,'K'));
  SendMessageW(GetFocus(),WM_IME_ENDCOMPOSITION,0,0);
  assert(key(host,'K')); click(host,L"Use L instead of K"); settle(host); assert(named(host,L"Root actions: 3"));
  assert(!key(host,'K')); assert(key(host,'L')); settle(host); assert(named(host,L"Root actions: 4"));
  click(host,L"Focus nested editor"); assert(key(host,'K')); settle(host); assert(named(host,L"Nested actions: 1"));
  assert(key(host,VK_ESCAPE,false)); settle(host); assert(!named(host,L"Nested actions: 1"));
  click(host,L"Focus root target"); HWND origin=GetFocus(); EnableWindow(GetParent(origin),FALSE); assert(!key(host,'L')); EnableWindow(GetParent(origin),TRUE);
  HWND sibling=CreateWindowExW(0,L"BUTTON",L"Outside host",WS_CHILD|WS_VISIBLE|WS_TABSTOP,0,0,50,20,window,nullptr,GetModuleHandleW(nullptr),nullptr);
  SetFocus(sibling); assert(!key(host,'L')); DestroyWindow(sibling);
  click(host,L"Focus root target");
  for (unsigned i=0;i<64;i++) assert(key(host,'L',true,false,false,true));
  assert(!key(host,'L')); host->shortcuts->pending.clear();
  assert(key(host,'L'));
  auto *focused=host->shortcuts->owner(GetFocus()); assert(focused && focused->parent >= 0);
  eidos_shortcuts::Binding nearer{};
  for (const auto &entry:host->shortcuts->bindings) if (entry.second.key=='l') nearer=entry.second;
  assert(nearer.id); nearer.id=0xfffffffe; nearer.scope=static_cast<uint32_t>(focused->parent);
  host->shortcuts->bindings.emplace(nearer.id,nearer); settle(host); assert(named(host,L"Root actions: 4"));
  host->shortcuts->bindings.erase(nearer.id);
  auto coordinator=host->shortcuts; auto *node=coordinator->owner(GetFocus()); assert(node);
  node->kind=EIDOS_UI_EXTENSION; node->native.keyboard_state=query_close;
  close_on_query=host; assert(!key(host,'L')); assert(!close_on_query && !coordinator->host); events();
  host=create(window); click(host,L"Focus root target"); close_on_delivery=host; assert(key(host,'K')); events(); assert(!close_on_delivery);
  DestroyWindow(window); CoUninitialize();
  puts("PASS Windows Keyboard Lab: host-local preprocessing, repeats, scopes, editing, injected IME boundaries, stale rebind, disabled ancestor, wrong host, query-close and bridge-close");
}
