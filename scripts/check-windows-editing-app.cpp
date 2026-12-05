#define EIDOS_EXTERNAL_HOST
#ifndef EIDOS_WINDOWS_MAIN
#define EIDOS_WINDOWS_MAIN "main.cpp"
#endif
#include EIDOS_WINDOWS_MAIN
#include <cassert>
#include <cstdio>
static void events(){MSG m;while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}}
static HWND named(EidosHost*h,const wchar_t*text){for(auto&entry:h->nodes){HWND view=entry.second.view;int n=GetWindowTextLengthW(view);std::wstring value(n+1,L'\0');GetWindowTextW(view,value.data(),n+1);value.resize(n);if(value==text)return view;}return nullptr;}
static void waitLabel(EidosHost*h,const wchar_t*text){ULONGLONG end=GetTickCount64()+2000;while(!named(h,text)&&GetTickCount64()<end){events();Sleep(1);}assert(named(h,text));}
static void click(EidosHost*h,const wchar_t*text){HWND view=named(h,text);assert(view);SendMessageW(view,BM_CLICK,0,0);events();}
static DWORD WINAPI watchdog(void*){Sleep(15000);TerminateProcess(GetCurrentProcess(),124);return 0;}
static void stage(const char *name){fprintf(stderr,"stage: %s last_error=%lu\n",name,GetLastError());fflush(stderr);}
int main(int argc,char**argv){
  stage("main entered");assert(argc==2);
  HANDLE timer=CreateThread(nullptr,0,watchdog,nullptr,0,nullptr);assert(timer);CloseHandle(timer);
  HRESULT initialized=OleInitialize(nullptr);fprintf(stderr,"OleInitialize=%08lx\n",(unsigned long)initialized);fflush(stderr);assert(SUCCEEDED(initialized));
  registerHostClasses();
  WNDCLASSW registered{};assert(GetClassInfoW(GetModuleHandleW(nullptr),L"EidosContainer",&registered));
  stage("host classes registered");
  WNDCLASSW cls{};cls.lpfnWndProc=windowProc;cls.hInstance=GetModuleHandleW(nullptr);cls.lpszClassName=L"EidosEditingAppFixture";
  assert(RegisterClassW(&cls));
  HWND window=CreateWindowW(cls.lpszClassName,L"Owned editing fixture",WS_OVERLAPPEDWINDOW,0,0,700,900,nullptr,nullptr,cls.hInstance,nullptr);
  stage("owned window created");assert(window);
  stage("before Rust create");EidosUi *app=eidos_app_create();stage("after Rust create");assert(app);
  EidosHost *h=nullptr;
  try {stage("before host construction");h=new EidosHost(window,app);}
  catch(const std::exception&error){fprintf(stderr,"host construction failed: %s; native=%s\n",error.what(),eidos_windows_host_error());fflush(stderr);DestroyWindow(window);OleUninitialize();return 2;}
  stage("after host construction");assert(h);
  SetWindowLongPtrW(window,GWLP_USERDATA,(LONG_PTR)h);registerApplicationWindow(window,false);
  assert(eidos_windows_host_lifecycle(h,EIDOS_LAUNCH));stage("launch lifecycle delivered");
  stage("before ShowWindow");ShowWindow(window,SW_SHOW);stage("after ShowWindow");events();stage("after startup drain");
  if(!strcmp(argv[1],"editor")){HWND view=nullptr;for(auto&entry:h->nodes)if(GetPropW(entry.second.view,eidos_editor::Property))view=entry.second.view;assert(view);CHARRANGE selection{0,5};SendMessageW(view,EM_EXSETSEL,0,(LPARAM)&selection);waitLabel(h,L"Selection: 0..5");click(h,L"Bold");CHARFORMAT2W format{};format.cbSize=sizeof(format);SendMessageW(view,EM_GETCHARFORMAT,SCF_SELECTION,(LPARAM)&format);assert(format.dwEffects&CFE_BOLD);click(h,L"Replace document");SendMessageW(view,EM_SETSEL,-1,-1);SendMessageW(view,EM_REPLACESEL,TRUE,(LPARAM)L"!");events();waitLabel(h,L"Document text: Replaced from Rust.\nUnicode: 🦀 é 日本語!");click(h,L"Toggle read only");waitLabel(h,L"Read only: true");eidos_editor::schedule(*(eidos_editor::Editor*)GetPropW(view,eidos_editor::Property));
  }else if(!strcmp(argv[1],"pickers")){eidos_pickers::Owner p;for(auto&entry:h->nodes){auto candidate=eidos_pickers::get(entry.second.view);if(candidate&&candidate->kind==1)p=candidate;}assert(p);SYSTEMTIME time=p->date;time.wHour=11;time.wMinute=30;SendMessageW(p->view,DTM_SETSYSTEMTIME,GDT_VALID,(LPARAM)&time);NMDATETIMECHANGE change{};change.nmhdr.hwndFrom=p->view;change.nmhdr.code=DTN_DATETIMECHANGE;change.dwFlags=GDT_VALID;change.st=time;SendMessageW(GetParent(p->view),WM_NOTIFY,0,(LPARAM)&change);waitLabel(h,L"Time: 11:30");click(h,L"Working hours");assert(p->minimum.wHour==9&&p->maximum.wHour==17);
    change.st.wHour=22;change.st.wMinute=0;
    SendMessageW(GetParent(p->view),WM_NOTIFY,0,(LPARAM)&change);
    waitLabel(h,L"Time: 17:00");SYSTEMTIME restored{};
    assert(SendMessageW(p->view,DTM_GETSYSTEMTIME,0,(LPARAM)&restored)==GDT_VALID);
    assert(restored.wHour==17&&restored.wMinute==0&&p->value==1020);
  }else{
    assert(!strcmp(argv[1],"splits"));
    eidos_divider::Divider *divider=nullptr;
    std::vector<std::pair<HWND,std::wstring>> documents;
    for(auto&entry:h->nodes){
      if(entry.second.native.update==eidos_divider::update){
        auto*candidate=(eidos_divider::Divider*)entry.second.native.state;
        if(candidate->axis==0)divider=candidate;
      }
      HWND editor=entry.second.view;
      if(GetPropW(editor,eidos_editor::Property)){
        SendMessageW(editor,EM_SETSEL,-1,-1);
        SendMessageW(editor,EM_REPLACESEL,TRUE,(LPARAM)L" [retained]");
        int length=GetWindowTextLengthW(editor);std::wstring text(length+1,L'\0');
        GetWindowTextW(editor,text.data(),length+1);text.resize(length);
        documents.emplace_back(editor,std::move(text));
      }
    }
    assert(divider&&documents.size()==3);events();
    HWND view=divider->native.view;
    SendMessageW(view,WM_KEYDOWN,VK_END,0);waitLabel(h,L"Split: 100 percent");
    click(h,L"Reset divider");waitLabel(h,L"Split: 40 percent");
    auto&range=eidos_divider::control(*divider);
    Microsoft::WRL::ComPtr<IRangeValueProvider> accessible;
    assert(range.provider&&SUCCEEDED(range.provider->QueryInterface(IID_PPV_ARGS(&accessible))));
    assert(SUCCEEDED(accessible->SetValue(.6)));waitLabel(h,L"Split: 60 percent");
    click(h,L"Reset divider");waitLabel(h,L"Split: 40 percent");
    RECT bounds{};GetClientRect(GetParent(view),&bounds);
    double scale=GetDpiForWindow(view)/96.;
    double span=bounds.right/scale-8-divider->first-divider->second;
    assert(span>100);
    POINT origin{};MapWindowPoints(view,GetParent(view),&origin,1);
    double initial=origin.x/scale;
    divider->origin=initial;divider->start={0,0};divider->dragging=true;
    // Deterministic production geometry path, with no global cursor injection.
    LONG firstDelta=(LONG)std::lround(20*scale),secondDelta=(LONG)std::lround(40*scale);
    eidos_divider::move(*divider,{firstDelta,0});events();
    assert(std::abs(range.value-(initial+firstDelta/scale-divider->first)/span)<.0001);
    POINT moved{};MapWindowPoints(view,GetParent(view),&moved,1);assert(std::abs(moved.x-origin.x)>10);
    eidos_divider::move(*divider,{secondDelta,0});events();
    assert(std::abs(range.value-(initial+secondDelta/scale-divider->first)/span)<.0001);
    eidos_divider::cancel(*divider);
    click(h,L"Collapse first");click(h,L"Restore panes");
    for(const auto&document:documents){
      bool mounted=false;for(auto&entry:h->nodes)if(entry.second.view==document.first)mounted=true;
      assert(mounted&&IsWindow(document.first)&&GetParent(document.first));
      int length=GetWindowTextLengthW(document.first);std::wstring text(length+1,L'\0');
      GetWindowTextW(document.first,text.data(),length+1);text.resize(length);
      assert(text==document.second);
    }
  }
  DestroyWindow(window);events();OleUninitialize();printf("PASS Windows %s Lab: real Rust callbacks, native editor/control notifications and owned teardown\n",argv[1]);return 0;
}
