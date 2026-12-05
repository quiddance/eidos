#define NOMINMAX
#include <initguid.h>
#include <oleacc.h>
#include "../backends/windows/editor.h"
#include <cassert>
#include <cstdio>
static void emit(void*,EidosBytes){}
static void invalidate(void*){}
static DWORD WINAPI watchdog(void*){Sleep(15000);TerminateProcess(GetCurrentProcess(),124);return 0;}
static long foreground(eidos_editor::Editor &e,long start,long end){Microsoft::WRL::ComPtr<ITextRange> range;assert(eidos_editor::range(e,start,end,range));Microsoft::WRL::ComPtr<ITextFont> font;assert(SUCCEEDED(range->GetFont(&font)));long color=0;assert(SUCCEEDED(font->GetForeColor(&color)));return color;}
static void traits(eidos_editor::Editor&e){Microsoft::WRL::ComPtr<ITextRange> r;Microsoft::WRL::ComPtr<ITextFont> f;long value=0;assert(eidos_editor::range(e,5,9,r));assert(SUCCEEDED(r->GetFont(&f)));assert(SUCCEEDED(f->GetBold(&value))&&value==tomTrue);r.Reset();f.Reset();assert(eidos_editor::range(e,10,14,r));assert(SUCCEEDED(r->GetFont(&f)));assert(SUCCEEDED(f->GetItalic(&value))&&value==tomTrue);}
int main(){HANDLE timer=CreateThread(nullptr,0,watchdog,nullptr,0,nullptr);assert(timer);CloseHandle(timer);assert(SUCCEEDED(OleInitialize(nullptr)));HWND parent=CreateWindowW(L"STATIC",L"Owned appearance experiment",WS_OVERLAPPEDWINDOW,0,0,640,220,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);assert(parent);
  const char text[]="AAAA BBBB CCCC";std::vector<uint8_t> wire(44+sizeof(text)-1+32);auto put=eidos_controls::put;put(wire.data(),1,8);put(wire.data()+20,1,4);put(wire.data()+24,3,4);put(wire.data()+28,UINT32_MAX,4);put(wire.data()+32,UINT32_MAX,4);put(wire.data()+36,sizeof(text)-1,4);put(wire.data()+40,2,4);memcpy(wire.data()+44,text,sizeof(text)-1);uint8_t*r=wire.data()+44+sizeof(text)-1;put(r,5,4);put(r+4,9,4);put(r+8,17,4);put(r+12,0x000000ff,4);put(r+16,10,4);put(r+20,14,4);put(r+24,18,4);put(r+28,0x0000ffff,4);
  EidosNativeView native;const char label[]="Document";assert(eidos_editor::create(nullptr,parent,{(const uint8_t*)label,8},{wire.data(),wire.size()},{nullptr,emit,invalidate},&native));SetWindowPos(native.view,nullptr,0,0,600,180,SWP_NOZORDER);auto&e=*(eidos_editor::Editor*)native.state;
  LOGFONTW desc{};desc.lfHeight=-28;desc.lfQuality=NONANTIALIASED_QUALITY;wcscpy_s(desc.lfFaceName,L"Courier New");HFONT font=CreateFontIndirectW(&desc);assert(font);
  CHARRANGE before{},after{};SendMessageW(native.view,EM_EXGETSEL,0,(LPARAM)&before);auto semantic=e.last;LRESULT undoBefore=SendMessageW(native.view,EM_CANUNDO,0,0);
  eidos_editor::appearance(e,font,RGB(240,240,240));assert(e.background==RGB(240,240,240));assert(foreground(e,0,4)==tomAutoColor);assert(foreground(e,5,9)==RGB(0,0,0));assert(foreground(e,10,14)==RGB(0,0,255));
  traits(e);eidos_editor::snapshot(e);assert(e.last==semantic);SendMessageW(native.view,EM_EXGETSEL,0,(LPARAM)&after);assert(before.cpMin==after.cpMin&&before.cpMax==after.cpMax);assert(SendMessageW(native.view,EM_CANUNDO,0,0)==undoBefore);
  // Exercise real undo across a presentation-only font change.
  CHARRANGE end{14,14};SendMessageW(native.view,EM_EXSETSEL,0,(LPARAM)&end);SendMessageW(native.view,EM_REPLACESEL,TRUE,(LPARAM)L"Z");assert(SendMessageW(native.view,EM_CANUNDO,0,0));
  LOGFONTW undoFontDescription=desc;undoFontDescription.lfHeight=-30;HFONT undoFont=CreateFontIndirectW(&undoFontDescription);assert(undoFont);eidos_editor::appearance(e,undoFont,RGB(230,230,230));LRESULT undone=SendMessageW(native.view,EM_UNDO,0,0);printf("undo native result=%lld\n",(long long)undone);fflush(stdout);assert(undone);wchar_t restored[64]{};GetWindowTextW(native.view,restored,64);bool restoredExactly=wcscmp(restored,L"AAAA BBBB CCCC")==0;printf("undo restored exact=%d\n",restoredExactly);fflush(stdout);assert(restoredExactly);traits(e);
  puts("PASS Windows editor presentation undo: native edit survives font change and undoes exactly");fflush(stdout);
  DeleteObject(undoFont);SendMessageW(native.view,EM_EXSETSEL,0,(LPARAM)&before);eidos_editor::snapshot(e);assert(e.last==semantic);
  SendMessageW(native.view,WM_IME_STARTCOMPOSITION,0,0);desc.lfHeight=-32;HFONT larger=CreateFontIndirectW(&desc);assert(larger);eidos_editor::appearance(e,larger,RGB(240,240,240));assert(e.composing&&e.fontPending);SendMessageW(native.view,WM_IME_ENDCOMPOSITION,0,0);assert(!e.composing&&!e.fontPending);
  puts("PASS Windows editor appearance: background/font preserve explicit colors, traits, semantic snapshot, selection and undo availability; IME boundary simulated");fflush(stdout);
  native.dispose(native.state);DestroyWindow(native.view);DestroyWindow(parent);DeleteObject(font);DeleteObject(larger);OleUninitialize();return 0;
}
