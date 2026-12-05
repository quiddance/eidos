#pragma once
#include "controls.h"
#include <richedit.h>
#include <richole.h>
#include <tom.h>
#include <imm.h>
#include <stdexcept>
#include <wrl/client.h>
namespace eidos_editor {
using Microsoft::WRL::ComPtr;
constexpr wchar_t Property[] = L"EidosRichEditor";
constexpr UINT Snapshot = WM_APP + 91;
struct Run { uint32_t start, end, flags, rgba; };
struct Document { uint64_t revision=0; uint32_t flags=0,start=0,end=0,markedStart=UINT32_MAX,markedEnd=UINT32_MAX; std::wstring text; std::vector<Run> runs; };
inline bool boundary(const std::wstring &s,uint32_t n) { return n<=s.size() && !(n && n<s.size() && s[n]>=0xdc00 && s[n]<=0xdfff && s[n-1]>=0xd800 && s[n-1]<=0xdbff); }
inline bool parse(EidosBytes bytes,Document &d) {
  eidos_controls::Reader r(bytes);d.revision=r.integer(8);auto serial=r.integer(8);d.flags=(uint32_t)r.integer(4);d.start=(uint32_t)r.integer(4);d.end=(uint32_t)r.integer(4);d.markedStart=(uint32_t)r.integer(4);d.markedEnd=(uint32_t)r.integer(4);auto length=r.integer(4),count=r.integer(4);
  d.text=r.text((size_t)length,1048576,false);
  if(d.text.find(L'\r')!=std::wstring::npos||!r.valid||!d.revision||serial||d.flags>1||count>4096||d.start>d.end||!boundary(d.text,d.start)||!boundary(d.text,d.end))return false;
  if((d.markedStart!=UINT32_MAX||d.markedEnd!=UINT32_MAX) && (d.markedStart>d.markedEnd||!boundary(d.text,d.markedStart)||!boundary(d.text,d.markedEnd)))return false;
  uint32_t end=0;
  for(uint64_t i=0;i<count;i++){Run run{(uint32_t)r.integer(4),(uint32_t)r.integer(4),(uint32_t)r.integer(4),(uint32_t)r.integer(4)};if(!r.valid||run.start<end||run.start>=run.end||run.flags>31||(!(run.flags&16)&&run.rgba)||!boundary(d.text,run.start)||!boundary(d.text,run.end))return false;d.runs.push_back(run);end=run.end;}
  return r.done();
}
inline std::atomic<UINT_PTR> nextToken{1};
struct Editor { UINT_PTR token=nextToken.fetch_add(1); HWND view=nullptr; EidosNativeCallbacks callbacks{}; ComPtr<ITextDocument> document; uint64_t revision=0,serial=0; bool updating=false,posted=false,composing=false; LONG compositionStart=0; std::vector<uint8_t> last,stable; std::vector<Run> readonlyRuns; LOGFONTW baseFont{}; bool hasBaseFont=false,fontPending=false; COLORREF background=CLR_INVALID; };
inline void applyFont(Editor &e) {
  if(!e.fontPending||e.composing)return;
  CHARFORMAT2W format{};format.cbSize=sizeof(format);format.dwMask=CFM_FACE|CFM_SIZE;
  wcsncpy_s(format.szFaceName,e.baseFont.lfFaceName,_TRUNCATE);
  format.yHeight=MulDiv(std::abs(e.baseFont.lfHeight),1440,GetDpiForWindow(e.view));
  bool updating=e.updating;e.updating=true;
  LONG ignored=0;HRESULT suspended=e.document->Undo(tomSuspend,&ignored);
  if(FAILED(suspended)){e.updating=updating;throw std::runtime_error("RichEdit undo suspension failed");}
  LRESULT current=SendMessageW(e.view,EM_SETCHARFORMAT,SCF_ALL|SCF_NOKBUPDATE,(LPARAM)&format);
  LRESULT defaults=SendMessageW(e.view,EM_SETCHARFORMAT,SCF_DEFAULT|SCF_NOKBUPDATE,(LPARAM)&format);
  if(SUCCEEDED(suspended))e.document->Undo(tomResume,&ignored);
  e.updating=updating;
  if(!current||!defaults)throw std::runtime_error("RichEdit font presentation failed");
  e.fontPending=false;
}
inline void appearance(Editor &e,HFONT font,COLORREF background) {
  if(e.background!=background){SendMessageW(e.view,EM_SETBKGNDCOLOR,FALSE,background);e.background=background;}
  LOGFONTW description{};
  if(!GetObjectW(font,sizeof(description),&description))throw std::runtime_error("RichEdit font unavailable");
  if(!e.hasBaseFont||e.baseFont.lfHeight!=description.lfHeight||wcscmp(e.baseFont.lfFaceName,description.lfFaceName)){
    e.baseFont=description;e.hasBaseFont=true;e.fontPending=true;
  }
  applyFont(e);
}
inline void schedule(Editor &e){if(!e.updating&&!e.posted)e.posted=PostMessageW(e.view,Snapshot,e.token,0)!=FALSE;}
inline bool range(Editor&e,LONG start,LONG end,ComPtr<ITextRange>&out){return SUCCEEDED(e.document->Range(start,end,&out));}
inline bool update(void*, EidosBytes);
inline void rollback(Editor &e) {
  if(e.stable.empty())return;
  auto saved=e.stable;auto serial=e.serial;e.revision=0;
  update(&e,{saved.data(),saved.size()});e.serial=serial;
  MessageBeep(MB_ICONWARNING);
}
inline void snapshot(Editor &e){
  e.posted=false;if(e.updating)return;
  GETTEXTLENGTHEX lengthRequest{GTL_NUMCHARS|GTL_PRECISE,1200};LRESULT length=SendMessageW(e.view,EM_GETTEXTLENGTHEX,(WPARAM)&lengthRequest,0);
  if(length<0){rollback(e);return;}if(length>1048576){rollback(e);return;}
  std::wstring text((size_t)length+1,L'\0');GETTEXTEX request{(DWORD)(text.size()*sizeof(wchar_t)),GT_DEFAULT,1200,nullptr,nullptr};LRESULT copied=SendMessageW(e.view,EM_GETTEXTEX,(WPARAM)&request,(LPARAM)text.data());if(copied<0||copied>length){rollback(e);return;}text.resize((size_t)copied);
  // RichEdit uses one CR per paragraph; preserve offsets while exposing LF.
  for(auto &ch:text)if(ch==L'\r')ch=L'\n';
  int count=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text.data(),(int)text.size(),nullptr,0,nullptr,nullptr);if(count<0||(count==0&&!text.empty())){rollback(e);return;}
  std::string utf8((size_t)count,'\0');if(count)WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text.data(),(int)text.size(),utf8.data(),count,nullptr,nullptr);
  CHARRANGE selection{};SendMessageW(e.view,EM_EXGETSEL,0,(LPARAM)&selection);
  if(selection.cpMin<0||selection.cpMax<selection.cpMin||!boundary(text,selection.cpMin)||!boundary(text,selection.cpMax)){rollback(e);return;}
  std::vector<Run> runs;
  for(LONG at=0;at<(LONG)text.size();){
    ComPtr<ITextRange> part;if(!range(e,at,at,part)){rollback(e);return;}LONG moved=0,end=0;
    if(FAILED(part->MoveEnd(tomCharFormat,1,&moved))||FAILED(part->GetEnd(&end))||end<=at){rollback(e);return;}
    end=std::min(end,(LONG)text.size());part->SetRange(at,end);ComPtr<ITextFont> font;if(FAILED(part->GetFont(&font))){rollback(e);return;}
    Run run{(uint32_t)at,(uint32_t)end,0,0};LONG value=0;
    if(SUCCEEDED(font->GetBold(&value))&&value==tomTrue)run.flags|=1;
    if(SUCCEEDED(font->GetItalic(&value))&&value==tomTrue)run.flags|=2;
    if(SUCCEEDED(font->GetUnderline(&value))&&value>0)run.flags|=4;
    if(SUCCEEDED(font->GetStrikeThrough(&value))&&value==tomTrue)run.flags|=8;
    if(SUCCEEDED(font->GetForeColor(&value))&&value!=tomAutoColor&&value>=0){run.flags|=16;run.rgba=((uint32_t)GetRValue(value)<<24)|((uint32_t)GetGValue(value)<<16)|((uint32_t)GetBValue(value)<<8)|255;}
    if(run.flags){if(!runs.empty()&&runs.back().end==run.start&&runs.back().flags==run.flags&&runs.back().rgba==run.rgba)runs.back().end=run.end;else runs.push_back(run);}if(runs.size()>4096){rollback(e);return;}at=end;
  }
  if(GetWindowLongPtrW(e.view,GWL_STYLE)&ES_READONLY)runs=e.readonlyRuns;
  uint32_t markedStart=UINT32_MAX,markedEnd=UINT32_MAX;
  if(e.composing){HIMC im=ImmGetContext(e.view);LONG bytes=im?ImmGetCompositionStringW(im,GCS_COMPSTR,nullptr,0):0;if(im)ImmReleaseContext(e.view,im);LONG end=e.compositionStart+std::max(0L,bytes)/(LONG)sizeof(wchar_t);if(e.compositionStart>=0&&end<=(LONG)text.size()&&boundary(text,e.compositionStart)&&boundary(text,end)){markedStart=e.compositionStart;markedEnd=end;}}
  size_t size=44+utf8.size()+16*runs.size();if(size>1048576){rollback(e);return;}
  std::vector<uint8_t> wire(size);auto put=eidos_controls::put;put(wire.data(),e.revision,8);put(wire.data()+16,(GetWindowLongPtrW(e.view,GWL_STYLE)&ES_READONLY)?1:0,4);put(wire.data()+20,selection.cpMin,4);put(wire.data()+24,selection.cpMax,4);put(wire.data()+28,markedStart,4);put(wire.data()+32,markedEnd,4);put(wire.data()+36,utf8.size(),4);put(wire.data()+40,runs.size(),4);memcpy(wire.data()+44,utf8.data(),utf8.size());
  for(size_t i=0;i<runs.size();i++){uint8_t*p=wire.data()+44+utf8.size()+i*16;put(p,runs[i].start,4);put(p+4,runs[i].end,4);put(p+8,runs[i].flags,4);put(p+12,runs[i].rgba,4);}
  if(wire==e.last)return;e.last=wire;if(markedStart==UINT32_MAX)e.stable=wire;put(wire.data()+8,++e.serial,8);e.callbacks.emit(e.callbacks.context,{wire.data(),wire.size()});
}
inline LRESULT CALLBACK subclass(HWND view,UINT message,WPARAM wparam,LPARAM lparam,UINT_PTR,DWORD_PTR context){
  auto *e=(Editor*)context;
  if(message==Snapshot){if(wparam!=e->token)return 0;try{snapshot(*e);}catch(...){try{rollback(*e);}catch(...){MessageBeep(MB_ICONERROR);}}return 0;}
  if(message==WM_IME_STARTCOMPOSITION){CHARRANGE selection{};SendMessageW(view,EM_EXGETSEL,0,(LPARAM)&selection);e->compositionStart=selection.cpMin;e->composing=true;}
  if(message==WM_IME_ENDCOMPOSITION)e->composing=false;
  LRESULT result=DefSubclassProc(view,message,wparam,lparam);
  if(message==WM_IME_ENDCOMPOSITION)try{applyFont(*e);}catch(...){MessageBeep(MB_ICONERROR);}
  if(message==WM_IME_STARTCOMPOSITION||message==WM_IME_COMPOSITION||message==WM_IME_ENDCOMPOSITION||message==WM_KEYUP||message==WM_LBUTTONUP)schedule(*e);
  return result;
}
inline bool notification(HWND view,UINT code){auto*e=(Editor*)GetPropW(view,Property);if(!e)return false;if(code==EN_CHANGE||code==EN_SELCHANGE)schedule(*e);return true;}
inline bool update(void*context,EidosBytes bytes){
  auto&e=*(Editor*)context;
  if(bytes.data && bytes.len>=44 && bytes.len<=1048576) { uint64_t revision=0;for(unsigned i=0;i<8;i++)revision|=uint64_t(bytes.data[i])<<(i*8);if(revision&&revision==e.revision)return true; }
  Document d;if(!parse(bytes,d))return false;if(d.revision==e.revision)return true;e.updating=true;
  if(e.composing){HIMC im=ImmGetContext(e.view);if(im){ImmNotifyIME(im,NI_COMPOSITIONSTR,CPS_CANCEL,0);ImmReleaseContext(e.view,im);}e.composing=false;}
  ComPtr<ITextRange> all;if(!range(e,0,tomForward,all)){e.updating=false;return false;}
  GETTEXTLENGTHEX lengthRequest{GTL_NUMCHARS|GTL_PRECISE,1200};
  LRESULT oldLength=SendMessageW(e.view,EM_GETTEXTLENGTHEX,(WPARAM)&lengthRequest,0);
  if(oldLength<0||oldLength>1048576){e.updating=false;return false;}
  std::wstring old((size_t)oldLength+1,L'\0');GETTEXTEX textRequest{(DWORD)(old.size()*sizeof(wchar_t)),GT_DEFAULT,1200,nullptr,nullptr};
  LRESULT read=SendMessageW(e.view,EM_GETTEXTEX,(WPARAM)&textRequest,(LPARAM)old.data());if(read<0||read>oldLength){e.updating=false;return false;}old.resize((size_t)read);for(auto&ch:old)if(ch==L'\r')ch=L'\n';
  Document previous;bool stylesChanged=true;
  if(!e.last.empty()&&parse({e.last.data(),e.last.size()},previous)) stylesChanged=previous.runs.size()!=d.runs.size()||(!d.runs.empty()&&memcmp(previous.runs.data(),d.runs.data(),d.runs.size()*sizeof(Run)));
  e.document->BeginEditCollection();
  if(old!=d.text){std::wstring native=d.text;for(auto&ch:native)if(ch==L'\n')ch=L'\r';BSTR value=SysAllocStringLen(native.data(),(UINT)native.size());all->SetText(value);SysFreeString(value);}
  if(old!=d.text||stylesChanged){
  ComPtr<ITextFont> font;all->GetFont(&font);
  if(font){font->SetBold(tomFalse);font->SetItalic(tomFalse);font->SetUnderline(tomNone);font->SetStrikeThrough(tomFalse);font->SetForeColor(tomAutoColor);}
  for(const auto&run:d.runs){ComPtr<ITextRange> part;if(!range(e,run.start,run.end,part))continue;ComPtr<ITextFont> f;part->GetFont(&f);if(!f)continue;f->SetBold(run.flags&1?tomTrue:tomFalse);f->SetItalic(run.flags&2?tomTrue:tomFalse);f->SetUnderline(run.flags&4?tomSingle:tomNone);f->SetStrikeThrough(run.flags&8?tomTrue:tomFalse);f->SetForeColor(run.flags&16?RGB(run.rgba>>24,(run.rgba>>16)&255,(run.rgba>>8)&255):tomAutoColor);}
  }
  CHARRANGE selection{(LONG)d.start,(LONG)d.end};SendMessageW(e.view,EM_EXSETSEL,0,(LPARAM)&selection);SendMessageW(e.view,EM_SETREADONLY,d.flags&1,0);
  e.readonlyRuns=(d.flags&1)?d.runs:std::vector<Run>{};
  e.document->EndEditCollection();e.revision=d.revision;e.serial=0;e.last.assign(bytes.data,bytes.data+bytes.len);e.stable=e.last;e.updating=false;return true;
}
inline EidosUiSize measure(void*,float width,float height){return{width>=0?width:240,height>=0?height:140};}
inline bool focus(void*context){auto&e=*(Editor*)context;return SetFocus(e.view)!=nullptr||GetFocus()==e.view;}
inline uint32_t keyboard(void*context){return ((Editor*)context)->composing?EIDOS_KEYBOARD_COMPOSING:EIDOS_KEYBOARD_TEXT_INPUT;}
inline void dispose(void*context){auto*e=(Editor*)context;RemoveWindowSubclass(e->view,subclass,91);RemovePropW(e->view,Property);delete e;}
inline bool create(void*,HWND parent,EidosBytes label,EidosBytes props,EidosNativeCallbacks callbacks,EidosNativeView*out){
  static HMODULE module=LoadLibraryW(L"Msftedit.dll");if(!module)return false;
  eidos_controls::Reader reader(label);auto title=reader.text(label.len,1048576,false);if(!reader.done())return false;
  auto e=std::make_unique<Editor>();e->callbacks=callbacks;e->view=CreateWindowExW(WS_EX_CLIENTEDGE,MSFTEDIT_CLASS,L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_VSCROLL|ES_MULTILINE|ES_AUTOVSCROLL|ES_WANTRETURN,0,0,0,0,parent,nullptr,GetModuleHandleW(nullptr),nullptr);if(!e->view)return false;
  ComPtr<IRichEditOle> ole;SendMessageW(e->view,EM_GETOLEINTERFACE,0,(LPARAM)ole.GetAddressOf());
  if(!ole||FAILED(ole.As(&e->document))){DestroyWindow(e->view);return false;}
  ComPtr<IAccPropServices> accessibility;
  if(SUCCEEDED(CoCreateInstance(CLSID_AccPropServices,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&accessibility)))) accessibility->SetHwndPropStr(e->view,OBJID_CLIENT,CHILDID_SELF,PROPID_ACC_NAME,title.c_str());
  SendMessageW(e->view,EM_EXLIMITTEXT,0,1048576);SendMessageW(e->view,EM_SETEVENTMASK,0,ENM_CHANGE|ENM_SELCHANGE);
  if(!update(e.get(),props)){DestroyWindow(e->view);return false;}
  SetPropW(e->view,Property,e.get());SetWindowSubclass(e->view,subclass,91,(DWORD_PTR)e.get());
  *out={e->view,e.get(),update,measure,dispose,focus,keyboard};e.release();return true;
}
}
