#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#define main previousServiceChecks
#include "check-windows-services.cpp"
#undef main
#include "windows-fixture-watchdog.h"
static std::vector<uint8_t> prompt(const std::vector<std::string> &strings) {
  std::vector<uint8_t> bytes{1, 0, 0, 0};
  for (const auto &s : strings) {
    for (unsigned i = 0; i < 4; ++i) bytes.push_back(uint8_t(s.size() >> (8 * i)));
    bytes.insert(bytes.end(), s.begin(), s.end());
  }
  return bytes;
}
static std::shared_ptr<EidosServices> fixture;
static unsigned mode;
static bool ownerReady(HWND, UINT_PTR) { return true; }
static void CALLBACK respond(HWND window, UINT, UINT_PTR timer, DWORD) {
  if (!fixture->active_prompt) return;
  KillTimer(window, timer);
  if (mode == 2) fixture->close();
  else SendMessageW(fixture->active_prompt, TDM_CLICK_BUTTON, mode ? IDCANCEL : IDOK, 0);
}
int main(int argc, char **) {
  auto valid = prompt({"Owned prompt", "Line\nTab\tSeparator\xe2\x80\xa8", "Accept", "Cancel"});
  EidosServices::Request request{}; request.kind = 10;
  assert(EidosServices::prompt_decode(request, {valid.data(), valid.size()}));
  assert(!EidosServices::prompt_decode(request, {nullptr, valid.size()}));
  valid.push_back(0);
  assert(!EidosServices::prompt_decode(request, {valid.data(), valid.size()}));
  valid = prompt({"Bad\nTitle", "message", "OK", "Cancel"});
  assert(!EidosServices::prompt_decode(request, {valid.data(), valid.size()}));
  if (argc == 1) { puts("PASS Windows dialog wire"); return 0; }
  OwnedFixtureWatchdog watchdog;
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  HWND window = CreateWindowExW(0, L"STATIC", L"Eidos owned dialog fixture", WS_OVERLAPPEDWINDOW,
      0, 0, 400, 200, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
  assert(window);
  ShowWindow(window, SW_SHOW); SetForegroundWindow(window);
  ULONGLONG activationDeadline=GetTickCount64()+3000;
  while((GetForegroundWindow()!=window || GetActiveWindow()!=window) && GetTickCount64()<activationDeadline) {
    MSG message; while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&message);
    Sleep(1);
  }
  if (GetForegroundWindow() != window || GetActiveWindow() != window) {
    DestroyWindow(window); CoUninitialize(); puts("BLOCKED: native activation refused"); return 2;
  }
  { EidosPresentationLease first(window), second(window); assert(first.acquired && !second.acquired); }
  identifier = "dev.eidos.dialogcheck";
  for (mode = 0; mode < 3; ++mode) {
    fixture = std::make_shared<EidosServices>(reinterpret_cast<EidosUi *>(1), window, 1, ownerReady);
    auto payload = prompt({"Owned prompt", "Native response check", "Accept", "Cancel"});
    EidosCommand command{}; command.op = EIDOS_SERVICE_REQUEST; command.id = mode + 1; command.kind = 10;
    command.text = {payload.data(), payload.size()}; receivedId = 0;
    fixture->capture(command); fixture->drain(reinterpret_cast<EidosUi *>(1));
    SetTimer(window, 1, 20, respond);
    auto deadline = GetTickCount64() + 3000;
    while (GetTickCount64() < deadline && !receivedId && !fixture->closing) {
      MSG message; while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
      fixture->drain(reinterpret_cast<EidosUi *>(1)); Sleep(1);
    }
    if (mode < 2) assert(receivedId == mode + 1 && receivedStatus == 0 && received.size() == 4 && received[0] == (mode == 0));
    else assert(receivedId == 0 && fixture->closing);
    fixture->close(); fixture.reset();
  }
  DestroyWindow(window); CoUninitialize();
  puts("PASS Windows dialogs: accept, dismiss, retained cancellation, owner lease");
}
