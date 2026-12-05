#pragma once
#include "controls.h"
#include <windowsx.h>
namespace eidos_divider {
struct Divider { EidosNativeView native;uint64_t revision=0;uint32_t axis=0,collapsed=0;double first=0,second=0,origin=0;POINT start{};bool dragging=false; };
inline eidos_controls::Control &control(Divider&d){return **(std::shared_ptr<eidos_controls::Control>*)d.native.state;}
inline void cancel(Divider&d){d.dragging=false;if(GetCapture()==d.native.view)ReleaseCapture();}
inline void send(Divider&d,double value){
  auto&c=control(d);value=std::clamp(value,0.,1.);
  if(d.collapsed&&value==c.value&&eidos_controls::enabled(d.native.view)){uint8_t bytes[16];uint64_t bits;memcpy(&bits,&value,8);eidos_controls::put(bytes,d.revision,8);eidos_controls::put(bytes+8,bits,8);c.callbacks.emit(c.callbacks.context,{bytes,sizeof(bytes)});}
  else eidos_controls::emit_slider(c,value);
}
inline void move(Divider&d,POINT screen){if(!d.dragging||!eidos_controls::enabled(d.native.view)){cancel(d);return;}RECT parent{};GetClientRect(GetParent(d.native.view),&parent);double scale=GetDpiForWindow(d.native.view)/96.;double span=(d.axis?parent.bottom:parent.right)/scale-8-d.first-d.second;if(span<=0)return;double delta=(d.axis?screen.y-d.start.y:screen.x-d.start.x)/scale;send(d,(d.origin+delta-d.first)/span);}
inline LRESULT CALLBACK subclass(HWND view,UINT message,WPARAM wparam,LPARAM lparam,UINT_PTR,DWORD_PTR context){auto&d=*(Divider*)context;
  if(message==WM_SETCURSOR){SetCursor(LoadCursorW(nullptr,d.axis?IDC_SIZENS:IDC_SIZEWE));return TRUE;}
  if(message==WM_LBUTTONDOWN&&eidos_controls::enabled(view)){POINT origin{};MapWindowPoints(view,GetParent(view),&origin,1);d.origin=(d.axis?origin.y:origin.x)/(GetDpiForWindow(view)/96.);GetCursorPos(&d.start);d.dragging=true;SetCapture(view);SetFocus(view);return 0;}
  if(message==WM_MOUSEMOVE&&d.dragging){POINT point{};GetCursorPos(&point);move(d,point);return 0;}
  if(message==WM_LBUTTONUP&&d.dragging){POINT point{};GetCursorPos(&point);move(d,point);cancel(d);return 0;}
  if(message==WM_CAPTURECHANGED||message==WM_CANCELMODE||(message==WM_ENABLE&&!wparam)||(message==WM_SHOWWINDOW&&!wparam))cancel(d);
  if(message==WM_KEYDOWN){double value=control(d).value;if(wparam==VK_HOME)value=0;else if(wparam==VK_END)value=1;else if(wparam==(d.axis?VK_UP:VK_LEFT))value-=.01;else if(wparam==(d.axis?VK_DOWN:VK_RIGHT))value+=.01;else return DefSubclassProc(view,message,wparam,lparam);send(d,value);return 0;}
  if(message==WM_PAINT){PAINTSTRUCT paint{};HDC dc=BeginPaint(view,&paint);RECT bounds{};GetClientRect(view,&bounds);FillRect(dc,&bounds,GetSysColorBrush(COLOR_BTNFACE));if(GetFocus()==view)DrawFocusRect(dc,&bounds);EndPaint(view,&paint);return 0;}
  return DefSubclassProc(view,message,wparam,lparam);
}
inline bool update(void*context,EidosBytes bytes){auto&d=*(Divider*)context;eidos_controls::Reader r(bytes);uint64_t revision=r.integer(8);uint32_t axis=(uint32_t)r.integer(4),collapsed=(uint32_t)r.integer(4);double position=r.number(),first=r.number(),second=r.number();if(!r.done()||!revision||axis>1||collapsed>2||!std::isfinite(position)||position<0||position>1||!std::isfinite(first)||!std::isfinite(second)||first<0||second<0)return false;if(d.revision&&d.revision!=revision)cancel(d);d.revision=revision;d.axis=axis;d.collapsed=collapsed;d.first=first;d.second=second;
  uint8_t props[40]{};eidos_controls::put(props,revision,8);double values[]={0,1,position,0};for(unsigned i=0;i<4;i++){uint64_t bits;memcpy(&bits,&values[i],8);eidos_controls::put(props+8+8*i,bits,8);}bool accepted=d.native.update(d.native.state,{props,sizeof(props)});InvalidateRect(d.native.view,nullptr,TRUE);return accepted;
}
inline EidosUiSize measure(void*context,float width,float height){auto&d=*(Divider*)context;return{width>=0?width:(d.axis?24.f:8.f),height>=0?height:(d.axis?8.f:24.f)};}
inline void dispose(void*context){auto*d=(Divider*)context;cancel(*d);RemoveWindowSubclass(d->native.view,subclass,93);d->native.dispose(d->native.state);delete d;}
inline bool create(void*,HWND parent,EidosBytes label,EidosBytes props,EidosNativeCallbacks callbacks,EidosNativeView*out){auto d=std::make_unique<Divider>();uint8_t initial[40]{};eidos_controls::put(initial,1,8);double one=1;uint64_t bits;memcpy(&bits,&one,8);eidos_controls::put(initial+16,bits,8);if(!eidos_controls::create(eidos_controls::Kind::Slider,parent,label,{initial,sizeof(initial)},callbacks,&d->native))return false;if(!update(d.get(),props)){d->native.dispose(d->native.state);DestroyWindow(d->native.view);return false;}SetWindowSubclass(d->native.view,subclass,93,(DWORD_PTR)d.get());*out={d->native.view,d.get(),update,measure,dispose};d.release();return true;}
}
