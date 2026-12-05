#define EIDOS_EXTERNAL_HOST
#define EIDOS_HOST_EXPORTS
#include "host.h"
static bool fail_native_initialization;
namespace Gdiplus {
static Status WINAPI fixtureGdiplusStartup(ULONG_PTR *token,const GdiplusStartupInput *input,GdiplusStartupOutput *output) {
  return fail_native_initialization ? GenericError : GdiplusStartup(token,input,output);
}
}
#define GdiplusStartup fixtureGdiplusStartup
#include "main.cpp"
#undef GdiplusStartup
#include <cassert>
#include <cstdio>
#include "windows-fixture-watchdog.h"
static void events() {
  MSG message;
  for(unsigned i=0;i<500 && PeekMessageW(&message,nullptr,0,0,PM_REMOVE);++i) {
    TranslateMessage(&message); DispatchMessageW(&message);
  }
}
static HWND named(EidosHost *host,const wchar_t *name) {
  for(auto &entry:host->nodes) if(readText(entry.second.view)==name) return entry.second.view;
  return nullptr;
}
static void click(EidosHost *host,const wchar_t *name) {
  HWND widget=named(host,name); assert(widget); SendMessageW(widget,BM_CLICK,0,0); events();
}
static HWND makeWindow() {
  registerHostClasses();
  WNDCLASSW cls{}; cls.lpfnWndProc=windowProc; cls.hInstance=GetModuleHandleW(nullptr); cls.lpszClassName=L"EidosPresentationFixture";
  RegisterClassW(&cls);
  HWND window=CreateWindowW(cls.lpszClassName,L"Owned Eidos fixture",WS_OVERLAPPEDWINDOW,0,0,600,800,nullptr,nullptr,cls.hInstance,nullptr);
  assert(window);
  auto *host=new EidosHost(window,eidos_app_create());
  SetWindowLongPtrW(window,GWLP_USERDATA,(LONG_PTR)host); registerApplicationWindow(window,false);
  ShowWindow(window,SW_SHOW); SetForegroundWindow(window); events();
  ULONGLONG deadline=GetTickCount64()+3000;
  while((GetForegroundWindow()!=window || GetActiveWindow()!=window) && GetTickCount64()<deadline) {
    events(); Sleep(1);
  }
  return window;
}
static void CALLBACK dialogAnswer(HWND window,UINT,UINT_PTR timer,DWORD) {
  auto *host=applicationHost(window); if(!host || !host->services->active_prompt) return;
  KillTimer(window,timer); SendMessageW(host->services->active_prompt,TDM_CLICK_BUTTON,IDOK,0);
}
static bool popup_seen;
static void CALLBACK menuCancel(HWND window,UINT,UINT_PTR timer,DWORD) {
  auto *host=applicationHost(window); if(!host || !host->menus || !host->menus->tracking) return;
  KillTimer(window,timer); popup_seen=true; EndMenu();
}
int main(int argc,char **argv) {
  assert(argc==2 && SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)));
  assert(!strcmp(argv[1],"windows") || !strcmp(argv[1],"menus") || !strcmp(argv[1],"dialogs"));
  OwnedFixtureWatchdog watchdog;
  HWND window=makeWindow(); auto *host=applicationHost(window); assert(host);
  if(GetForegroundWindow()!=window || GetActiveWindow()!=window) {
    DestroyWindow(window); puts("BLOCKED: owned activation refused"); CoUninitialize(); return 2;
  }
  if(!strcmp(argv[1],"windows")) {
    click(host,L"Open window"); assert(eidos_windows::Manager::get().windows.size()==2);
    HWND child=nullptr; for(auto &entry:eidos_windows::Manager::get().windows) if(entry.first!=window) child=entry.first;
    assert(child); auto *childHost=applicationHost(child); assert(childHost);
    for(unsigned i=0;i<500 && !named(host,L"Children: [Open]");++i) events();
    assert(named(host,L"Children: [Open]"));
    click(host,L"Increment shared count"); assert(named(host,L"Shared count: 1") && named(childHost,L"Shared count: 1"));
    click(host,L"Close this window"); host=nullptr;
    assert(!IsWindow(window) && IsWindow(child) && eidos_windows::Manager::get().windows.size()==1);
    click(childHost,L"Increment shared count"); assert(named(childHost,L"Shared count: 2"));
    click(childHost,L"Open child and close this window"); childHost=nullptr;
    assert(!IsWindow(child) && eidos_windows::Manager::get().windows.size()==1);
    HWND survivor=eidos_windows::Manager::get().windows.begin()->first;
    auto *survivorHost=applicationHost(survivor); assert(named(survivorHost,L"Shared count: 2"));
    click(survivorHost,L"Close this window"); survivorHost=nullptr;
    assert(!IsWindow(survivor) && eidos_windows::Manager::get().windows.empty());
    HWND failureWindow=makeWindow(); auto *failureHost=applicationHost(failureWindow);
    fail_native_initialization=true;
    click(failureHost,L"Open window");
    fail_native_initialization=false;
    assert(eidos_windows::Manager::get().windows.size()==1);
    assert(named(failureHost,L"Children: [Failed(Failed)]"));
    click(failureHost,L"Open window");
    assert(eidos_windows::Manager::get().windows.size()==2);
    assert(named(failureHost,L"Children: [Open]"));
    HWND recovered=nullptr;
    for(auto &entry:eidos_windows::Manager::get().windows) if(entry.first!=failureWindow) recovered=entry.first;
    assert(recovered && applicationHost(recovered));
    click(applicationHost(recovered),L"Close this window");
    assert(eidos_windows::Manager::get().windows.size()==1);
    DestroyWindow(failureWindow); failureHost=nullptr; events();
    assert(eidos_windows::Manager::get().windows.empty());
    puts("PASS Windows Window Lab: real Rust open, shared signals, opener close, independent survivor and close");
  } else if(!strcmp(argv[1],"menus")) {
    assert(host->menus && GetMenu(window));
    HMENU submenu=GetSubMenu(GetMenu(window),0); assert(submenu);
    SendMessageW(window,WM_MENUCOMMAND,0,(LPARAM)submenu); events();
    assert(named(host,L"Action count: 1"));
    auto serial=host->menus->menus.at(host->menus->barId)->actionSerial;
    click(host,L"Checked option");
    assert(host->menus->menus.at(host->menus->barId)->actionSerial==serial);
    submenu=GetSubMenu(GetMenu(window),0);
    SendMessageW(window,WM_MENUCOMMAND,0,(LPARAM)submenu); events(); assert(named(host,L"Action count: 2"));
    SetTimer(window,7,20,menuCancel); click(host,L"Show anchored menu");
    assert(popup_seen && !host->menus->tracking);
    submenu=GetSubMenu(GetMenu(window),0);
    SendMessageW(window,WM_MENUCOMMAND,0,(LPARAM)submenu);
    eidos_windows_host_dispose(host); host=nullptr; events();
    assert(!IsWindow(window));
    puts("PASS Windows Menu Lab: native menu-command routing, reactive model serial, owned popup dismissal and queued close");
  } else {
    SetTimer(window,8,20,dialogAnswer); click(host,L"Show confirmation");
    assert(named(host,L"Status: Confirmed"));
    SetTimer(window,8,20,dialogAnswer); click(host,L"Show alert");
    assert(named(host,L"Status: Alert dismissed")); DestroyWindow(window); host=nullptr;
    puts("PASS Windows Dialog Lab: real Rust confirmation and alert with native button injection");
  }
  eidos_windows_shutdown(); CoUninitialize(); return 0;
}
