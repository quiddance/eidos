#include "images.h"
#include <cassert>
#include <fstream>
#include <cstdio>
using namespace eidos_images;
static bool ready(HWND, UINT_PTR) { return true; }
static unsigned observations, invalidations;
static void observed(void *, EidosBytes bytes) { assert(bytes.len==28);observations++; }
static void invalidated(void *) { invalidations++; }
static void wait_ready(const std::shared_ptr<Pool> &pool,uint32_t id) {
  ULONGLONG end=GetTickCount64()+5000;
  do { pool->drain(); if(pool->resources.at(id)->state)return;assert(GetTickCount64()<end);Sleep(1); } while(true);
}
static std::vector<uint8_t> oriented(const std::vector<uint8_t> &jpeg,unsigned orientation) {
  std::vector<uint8_t> bytes{255,216,255,225,0,34,'E','x','i','f',0,0,'I','I',42,0,8,0,0,0,1,0,18,1,3,0,1,0,0,0,0,0,0,0,0,0,0,0};
  bytes[30]=(uint8_t)orientation;bytes.insert(bytes.end(),jpeg.begin()+2,jpeg.end());return bytes;
}
static void upload(Pool &pool,uint32_t id,uint32_t format,EidosBytes bytes) { EidosCommand c{};c.op=EIDOS_IMAGE_REGISTER;c.index=1;c.id=id;c.kind=format;c.text=bytes;pool.capture(c); }
static void release(Pool &pool,uint32_t id) { EidosCommand c{};c.op=EIDOS_IMAGE_RELEASE;c.id=id;pool.capture(c); }
static std::vector<uint8_t> properties(uint32_t id,uint64_t revision,unsigned fit) {
  std::vector<uint8_t> bytes(24);put(bytes.data(),id,4);put(bytes.data()+4,revision,8);put(bytes.data()+12,fit,4);put(bytes.data()+16,1,4);return bytes;
}
static void check_paint() {
  BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=60;info.bmiHeader.biHeight=-60;
  info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
  void *bits=nullptr;HDC dc=CreateCompatibleDC(nullptr);assert(dc);
  HBITMAP bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);assert(bitmap&&bits);
  HGDIOBJ previous=SelectObject(dc,bitmap);
  View view;view.resource=std::make_shared<Resource>();auto &r=*view.resource;
  r.width=80;r.height=40;r.state=1;r.pixels.resize(80*40*4);
  for(unsigned y=0;y<40;y++)for(unsigned x=0;x<80;x++) {
    auto *pixel=r.pixels.data()+(y*80+x)*4;pixel[0]=x>=60?255:0;pixel[1]=x>=20&&x<60?255:0;pixel[2]=x<20?255:0;pixel[3]=255;
  }
  RECT rect{0,0,60,60};const auto *identity=r.pixels.data();
  view.fit=0;paint(view,dc,rect);
  assert(GetPixel(dc,30,5)==GetSysColor(COLOR_WINDOW));
  assert(GetPixel(dc,5,30)==RGB(255,0,0)&&GetPixel(dc,30,30)==RGB(0,255,0)&&GetPixel(dc,55,30)==RGB(0,0,255));
  assert(GetPixel(dc,30,55)==GetSysColor(COLOR_WINDOW));
  view.fit=1;paint(view,dc,rect);
  assert(GetPixel(dc,5,5)==RGB(0,255,0)&&GetPixel(dc,55,55)==RGB(0,255,0));
  view.fit=2;paint(view,dc,rect);
  assert(GetPixel(dc,5,5)==RGB(255,0,0)&&GetPixel(dc,30,30)==RGB(0,255,0)&&GetPixel(dc,55,55)==RGB(0,0,255));
  assert(r.pixels.data()==identity);SelectObject(dc,previous);DeleteObject(bitmap);DeleteDC(dc);
}
int main(int argc,char **argv) {
  ULONG_PTR graphics=0;Gdiplus::GdiplusStartupInput startup;assert(Gdiplus::GdiplusStartup(&graphics,&startup,nullptr)==Gdiplus::Ok);
  check_paint();
  assert(argc==2);std::ifstream input(argv[1],std::ios::binary);assert(input);std::vector<uint8_t> jpeg{std::istreambuf_iterator<char>(input),{}};
  assert(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)));
  auto pool=std::make_shared<Pool>(nullptr,0,ready);std::vector<uint8_t> base;unsigned width=0,height=0;
  for(unsigned turn=1;turn<=8;turn++) {
    auto bytes=oriented(jpeg,turn);upload(*pool,turn,2,{bytes.data(),bytes.size()});wait_ready(pool,turn);auto r=pool->resources.at(turn);assert(r->state==1);
    if(turn==1){base=r->pixels;width=r->width;height=r->height;}
    assert(r->width==(turn>=5?height:width)&&r->height==(turn>=5?width:height));
    for(unsigned y=0;y<height;y++)for(unsigned x=0;x<width;x++) {
      unsigned dx=x,dy=y;
      switch(turn){case 2:dx=width-1-x;break;case 3:dx=width-1-x;dy=height-1-y;break;case 4:dy=height-1-y;break;case 5:dx=y;dy=x;break;case 6:dx=height-1-y;dy=x;break;case 7:dx=height-1-y;dy=width-1-x;break;case 8:dx=y;dy=width-1-x;break;}
      assert(!std::memcmp(base.data()+(size_t(y)*width+x)*4,r->pixels.data()+(size_t(dy)*r->width+dx)*4,4));
    }
    release(*pool,turn);
  }
  HWND parent=CreateWindowExW(0,L"STATIC",L"Eidos image peer",WS_OVERLAPPED,0,0,200,200,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);assert(parent);
  upload(*pool,20,2,{jpeg.data(),jpeg.size()});auto props=properties(20,1,0);EidosNativeView one{},two{};
  assert(create(pool.get(),parent,{}, {props.data(),props.size()},{nullptr,observed,invalidated},&one));
  assert(create(pool.get(),parent,{}, {props.data(),props.size()},{nullptr,observed,invalidated},&two));
  wait_ready(pool,20);auto r=pool->resources.at(20);auto identity=r->pixels.data();unsigned count=observations;size_t decoded=pool->decoded;
  for(unsigned fit=0;fit<3;fit++){props=properties(20,1,fit);assert(one.update(one.state,{props.data(),props.size()}));pool->drain();}
  assert(identity==r->pixels.data()&&observations==count&&pool->decoded==decoded);
  auto *view=static_cast<View *>(one.state);VARIANT value{};assert(SUCCEEDED(view->provider->GetPropertyValue(UIA_ControlTypePropertyId,&value))&&value.lVal==UIA_ImageControlTypeId);VariantClear(&value);
  assert(SUCCEEDED(view->provider->GetPropertyValue(UIA_IsContentElementPropertyId,&value))&&value.boolVal==VARIANT_FALSE);VariantClear(&value);
  one.dispose(one.state);DestroyWindow(one.view);assert(pool->resources.count(20));two.dispose(two.state);DestroyWindow(two.view);r.reset();release(*pool,20);assert(!pool->encoded&&!pool->decoded);
  uint8_t invalid[]{255,216,0,0};upload(*pool,21,2,{invalid,sizeof invalid});wait_ready(pool,21);assert(pool->resources.at(21)->error==1&&!pool->decoded);release(*pool,21);
  uint8_t large[]{137,80,78,71,13,10,26,10,0,0,0,13,'I','H','D','R',0,0,32,1,0,0,0,1};upload(*pool,22,1,{large,sizeof large});wait_ready(pool,22);assert(pool->resources.at(22)->error==3&&!pool->decoded);release(*pool,22);
  upload(*pool,23,2,{jpeg.data(),jpeg.size()});std::unique_lock<std::mutex> blocked(pool->budget);pool->drain();assert(pool->active);pool->close();blocked.unlock();std::weak_ptr<Pool> weak=pool;pool.reset();
  ULONGLONG end=GetTickCount64()+5000;while(!weak.expired()){assert(GetTickCount64()<end);Sleep(1);}DestroyWindow(parent);CoUninitialize();Gdiplus::GdiplusShutdown(graphics);
  puts("PASS Windows image snapshots: EXIF1-8, shared resource/fit reuse, bounds, UIA, actual GDI+ contain/cover/stretch output, close during active decode");return 0;
}
