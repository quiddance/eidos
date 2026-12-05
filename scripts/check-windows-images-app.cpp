#define EIDOS_EXTERNAL_HOST
#include "main.cpp"
#include <cassert>
#include <cstdio>
static HWND find_label(EidosHost *host,const wchar_t *label) {
  for(auto &entry:host->nodes)if(readText(entry.second.view)==label)return entry.second.view;
  std::abort();
}
static void click(EidosHost *host,const wchar_t *label) { SendMessageW(find_label(host,label),BM_CLICK,0,0);assert(eidos_windows_host_drain(host)); }
static void settle(EidosHost *host,unsigned state) {
  ULONGLONG end=GetTickCount64()+5000;
  for(;;) {
    assert(eidos_windows_host_drain(host));MSG message;while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessageW(&message);}
    bool done=host->images->views.size()==2;
    for(auto *view:host->images->views)if(!view->resource||view->resource->state!=state||!(view->sent&(1u<<state)))done=false;
    if(done){assert(eidos_windows_host_drain(host));return;}assert(GetTickCount64()<end);Sleep(1);
  }
}
int main() {
  assert(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)));
  HWND parent=CreateWindowExW(0,L"STATIC",L"Eidos image peer",WS_OVERLAPPED,0,0,640,720,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);assert(parent);
  EidosHost *host=eidos_windows_host_create(parent,eidos_app_create(),nullptr);assert(host);
  assert(eidos_windows_host_resize(host,640,720));settle(host,1);
  auto *one=host->images->views[0],*two=host->images->views[1];assert(one->resource==two->resource&&host->images->resources.size()==1);
  auto identity=one->resource->pixels.data();auto revision=one->revision;auto id=one->resource->id;
  click(host,L"Cover");click(host,L"Stretch");click(host,L"Contain");
  assert(one->resource->pixels.data()==identity&&one->revision==revision&&!host->images->active);
  VARIANT value{};assert(SUCCEEDED(one->provider->GetPropertyValue(UIA_NamePropertyId,&value)));assert(std::wstring(value.bstrVal)==L"Original color study, view 1");VariantClear(&value);
  click(host,L"Decorative images");assert(SUCCEEDED(one->provider->GetPropertyValue(UIA_IsContentElementPropertyId,&value))&&value.boolVal==VARIANT_FALSE);VariantClear(&value);
  click(host,L"Use JPEG");settle(host,1);assert(one->resource->format==2&&one->resource->id!=id);
  click(host,L"Use corrupt PNG");settle(host,2);assert(one->resource->error==1);
  click(host,L"Mount images");assert(host->images->views.empty()&&host->images->resources.empty());
  click(host,L"Use PNG");click(host,L"Mount images");settle(host,1);
  for(unsigned i=0;i<12;i++){click(host,L"Mount images");click(host,L"Mount images");settle(host,1);}assert(host->extensionEvents.empty());
  click(host,L"Mount images");click(host,L"Use JPEG");
  auto pool=host->images;std::unique_lock<std::mutex> blocked(pool->budget);click(host,L"Mount images");assert(pool->active);eidos_windows_host_dispose(host);blocked.unlock();std::weak_ptr<eidos_images::Pool> weak=pool;pool.reset();
  ULONGLONG end=GetTickCount64()+5000;while(!weak.expired()){assert(GetTickCount64()<end);Sleep(1);}DestroyWindow(parent);CoUninitialize();
  puts("PASS real Rust Windows gallery: shared pixels, fit-only reuse, status failure/recovery, UIA, repeated mount, active-decode host close");return 0;
}
