#pragma once
#include "controls.h"
#include <commdlg.h>
#include <oleacc.h>
#include <wrl/client.h>
#pragma comment(lib,"comdlg32.lib")
namespace eidos_pickers {
constexpr wchar_t Property[]=L"EidosNativePicker";
constexpr UINT Present=WM_APP+92;
inline std::atomic<UINT_PTR> nextToken{1};
struct Picker { UINT_PTR token=nextToken.fetch_add(1); HWND view=nullptr,dialog=nullptr,calendarOwner=nullptr; EidosNativeCallbacks callbacks{};uint64_t revision=0;uint32_t kind=0,value=0;SYSTEMTIME date{},minimum{},maximum{};bool updating=false,alive=true;};
using Owner=std::shared_ptr<Picker>;
inline Owner get(HWND view){auto*p=(Owner*)GetPropW(view,Property);return p?*p:Owner{};}
inline bool validDate(const SYSTEMTIME&s){if(s.wYear<1601||s.wYear>9999||s.wMonth<1||s.wMonth>12)return false;static const unsigned days[]={31,28,31,30,31,30,31,31,30,31,30,31};unsigned n=days[s.wMonth-1];if(s.wMonth==2&&s.wYear%4==0&&(s.wYear%100!=0||s.wYear%400==0))n++;return s.wDay>=1&&s.wDay<=n;}
inline uint32_t key(const SYSTEMTIME&s){return s.wYear*10000u+s.wMonth*100u+s.wDay;}
inline void emit(Picker&p){if(!p.alive||p.updating||!eidos_controls::enabled(p.view))return;uint8_t bytes[20];eidos_controls::put(bytes,p.revision,8);if(p.kind==0){eidos_controls::put(bytes+8,p.date.wYear,4);eidos_controls::put(bytes+12,p.date.wMonth,4);eidos_controls::put(bytes+16,p.date.wDay,4);}else eidos_controls::put(bytes+8,p.value,4);p.callbacks.emit(p.callbacks.context,{bytes,p.kind==0?20u:12u});}
inline UINT_PTR CALLBACK colorHook(HWND dialog,UINT message,WPARAM,LPARAM lparam){if(message==WM_INITDIALOG){auto*choose=(CHOOSECOLORW*)lparam;auto*p=(Picker*)choose->lCustData;p->dialog=dialog;if(!p->alive)PostMessageW(dialog,WM_CLOSE,0,0);}return 0;}
inline void present(const Owner&p){
  HWND top=GetAncestor(p->view,GA_ROOT);if(!p->alive||p->dialog||!eidos_controls::enabled(p->view)||!IsWindowVisible(p->view)||GetForegroundWindow()!=top||GetPropW(top,L"EidosPresentationLease"))return;
  if(!SetPropW(top,L"EidosPresentationLease",p.get()))return;
  uint64_t revision=p->revision;
  COLORREF custom[16]{};CHOOSECOLORW choose{sizeof(choose)};choose.hwndOwner=top;choose.rgbResult=RGB(p->value>>24,(p->value>>16)&255,(p->value>>8)&255);choose.lpCustColors=custom;choose.Flags=CC_FULLOPEN|CC_RGBINIT|CC_ENABLEHOOK;choose.lCustData=(LPARAM)p.get();choose.lpfnHook=colorHook;
  BOOL accepted=ChooseColorW(&choose);p->dialog=nullptr;
  bool sameOwner=GetPropW(top,L"EidosPresentationLease")==p.get();if(sameOwner)RemovePropW(top,L"EidosPresentationLease");
  if(accepted&&p->alive&&sameOwner&&p->revision==revision&&IsWindow(p->view)){p->value=((uint32_t)GetRValue(choose.rgbResult)<<24)|((uint32_t)GetGValue(choose.rgbResult)<<16)|((uint32_t)GetBValue(choose.rgbResult)<<8)|255;emit(*p);}
}
inline void releaseCalendar(Picker&);
inline void closeCalendar(Picker&p){if(p.kind==0){SendMessageW(p.view,DTM_CLOSEMONTHCAL,0,0);releaseCalendar(p);}}
inline LRESULT CALLBACK subclass(HWND view,UINT message,WPARAM wparam,LPARAM lparam,UINT_PTR,DWORD_PTR){auto p=get(view);if(!p)return DefSubclassProc(view,message,wparam,lparam);if(message==Present){if(wparam!=p->token)return 0;present(p);return 0;}if((message==WM_ENABLE&&!wparam)||(message==WM_SHOWWINDOW&&!wparam)){if(p->dialog)PostMessageW(p->dialog,WM_CLOSE,0,0);closeCalendar(*p);}return DefSubclassProc(view,message,wparam,lparam);}
inline bool update(void*context,EidosBytes bytes){auto p=*(Owner*)context;eidos_controls::Reader r(bytes);uint64_t revision=r.integer(8);uint32_t values[9]{};size_t count=p->kind==0?9:p->kind==1?3:1;for(size_t i=0;i<count;i++)values[i]=(uint32_t)r.integer(4);if(!r.done()||!revision)return false;
  SYSTEMTIME date{},min{},max{};
  if(p->kind==0){SYSTEMTIME*dates[]={&date,&min,&max};for(size_t i=0;i<3;i++){if(values[i*3]>9999||values[i*3+1]>12||values[i*3+2]>31)return false;dates[i]->wYear=(WORD)values[i*3];dates[i]->wMonth=(WORD)values[i*3+1];dates[i]->wDay=(WORD)values[i*3+2];if(!validDate(*dates[i]))return false;}if(key(min)>key(date)||key(date)>key(max))return false;}
  else if(p->kind==1){if(values[0]>=1440||values[1]>values[0]||values[0]>values[2]||values[2]>=1440)return false;date.wYear=min.wYear=max.wYear=2000;date.wMonth=min.wMonth=max.wMonth=1;date.wDay=min.wDay=max.wDay=1;date.wHour=values[0]/60;date.wMinute=values[0]%60;min.wHour=values[1]/60;min.wMinute=values[1]%60;max.wHour=values[2]/60;max.wMinute=values[2]%60;}
  else if((values[0]&255)!=255)return false;
  if(p->revision==revision)return true;if(p->dialog)PostMessageW(p->dialog,WM_CLOSE,0,0);p->updating=true;p->revision=revision;p->value=values[0];p->date=date;p->minimum=min;p->maximum=max;
  if(p->kind<2){SYSTEMTIME limits[]={min,max};SendMessageW(p->view,DTM_SETRANGE,GDTR_MIN|GDTR_MAX,(LPARAM)limits);SendMessageW(p->view,DTM_SETSYSTEMTIME,GDT_VALID,(LPARAM)&date);}p->updating=false;return true;
}
inline void releaseCalendar(Picker&p){if(p.calendarOwner&&GetPropW(p.calendarOwner,L"EidosPresentationLease")==&p)RemovePropW(p.calendarOwner,L"EidosPresentationLease");p.calendarOwner=nullptr;}
inline bool notify(HWND view,UINT code,const NMHDR*header=nullptr){auto p=get(view);if(!p)return false;
  if(code==DTN_CLOSEUP){releaseCalendar(*p);return true;}
  if(code==DTN_DROPDOWN){HWND owner=GetAncestor(view,GA_ROOT);if(GetPropW(owner,L"EidosPresentationLease")||!SetPropW(owner,L"EidosPresentationLease",p.get()))SendMessageW(view,DTM_CLOSEMONTHCAL,0,0);else p->calendarOwner=owner;return true;}
  if(p->updating)return true;
  if(p->kind==2&&code==BN_CLICKED)PostMessageW(view,Present,p->token,0);
  if(p->kind<2&&code==DTN_DATETIMECHANGE&&header){
    auto*change=(const NMDATETIMECHANGE*)header;
    SYSTEMTIME value=p->date;
    bool changed=false;
    if(change->dwFlags==GDT_VALID){
      if(p->kind==0 && validDate(change->st)){
        value=change->st;
        if(key(value)<key(p->minimum))value=p->minimum;
        if(key(value)>key(p->maximum))value=p->maximum;
        changed=key(value)!=key(p->date);
      }else if(p->kind==1 && change->st.wHour<24 && change->st.wMinute<60){
        uint32_t min=p->minimum.wHour*60+p->minimum.wMinute,max=p->maximum.wHour*60+p->maximum.wMinute;
        uint32_t minutes=std::clamp(uint32_t(change->st.wHour*60+change->st.wMinute),min,max);
        changed=minutes!=p->value;p->value=minutes;
        value.wHour=(WORD)(minutes/60);value.wMinute=(WORD)(minutes%60);value.wSecond=0;value.wMilliseconds=0;
      }
    }
    p->date=value;p->updating=true;
    SendMessageW(view,DTM_SETSYSTEMTIME,GDT_VALID,(LPARAM)&value);
    p->updating=false;
    if(changed)emit(*p);
  }
  return true;
}
inline EidosUiSize measure(void*,float width,float height){return{width>=0?width:180,height>=0?height:30};}
inline void dispose(void*context){auto*owned=(Owner*)context;auto p=*owned;p->alive=false;closeCalendar(*p);if(p->dialog)PostMessageW(p->dialog,WM_CLOSE,0,0);RemoveWindowSubclass(p->view,subclass,92);RemovePropW(p->view,Property);delete owned;}
inline bool create(uint32_t kind,HWND parent,EidosBytes label,EidosBytes props,EidosNativeCallbacks callbacks,EidosNativeView*out){INITCOMMONCONTROLSEX classes{sizeof(classes),ICC_DATE_CLASSES};if(!InitCommonControlsEx(&classes))return false;eidos_controls::Reader r(label);auto name=r.text(label.len,1048576,false);if(!r.done())return false;auto p=std::make_shared<Picker>();p->kind=kind;p->callbacks=callbacks;
  p->view=CreateWindowExW(0,kind==2?L"BUTTON":DATETIMEPICK_CLASSW,name.c_str(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|(kind==0?DTS_SHORTDATEFORMAT:kind==1?DTS_TIMEFORMAT:BS_PUSHBUTTON),0,0,0,0,parent,nullptr,GetModuleHandleW(nullptr),nullptr);if(!p->view)return false;
  Microsoft::WRL::ComPtr<IAccPropServices> accessibility;
  if(SUCCEEDED(CoCreateInstance(CLSID_AccPropServices,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&accessibility))))
    accessibility->SetHwndPropStr(p->view,OBJID_CLIENT,CHILDID_SELF,PROPID_ACC_NAME,name.c_str());
  if(kind==1)SendMessageW(p->view,DTM_SETFORMATW,0,(LPARAM)L"HH:mm");auto owned=std::make_unique<Owner>(p);if(!update(owned.get(),props)){DestroyWindow(p->view);return false;}SetPropW(p->view,Property,owned.get());SetWindowSubclass(p->view,subclass,92,0);*out={p->view,owned.release(),update,measure,dispose};return true;
}
inline bool date(void*,HWND p,EidosBytes l,EidosBytes b,EidosNativeCallbacks c,EidosNativeView*o){return create(0,p,l,b,c,o);}
inline bool time(void*,HWND p,EidosBytes l,EidosBytes b,EidosNativeCallbacks c,EidosNativeView*o){return create(1,p,l,b,c,o);}
inline bool color(void*,HWND p,EidosBytes l,EidosBytes b,EidosNativeCallbacks c,EidosNativeView*o){return create(2,p,l,b,c,o);}
}
