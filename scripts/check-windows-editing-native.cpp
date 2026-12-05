#define NOMINMAX
#include <initguid.h>
#include <oleacc.h>
#include "../backends/windows/editor.h"
#include "../backends/windows/pickers.h"
#include "../backends/windows/divider.h"
#include <cassert>
#include <cstdio>
static std::vector<uint8_t> observed;
static void emit(void*,EidosBytes bytes){observed.assign(bytes.data,bytes.data+bytes.len);}
static void invalidate(void*){}
static LRESULT CALLBACK owner(HWND window,UINT message,WPARAM wparam,LPARAM lparam){if(message==WM_COMMAND&&lparam){if(eidos_editor::notification((HWND)lparam,HIWORD(wparam))||eidos_pickers::notify((HWND)lparam,HIWORD(wparam)))return 0;}if(message==WM_NOTIFY&&lparam){auto*n=(NMHDR*)lparam;if(eidos_editor::notification(n->hwndFrom,n->code)||eidos_pickers::notify(n->hwndFrom,n->code,n))return 0;}return DefWindowProcW(window,message,wparam,lparam);}
static void pump(){MSG message;while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessageW(&message);}}
static DWORD WINAPI watchdog(void*){Sleep(15000);TerminateProcess(GetCurrentProcess(),124);return 0;}
int main(){HANDLE timer=CreateThread(nullptr,0,watchdog,nullptr,0,nullptr);assert(timer);CloseHandle(timer);assert(SUCCEEDED(OleInitialize(nullptr)));WNDCLASSW type{};type.lpfnWndProc=owner;type.hInstance=GetModuleHandleW(nullptr);type.lpszClassName=L"EidosEditingFixture";RegisterClassW(&type);HWND window=CreateWindowW(type.lpszClassName,L"Owned editor fixture",WS_OVERLAPPEDWINDOW,0,0,640,400,nullptr,nullptr,type.hInstance,nullptr);assert(window);
  const std::string text="A\xf0\x9f\x98\x80\nZ";std::vector<uint8_t> props(44+text.size()+16);auto put=eidos_controls::put;put(props.data(),1,8);put(props.data()+20,1,4);put(props.data()+24,3,4);put(props.data()+28,UINT32_MAX,4);put(props.data()+32,UINT32_MAX,4);put(props.data()+36,text.size(),4);put(props.data()+40,1,4);memcpy(props.data()+44,text.data(),text.size());put(props.data()+48+text.size(),1,4);put(props.data()+52+text.size(),1,4);eidos_editor::Document parsed;assert(eidos_editor::parse({props.data(),props.size()},parsed));put(props.data()+20,2,4);parsed={};assert(!eidos_editor::parse({props.data(),props.size()},parsed));put(props.data()+20,1,4);
  const char label[]="Document";EidosNativeView editor;assert(eidos_editor::create(nullptr,window,{(const uint8_t*)label,8},{props.data(),props.size()},{nullptr,emit,invalidate},&editor));SetWindowPos(editor.view,nullptr,0,0,600,300,SWP_NOZORDER);CHARRANGE end{5,5};SendMessageW(editor.view,EM_EXSETSEL,0,(LPARAM)&end);SendMessageW(editor.view,EM_REPLACESEL,TRUE,(LPARAM)L"!");pump();assert(!observed.empty());auto accepted=observed;assert(editor.update(editor.state,{props.data(),props.size()}));eidos_editor::snapshot(*(eidos_editor::Editor*)editor.state);assert(observed==accepted);
  SendMessageW(editor.view,WM_IME_STARTCOMPOSITION,0,0);assert(editor.keyboard_state(editor.state)==EIDOS_KEYBOARD_COMPOSING);SendMessageW(editor.view,WM_IME_ENDCOMPOSITION,0,0);assert(editor.keyboard_state(editor.state)==EIDOS_KEYBOARD_TEXT_INPUT);
  uint64_t revision=2;
  for(const std::string sample : {std::string(),std::string("a\n"),std::string("a\n\n")}) {
    std::vector<uint8_t> wire(44+sample.size());put(wire.data(),revision++,8);put(wire.data()+28,UINT32_MAX,4);put(wire.data()+32,UINT32_MAX,4);put(wire.data()+36,sample.size(),4);memcpy(wire.data()+44,sample.data(),sample.size());
    assert(editor.update(editor.state,{wire.data(),wire.size()}));
    wchar_t textBuffer[32]{};GETTEXTEX request{sizeof(textBuffer),GT_DEFAULT,1200,nullptr,nullptr};LRESULT read=SendMessageW(editor.view,EM_GETTEXTEX,(WPARAM)&request,(LPARAM)textBuffer);assert(read==(LRESULT)sample.size());
    for(size_t i=0;i<sample.size();i++)assert(textBuffer[i]==(sample[i]=='\n'?L'\r':sample[i]));
    CHARRANGE caret{(LONG)sample.size(),(LONG)sample.size()};SendMessageW(editor.view,EM_EXSETSEL,0,(LPARAM)&caret);pump();
    auto*state=(eidos_editor::Editor*)editor.state;assert(state->revision==revision-1);
  }
  eidos_editor::schedule(*(eidos_editor::Editor*)editor.state);editor.dispose(editor.state);DestroyWindow(editor.view);pump();DestroyWindow(window);OleUninitialize();puts("PASS Windows editing native: Unicode bounds, RichEdit native replacement/format snapshot, same-revision ownership, IME message boundary and queued disposal; hardware IME not exercised");return 0;
}
