#define EIDOS_EXTERNAL_HOST
#include "main.cpp"
#include "windows-fixture-watchdog.h"
#include "windows-transfer-fixture.h"
#include <cassert>
#include <cstdio>
static void events() {
  MSG message;
  for (unsigned i = 0;
       i < 500 && PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE); i++) {
    TranslateMessage(&message);
    DispatchMessageW(&message);
  }
}
static HWND named(EidosHost *host, const wchar_t *label) {
  for (auto &entry : host->nodes)
    if (readText(entry.second.view) == label)
      return entry.second.view;
  return nullptr;
}
static bool prefix(EidosHost *host, const wchar_t *label) {
  for (auto &entry : host->nodes)
    if (readText(entry.second.view).find(label) == 0)
      return true;
  return false;
}
static void click(EidosHost *host, const wchar_t *label) {
  HWND view = named(host, label);
  assert(view);
  SendMessageW(view, BM_CLICK, 0, 0);
  events();
}
int main(int argc, char **argv) {
  assert(argc == 2 && SUCCEEDED(OleInitialize(nullptr)));
  OwnedFixtureWatchdog watchdog;
  registerHostClasses();
  WNDCLASSW cls{};
  cls.lpfnWndProc = windowProc;
  cls.hInstance = GetModuleHandleW(nullptr);
  cls.lpszClassName = L"EidosInteractionFixture";
  RegisterClassW(&cls);
  HWND window = CreateWindowW(cls.lpszClassName, L"Owned interaction fixture",
                              WS_OVERLAPPEDWINDOW, 0, 0, 700, 1000, nullptr,
                              nullptr, cls.hInstance, nullptr);
  assert(window);
  auto *host = new EidosHost(window, eidos_app_create());
  SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)host);
  registerApplicationWindow(window, false);
  ShowWindow(window, SW_SHOW);
  events();
  if (!strcmp(argv[1], "interactions")) {
    uint32_t canvas = 0;
    for (auto &entry : host->nodes)
      if (entry.second.kind == EIDOS_UI_CANVAS)
        canvas = entry.first;
    assert(canvas);
    HWND view = host->lookup(canvas).view;
    RECT bounds{};
    GetClientRect(view, &bounds);
    LPARAM point = MAKELPARAM(bounds.right / 2, bounds.bottom / 2);
    SendMessageW(view, WM_LBUTTONDOWN, MK_LBUTTON, point);
    events();
    assert(named(host, L"Active contacts: 1"));
    SendMessageW(view, WM_MOUSEMOVE, MK_LBUTTON, point);
    SendMessageW(view, WM_LBUTTONUP, 0, point);
    events();
    assert(named(host, L"Active contacts: 0"));
    auto coordinator = host->interactions;
    assert(coordinator);
    auto &binding = coordinator->canvas(canvas);
    assert(binding.context && binding.supported == 15);
    for(auto &entry:host->nodes)if(entry.second.kind==EIDOS_UI_SCROLL){
      auto &scroll=entry.second;RECT viewport{};GetClientRect(scroll.view,&viewport);
      SCROLLINFO info{sizeof(info),SIF_RANGE|SIF_PAGE|SIF_POS};BOOL available=GetScrollInfo(scroll.view,SB_VERT,&info);
      float content=scroll.content<0?0:host->lookup((uint32_t)scroll.content).frame.height;
      fprintf(stderr,"scroll before resize: info=%d viewport_px=%ld content_logical=%.2f range=%d..%d page=%u position=%d style=%d\n",(int)available,viewport.bottom,content,info.nMin,info.nMax,info.nPage,info.nPos,(GetWindowLongPtrW(scroll.view,GWL_STYLE)&WS_VSCROLL)!=0);fflush(stderr);
    }
    // A fitting document correctly hides a native scrollbar. Resize this owned
    // fixture to require scrolling before checking the legacy native-pan route.
    assert(SetWindowPos(window,nullptr,0,0,700,420,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE));events();
    bool scrollStyle=false;
    for(auto &entry:host->nodes)if(entry.second.kind==EIDOS_UI_SCROLL){
      auto &scroll=entry.second;RECT viewport{};GetClientRect(scroll.view,&viewport);
      SCROLLINFO info{sizeof(info),SIF_RANGE|SIF_PAGE|SIF_POS};assert(GetScrollInfo(scroll.view,SB_VERT,&info));
      float content=scroll.content<0?0:host->lookup((uint32_t)scroll.content).frame.height;
      fprintf(stderr,"scroll after resize: viewport_px=%ld content_logical=%.2f range=%d..%d page=%u position=%d style=%d\n",viewport.bottom,content,info.nMin,info.nMax,info.nPage,info.nPos,(GetWindowLongPtrW(scroll.view,GWL_STYLE)&WS_VSCROLL)!=0);fflush(stderr);
      assert(info.nPage>0&&info.nMax-info.nMin+1>(int)info.nPage);
      assert(GetWindowLongPtrW(scroll.view,GWL_STYLE)&WS_VSCROLL);scrollStyle=true;
      int before=info.nPos;SendMessageW(scroll.view,WM_VSCROLL,SB_LINEDOWN,0);
      assert(GetScrollInfo(scroll.view,SB_VERT,&info)&&info.nPos>before);
    }
    assert(scrollStyle);events();
    // Isolate queue saturation from application callbacks; no fabricated native
    // IDs are delivered to Rust. Previously delivered contacts remain
    // cancellable.
    host->applying = true;
    {
      eidos_interactions::Coordinator queue(host);
      for (uint32_t id = 1; id <= 2; id++) {
        auto c = std::make_unique<eidos_interactions::Canvas>();
        c->owner = &queue;
        c->id = id;
        c->window = view;
        c->delivered.insert(100 + id);
        queue.canvases.emplace(id, std::move(c));
      }
      for (unsigned i = 0; i < 1000; i++)
        queue.pointer(*queue.canvases.at(i % 2 + 1), 6, 0, 1, 0, 0, 0, false, 0,
                      0, 1);
      assert(queue.events.size() <= 256 && queue.overflow &&
             queue.canvases.at(1)->cancelPending &&
             queue.canvases.at(2)->cancelPending);
      assert(queue.canvases.at(1)->delivered.size() == 1 &&
             queue.canvases.at(2)->delivered.size() == 1);
    }
    host->applying = false;
    // Native Interaction Context output callback boundary, not physical-touch
    // qualification.
    INTERACTION_CONTEXT_OUTPUT output{};
    output.interactionId = INTERACTION_ID_MANIPULATION;
    output.interactionFlags = INTERACTION_FLAG_BEGIN;
    output.arguments.manipulation.cumulative.scale = 1;
    eidos_interactions::Coordinator::output(&binding, &output);
    events();
    output.interactionFlags = INTERACTION_FLAG_NONE;
    output.arguments.manipulation.cumulative.scale = 1.5f;
    output.arguments.manipulation.cumulative.translationX = 12;
    output.arguments.manipulation.cumulative.rotation = .25f;
    eidos_interactions::Coordinator::output(&binding, &output);
    events();
    output.interactionFlags = INTERACTION_FLAG_END;
    eidos_interactions::Coordinator::output(&binding, &output);
    events();
    assert(prefix(host, L"Last gesture: Gesture {"));
    click(host, L"Canvas mounted");
    assert(coordinator->canvases.empty());
    DestroyWindow(window);
    events();
    assert(!coordinator->host);
    puts("PASS Windows Interaction Lab: native mouse routing, gesture callback "
         "bridge, scoped removal and close; touch hardware not exercised");
  } else {
    assert(!strcmp(argv[1], "transfers") && host->transfers);
    auto hub = host->transfers;
    {
      eidos_transfers::Coordinator queue(host);
      queue.posted = true;
      queue.emit({7, 1, 0, 3, 20, {}, {}});
      auto oldReservation = std::make_shared<eidos_transfers::Reservation>(queue.budget, 32, true);
      queue.emit({7, 2, 5, 3, 19, {}, oldReservation});
      oldReservation.reset();
      assert(queue.budget->bytes == 0 && queue.budget->loads == 0);
      queue.emit({7, 1, 0, 2, 99, {}, {}});
      assert(queue.events.size() == 1 && queue.events.front().serial == 20 &&
             queue.events.front().revision == 3);
      queue.emit({7, 0, 0, 4, 21, {}, {}});
      assert(queue.events.size() == 1 && queue.events.front().revision == 4);
    }

    assert(hub->sources.size() == 1 && hub->targets.size() == 1);
    events();
    auto source = hub->sources.begin()->second;
    auto target = hub->targets.begin()->second;
    assert(target->registered);
    Microsoft::WRL::ComPtr<IDataObject> object;
    object.Attach(new eidos_transfers::DataObject(source));
    DWORD effect = DROPEFFECT_COPY;
    assert(SUCCEEDED(target->native->DragEnter(object.Get(), MK_LBUTTON, {},
                                               &effect)) &&
           effect == DROPEFFECT_COPY);
    effect = DROPEFFECT_COPY;
    assert(SUCCEEDED(target->native->Drop(object.Get(), 0, {}, &effect)) &&
           effect == DROPEFFECT_COPY);
    ULONGLONG until = GetTickCount64() + 5000;
    while (!prefix(host, L"Received ") && GetTickCount64() < until) {
      events();
      Sleep(1);
    }
    assert(prefix(host, L"Received "));
    click(host, L"Use generated file");
    source = hub->sources.begin()->second;
    assert(source->kind == 2);
    object.Reset();
    object.Attach(new eidos_transfers::DataObject(source));
    target = hub->targets.begin()->second;
    effect = DROPEFFECT_COPY;
    assert(SUCCEEDED(
        target->native->DragEnter(object.Get(), MK_LBUTTON, {}, &effect)));
    effect = DROPEFFECT_COPY;
    assert(SUCCEEDED(target->native->Drop(object.Get(), 0, {}, &effect)) &&
           effect == DROPEFFECT_COPY);
    until = GetTickCount64() + 5000;
    while (!prefix(host, L"Received files:") && GetTickCount64() < until) {
      events();
      Sleep(1);
    }
    assert(prefix(host, L"Received files:"));
    // A partial native file result must become typed Rust Err.
    HWND input = nullptr;
    for (auto &entry : host->nodes)
      if (entry.second.kind == 4) {
        input = entry.second.view;
        break;
      }
    assert(input);
    SetWindowTextW(
        input,
        L"owned fixture payload longer than the thirty two byte drop limit");
    events();
    click(host, L"Drop target mounted");
    click(host, L"Small limit on next mount");
    click(host, L"Drop target mounted");
    target = hub->targets.begin()->second;
    assert(target->maximum == 32);
    source = hub->sources.begin()->second;
    object.Reset();
    object.Attach(new eidos_transfers::DataObject(source));
    effect = DROPEFFECT_COPY;
    assert(SUCCEEDED(target->native->Drop(object.Get(), 0, {}, &effect)) &&
           effect == DROPEFFECT_COPY);
    until = GetTickCount64() + 5000;
    while (!prefix(host, L"Drop failed:") && GetTickCount64() < until) {
      events();
      Sleep(1);
    }
    assert(prefix(host, L"Drop failed:"));
    // Removing the target cancels a genuinely queued OLE intake without late
    // app access.
    effect = DROPEFFECT_COPY;
    assert(SUCCEEDED(target->native->Drop(object.Get(), 0, {}, &effect)));
    click(host, L"Drop target mounted");
    assert(hub->targets.empty());
    click(host, L"Drop target mounted");
    target = hub->targets.begin()->second;
    Microsoft::WRL::ComPtr<FixtureTransferObject> reentrant;
    reentrant.Attach(new FixtureTransferObject(object.Get()));
    reentrant->query = [window] { DestroyWindow(window); };
    effect = DROPEFFECT_COPY;
    assert(
        SUCCEEDED(target->native->DragEnter(reentrant.Get(), 0, {}, &effect)) &&
        effect == DROPEFFECT_NONE);
    assert(!IsWindow(window));

    events();
    assert(!hub->host);
    until = GetTickCount64() + 5000;
    for (;;) {
      {
        std::lock_guard lock(hub->budget->mutex);
        if (!hub->budget->loads)
          break;
      }
      assert(GetTickCount64() < until);
      events();
      Sleep(1);
    }
    puts("PASS Windows Transfer Lab: real Rust text/files via OLE delegates, "
         "virtual streams, target retirement and active-load close");
  }
  OleUninitialize();
  return 0;
}
