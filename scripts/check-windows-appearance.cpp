#define wWinMain eidos_application_main
#include EIDOS_WINDOWS_MAIN
#undef wWinMain
#include <cassert>
#include <cstdio>
static EidosHost::Node &find(EidosHost &host, uint32_t kind, const wchar_t *text) {
  for (auto &entry : host.nodes)
    if (entry.second.kind == kind && (!text || readText(entry.second.view) == text)) return entry.second;
  std::abort();
}
int wmain() {
  setvbuf(stdout,nullptr,_IONBF,0);
  assert(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  WNDCLASSW cls{}; cls.lpfnWndProc=windowProc; cls.hInstance=GetModuleHandleW(nullptr); cls.lpszClassName=L"EidosAppearanceTest";
  RegisterClassW(&cls); cls.lpfnWndProc=containerProc; cls.lpszClassName=L"EidosContainer"; RegisterClassW(&cls);
  HWND window=CreateWindowW(L"EidosAppearanceTest",L"Eidos appearance check",WS_OVERLAPPEDWINDOW,0,0,900,720,nullptr,nullptr,cls.hInstance,nullptr);
  assert(window); auto *host=new EidosHost(window,eidos_app_create()); SetWindowLongPtrW(window,GWLP_USERDATA,(LONG_PTR)host);
  ShowWindow(window,SW_SHOWNOACTIVATE); host->layout();
  auto &button=find(*host,EIDOS_UI_BUTTON,L"Add task");
  auto &label=find(*host,EIDOS_UI_TEXT,L"Tasks");
  auto &toggle=find(*host,EIDOS_UI_TOGGLE,L"Show completed");
  auto &input=find(*host,EIDOS_UI_INPUT,L"");

  EidosAppearance style{}; style.mask=255; style.background_rgba=0x224466ff; style.foreground_rgba=0xfefdfcff;
  style.border_rgba=0xff4400ff; style.font_size=22; style.border_width=2; style.corner_radius=8; style.opacity=.75f; style.enabled=1;
  host->appearance(button,style);  host->appearance(label,style); host->appearance(toggle,style); host->appearance(input,style); host->layout();

  assert(button.customFont && (HFONT)SendMessageW(button.view,WM_GETFONT,0,0)==button.customFont);
  SendMessageW(toggle.view,BM_CLICK,0,0);
  assert(SendMessageW(toggle.view,BM_GETCHECK,0,0)==BST_UNCHECKED);
  SendMessageW(toggle.view,BM_CLICK,0,0);
  assert(SendMessageW(toggle.view,BM_GETCHECK,0,0)==BST_CHECKED);
  auto large = measure(host,label.id,-1,-1);
  host->refreshMetrics();
  assert(label.customFont && measure(host,label.id,-1,-1).height == large.height);
  BYTE alpha=0; DWORD flags=0; COLORREF key=0;
  assert(GetLayeredWindowAttributes(button.view,&key,&alpha,&flags)); assert(alpha==191 && (flags&LWA_ALPHA));
  HRGN region=CreateRectRgn(0,0,0,0); assert(GetWindowRgn(button.view,region)!=ERROR); DeleteObject(region);
  HDC labelDC=GetDC(label.view); host->color(label.view,labelDC); assert(GetTextColor(labelDC)==RGB(254,253,252)); ReleaseDC(label.view,labelDC);
  HDC screen=GetDC(button.view), memory=CreateCompatibleDC(screen);
  HBITMAP bitmap=CreateCompatibleBitmap(screen,200,80); HGDIOBJ old=SelectObject(memory,bitmap);
  SendMessageW(button.view,WM_PRINTCLIENT,(WPARAM)memory,PRF_CLIENT);
  assert(GetPixel(memory,12,12)==RGB(34,68,102));
  SelectObject(memory,old); DeleteObject(bitmap); DeleteDC(memory); ReleaseDC(button.view,screen);

  IAccessible *accessible=nullptr; assert(SUCCEEDED(AccessibleObjectFromWindow(button.view,OBJID_CLIENT,IID_IAccessible,(void**)&accessible)));
  VARIANT child{};child.vt=VT_I4;child.lVal=CHILDID_SELF;VARIANT role{};VariantInit(&role);
  assert(SUCCEEDED(accessible->get_accRole(child,&role)));assert(role.vt==VT_I4 && role.lVal==ROLE_SYSTEM_PUSHBUTTON);VariantClear(&role);accessible->Release();

  DWORD before=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
  for(int i=0;i<200;i++){host->appearance(button,{});host->appearance(button,style);}
  DWORD after=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);assert(after<=before+2);

  style.enabled=0;host->appearance(button,style);assert(!IsWindowEnabled(button.view));
  host->appearance(button,{});assert(IsWindowEnabled(button.view));assert(!button.customFont);
  assert((HFONT)SendMessageW(button.view,WM_GETFONT,0,0)==host->font);
  assert(!(GetWindowLongPtrW(button.view,GWL_EXSTYLE)&WS_EX_LAYERED));
  region=CreateRectRgn(0,0,0,0);int regionResult=GetWindowRgn(button.view,region);assert(regionResult==ERROR);DeleteObject(region);
  host->appearance(input,{});assert(GetWindowLongPtrW(input.view,GWL_STYLE)&WS_BORDER);
  DestroyWindow(window);CoUninitialize();
  puts("PASS: Windows native font/colors/border/radius/opacity/enabled/reset, BUTTON accessibility role, rendered pixel, GDI resources");
  return 0;
}
