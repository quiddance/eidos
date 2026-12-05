#pragma once
namespace eidos_windows {
struct Request { uint32_t op; uint64_t token; HWND target; UINT_PTR generation; bool unsupported; };
struct Manager {
  HWND dispatcher = nullptr;
  std::deque<Request> queue;
  std::map<HWND, uint64_t> windows;
  bool standalone = false, draining = false;
  static Manager &get() { static Manager value; return value; }
  void maybeQuit() { if (standalone && windows.empty() && queue.empty() && !draining) PostQuitMessage(0); }
  static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM w, LPARAM l) {
    if (message != WM_APP + 71) return DefWindowProcW(window,message,w,l);
    auto &self=get();
    if (self.draining) return 0;
    for(auto &pending:self.queue) {
      if(pending.unsupported) continue;
      if(reinterpret_cast<UINT_PTR>(GetPropW(pending.target,L"EidosHostGeneration"))==pending.generation) {
        auto *host=reinterpret_cast<EidosHost *>(GetWindowLongPtrW(pending.target,GWLP_USERDATA));
        if(!host || (host->wakeToken.generation==pending.generation && (host->applying || host->settling || host->pumping))) return 0;
      }
    }
    self.draining=true;
    struct Reset { Manager &manager; ~Reset() { manager.draining=false; manager.maybeQuit(); } } reset{self};
    try {
    while (!self.queue.empty()) {
      Request request=self.queue.front(); self.queue.pop_front();
      if(request.unsupported) { if(request.op==21) eidos_window_event(request.token,3); else recordError("Window management unsupported by embedded host"); continue; }
      if (request.op==21) {
        EidosUi *app=eidos_window_claim(request.token);
        if (!app) continue;
        HWND native=nullptr;
        bool adopted=false;
        try {
          WNDCLASSW cls{}; cls.lpfnWndProc=windowProc; cls.hInstance=GetModuleHandleW(nullptr);
          cls.lpszClassName=L"EidosManagedWindow"; cls.hCursor=LoadCursor(nullptr,IDC_ARROW);
          cls.hbrBackground=(HBRUSH)(COLOR_WINDOW+1); RegisterClassW(&cls);
          registerHostClasses();
          EidosUiSize size=eidos_ui_initial_size(app);
          UINT dpi=GetDpiForSystem(); RECT bounds{0,0,MulDiv((int)size.width,dpi,96),MulDiv((int)size.height,dpi,96)};
          AdjustWindowRectExForDpi(&bounds,WS_OVERLAPPEDWINDOW,FALSE,0,dpi);
          native=CreateWindowW(cls.lpszClassName,wide(eidos_ui_title(app)).c_str(),WS_OVERLAPPEDWINDOW,
              CW_USEDEFAULT,CW_USEDEFAULT,bounds.right-bounds.left,bounds.bottom-bounds.top,nullptr,nullptr,cls.hInstance,nullptr);
          if (!native) throw std::runtime_error("Cannot create application window");
          // Constructor assumes ownership even if initialization throws.
          adopted=true;
          auto *host=new EidosHost(native,app);
          SetWindowLongPtrW(native,GWLP_USERDATA,(LONG_PTR)host);
          self.windows[native]=request.token;
          check(host->app,eidos_ui_lifecycle(host->app,EIDOS_LAUNCH));
          check(host->app,eidos_window_event(request.token,1));
          ShowWindow(native,SW_SHOWNORMAL);
        } catch (...) {
          eidos_window_event(request.token,5);
          if (native) DestroyWindow(native);
          if (!adopted) eidos_ui_destroy(app);
        }
      } else {
        HWND native=nullptr;
        auto entry=self.windows.find(request.target);
        if(entry!=self.windows.end()) {
          auto *host=reinterpret_cast<EidosHost *>(GetWindowLongPtrW(request.target,GWLP_USERDATA));
          if(host && host->wakeToken.generation==request.generation) native=request.target;
        }
        if (!native) continue;
        if (request.op==23) DestroyWindow(native);
        else if (request.op==22) { ShowWindow(native,SW_RESTORE); SetForegroundWindow(native); }
      }
    }
    } catch(const std::exception &error) { recordError(error.what()); }
      catch(...) { recordError("Native window dispatch failed"); }
    if(!self.queue.empty()) PostMessageW(self.dispatcher,WM_APP+71,0,0);
    return 0;
  }
  void capture(EidosHost *host, const EidosCommand &command) {
    if (command.id || command.index!=1 || command.text.len!=8 || !command.text.data)
      throw std::runtime_error("Invalid window command");
    uint64_t token=0; for(unsigned i=0;i<8;++i) token|=uint64_t(command.text.data[i])<<(8*i);
    if ((command.op==21 && !token) || queue.size()>=96) throw std::runtime_error("Invalid window token or queue");
    if (!dispatcher) {
      WNDCLASSW cls{}; cls.lpfnWndProc=procedure; cls.hInstance=GetModuleHandleW(nullptr); cls.lpszClassName=L"EidosWindowRequests";
      RegisterClassW(&cls);
      dispatcher=CreateWindowW(cls.lpszClassName,L"",0,0,0,0,0,HWND_MESSAGE,nullptr,cls.hInstance,nullptr);
      if (!dispatcher) throw std::runtime_error("Cannot schedule application windows");
    }
    if(command.op!=21 && token!=eidos_ui_window_token(host->app)) throw std::runtime_error("Window token owner mismatch");
    queue.push_back({command.op,token,host->root,host->wakeToken.generation,host->embedded});
    if (!PostMessageW(dispatcher,WM_APP+71,0,0)) { queue.pop_back(); throw std::runtime_error("Cannot post window operation"); }
  }
};
}
static void captureWindowCommand(EidosHost *host,const EidosCommand &command) { eidos_windows::Manager::get().capture(host,command); }
static void registerApplicationWindow(HWND window, bool initial) {
  auto &manager=eidos_windows::Manager::get();
  manager.windows[window]=0;
  if(initial) manager.standalone=true;
  if(!manager.queue.empty()) PostMessageW(manager.dispatcher,WM_APP+71,0,0);
}
static void retireApplicationWindow(HWND window) {
  auto &manager=eidos_windows::Manager::get();
  manager.windows.erase(window);
  if(!manager.queue.empty()) PostMessageW(manager.dispatcher,WM_APP+71,0,0);
  manager.maybeQuit();
}

static EidosHost *applicationHost(HWND window) {
  if (!eidos_windows::Manager::get().windows.count(window)) return nullptr;
  return reinterpret_cast<EidosHost *>(GetWindowLongPtrW(window,GWLP_USERDATA));
}

static void wakeWindowCommands() {
  auto &manager=eidos_windows::Manager::get();
  if(!manager.queue.empty() && manager.dispatcher) PostMessageW(manager.dispatcher,WM_APP+71,0,0);
}
