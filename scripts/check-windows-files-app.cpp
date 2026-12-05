#define EIDOS_EXTERNAL_HOST
#ifndef EIDOS_WINDOWS_MAIN
#define EIDOS_WINDOWS_MAIN "main.cpp"
#endif
#include EIDOS_WINDOWS_MAIN
#include <cassert>
#include <functional>
#include <cstdio>
#include <atomic>
#include <cstdlib>
#include <UIAutomation.h>
static const char *pickerStage = "startup";
static void stage(const char *value) { pickerStage = value; fprintf(stderr, "STAGE %s\n", value); }
static std::function<void()> pickerAction;
static EidosHost *watchedHost = nullptr;
static ULONGLONG pickerDeadline = 0;
static bool pickerTimedOut = false;
static void CALLBACK pickerWatchdog(HWND, UINT, UINT_PTR, DWORD) {
  static ULONGLONG last = 0;
  ULONGLONG now = GetTickCount64();
  if (now - last > 1000) {
    last = now;
    fprintf(stderr, "WATCH stage=%s deadline=%llu now=%llu host=%d request=%d dialog=%d pumping=%d\n",
      pickerStage, pickerDeadline, now, watchedHost != nullptr,
      watchedHost && !!watchedHost->services->file_request,
      watchedHost && watchedHost->services->active_dialog != nullptr,
      watchedHost && watchedHost->pumping);
    if (watchedHost && watchedHost->services->active_dialog) {
      auto *dialog = watchedHost->services->active_dialog;
      Microsoft::WRL::ComPtr<IOleWindow> native;
      HWND window = nullptr;
      HRESULT queried = dialog->QueryInterface(IID_PPV_ARGS(&native));
      HRESULT located = SUCCEEDED(queried) ? native->GetWindow(&window) : queried;
      HWND accept = window ? GetDlgItem(window, IDOK) : nullptr;
      fprintf(stderr, "DIALOG identity=%p request=%p native=%p idok=%p queried=%08lx located=%08lx visible=%d enabled=%d\n",
        static_cast<void *>(dialog), static_cast<void *>(watchedHost->services->file_request.get()),
        static_cast<void *>(window), static_cast<void *>(accept), (unsigned long)queried,
        (unsigned long)located, window && IsWindowVisible(window), window && IsWindowEnabled(window));
    }
  }
  if (pickerDeadline && GetTickCount64() > pickerDeadline && watchedHost && watchedHost->services->active_dialog) {
    pickerTimedOut = true;
    auto *closing = watchedHost->services->active_dialog;
    HRESULT result = closing->Close(HRESULT_FROM_WIN32(ERROR_CANCELLED));
    fprintf(stderr, "WATCH Close identity=%p result=%08lx current=%p\n", static_cast<void *>(closing),
      (unsigned long)result, static_cast<void *>(watchedHost->services->active_dialog));
    pickerAction = {};
  }
}
static void CALLBACK pickerTimer(HWND, UINT, UINT_PTR timer, DWORD) {
  auto action = pickerAction;
  if (action) action();
  if (!pickerAction) KillTimer(nullptr, timer);
}
static EidosHost::Node *fileFind(EidosHost *host, uint32_t kind, const wchar_t *value) {
  for (auto &entry : host->nodes)
    if (entry.second.kind == kind && readText(entry.second.view) == value) return &entry.second;
  return nullptr;
}
static bool fileHas(EidosHost *host, const wchar_t *prefix) {
  for (auto &entry : host->nodes)
    if (entry.second.kind == EIDOS_UI_TEXT && readText(entry.second.view).find(prefix) == 0) return true;
  return false;
}
static void filePump(const std::function<bool()> &done) {
  ULONGLONG end = GetTickCount64() + 10000;
  pickerDeadline = end;
  while (!done() && GetTickCount64() < end) {
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
      assert(message.message != WM_QUIT);
      TranslateMessage(&message); DispatchMessageW(&message);
    }
    Sleep(1);
  }
  pickerDeadline = 0;
  assert(!pickerTimedOut && done());
}
static void fileClick(EidosHost *host, const wchar_t *title) {
  auto *button = fileFind(host, EIDOS_UI_BUTTON, title);
  assert(button);
  SendMessageW(button->view, BM_CLICK, 0, 0);
}
static std::thread automationWorker;
static std::atomic<long> automationResult{E_PENDING};
static HRESULT findNamedControl(IUIAutomation *automation, IUIAutomationElement *root,
                               const wchar_t *name, CONTROLTYPEID kind, IUIAutomationElement **result) {
  VARIANT value{}; value.vt = VT_BSTR; value.bstrVal = SysAllocString(name);
  Microsoft::WRL::ComPtr<IUIAutomationCondition> named, typed, both;
  HRESULT hr = automation->CreatePropertyCondition(UIA_NamePropertyId, value, &named);
  VariantClear(&value);
  value.vt = VT_I4; value.lVal = kind;
  if (SUCCEEDED(hr)) hr = automation->CreatePropertyCondition(UIA_ControlTypePropertyId, value, &typed);
  if (SUCCEEDED(hr)) hr = automation->CreateAndCondition(named.Get(), typed.Get(), &both);
  if (SUCCEEDED(hr)) hr = root->FindFirst(TreeScope_Descendants, both.Get(), result);
  return hr;
}
static void acceptPicker(EidosHost *host, const std::wstring &path, const wchar_t *buttonName) {
  if (!host->services->active_dialog) return;
  assert(!host->pumping && !host->applying && !host->settling);
  Microsoft::WRL::ComPtr<IOleWindow> native;
  assert(SUCCEEDED(host->services->active_dialog->QueryInterface(IID_PPV_ARGS(&native))));
  HWND window = nullptr; DWORD process = 0;
  assert(SUCCEEDED(native->GetWindow(&window)) && IsWindow(window));
  GetWindowThreadProcessId(window, &process); assert(process == GetCurrentProcessId());
  pickerAction = {};
  stage("owned dialog UIA filename and accept");
  assert(!automationWorker.joinable());
  automationResult = E_PENDING;
  automationWorker = std::thread([window, path, button = std::wstring(buttonName)] {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool initialized = SUCCEEDED(hr);
    {
      Microsoft::WRL::ComPtr<IUIAutomation> automation;
      Microsoft::WRL::ComPtr<IUIAutomationElement> root, edit, accept;
      Microsoft::WRL::ComPtr<IUIAutomationValuePattern> value;
      Microsoft::WRL::ComPtr<IUIAutomationInvokePattern> invoke;
      if (SUCCEEDED(hr)) hr = CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation));
      if (SUCCEEDED(hr)) hr = automation->ElementFromHandle(window, &root);
      if (SUCCEEDED(hr)) hr = findNamedControl(automation.Get(), root.Get(), L"File name:", UIA_EditControlTypeId, &edit);
      if (SUCCEEDED(hr) && !edit) hr = E_NOINTERFACE;
      if (SUCCEEDED(hr)) hr = edit->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&value));
      BSTR ownedPath = SysAllocStringLen(path.data(), (UINT)path.size());
      if (SUCCEEDED(hr) && !ownedPath) hr = E_OUTOFMEMORY;
      if (SUCCEEDED(hr)) hr = value->SetValue(ownedPath);
      if (ownedPath) SysFreeString(ownedPath);
      BSTR actual = nullptr;
      if (SUCCEEDED(hr)) hr = value->get_CurrentValue(&actual);
      if (SUCCEEDED(hr) && (!actual || path != actual)) hr = E_FAIL;
      if (actual) SysFreeString(actual);
      fprintf(stderr, "UIA filename ValuePattern result=%08lx\n", (unsigned long)hr);
      if (SUCCEEDED(hr)) hr = findNamedControl(automation.Get(), root.Get(), button.c_str(), UIA_ButtonControlTypeId, &accept);
      if (SUCCEEDED(hr) && !accept) hr = E_NOINTERFACE;
      if (SUCCEEDED(hr)) hr = accept->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&invoke));
      DWORD currentProcess = 0;
      if (SUCCEEDED(hr) && (!IsWindow(window) ||
          !GetWindowThreadProcessId(window, &currentProcess) || currentProcess != GetCurrentProcessId())) hr = E_FAIL;
      if (SUCCEEDED(hr)) hr = invoke->Invoke();
      fprintf(stderr, "UIA accept InvokePattern result=%08lx\n", (unsigned long)hr);
    }
    if (initialized) CoUninitialize();
    automationResult = hr;
  });
}
int main(int argc, char **argv) {
  bool cancelOnly = argc == 2 && strcmp(argv[1], "--cancel-only") == 0;
  setvbuf(stdout, nullptr, _IONBF, 0); setvbuf(stderr, nullptr, _IONBF, 0);
  // Bound this disposable fixture even if a nested native call stops UI timers.
  HANDLE finished = CreateEventW(nullptr, TRUE, FALSE, nullptr); assert(finished);
  std::thread wallWatchdog([finished] {
    if (WaitForSingleObject(finished, 45000) == WAIT_TIMEOUT) {
      fprintf(stderr, "FAIL fixture wall watchdog: UI timer did not complete the run\n");
      ExitProcess(3);
    }
  });
  stage("initializing COM");
  assert(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
  wchar_t temporary[MAX_PATH]{};
  assert(GetTempPathW(MAX_PATH, temporary));
  GUID identifier{};
  assert(SUCCEEDED(CoCreateGuid(&identifier)));
  wchar_t unique[40]{};
  assert(StringFromGUID2(identifier, unique, 40));
  std::wstring directory = std::wstring(temporary) + L"eidos-files-" + unique;
  assert(CreateDirectoryW(directory.c_str(), nullptr));
  std::wstring input = directory + L"\\input.bin", output = directory + L"\\output.bin";
  const char data[] = {'E', 0, char(255), 'x'};
  HANDLE file = CreateFileW(input.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
  assert(file != INVALID_HANDLE_VALUE);
  DWORD count = 0;
  assert(WriteFile(file, data, sizeof(data), &count, nullptr) && count == sizeof(data));
  assert(CloseHandle(file));
  HWND parent = CreateWindowExW(0, L"STATIC", L"Eidos file conformance", WS_OVERLAPPEDWINDOW,
      0, 0, 650, 650, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
  assert(parent);
  stage("creating real Rust host");
  EidosHost *host = eidos_windows_host_create(parent, nullptr, nullptr);
  assert(host && eidos_windows_host_lifecycle(host, EIDOS_LAUNCH));
  stage("host launched");
  watchedHost = host;
  UINT_PTR watchdog = SetTimer(nullptr, 0, 50, pickerWatchdog);
  assert(watchdog);
  if (!cancelOnly) {
  pickerAction = [&] { acceptPicker(host, input, L"Open"); };
  assert(SetTimer(nullptr, 0, 50, pickerTimer));
  stage("clicking Open file");
  fileClick(host, L"Open file");
  stage("open click returned; pumping");
  filePump([&] { return fileHas(host, L"Opened 4 bytes."); });
  automationWorker.join(); assert(SUCCEEDED(automationResult.load()));
  pickerAction = [&] { acceptPicker(host, output, L"Save"); };
  assert(SetTimer(nullptr, 0, 50, pickerTimer));
  stage("clicking Export file");
  fileClick(host, L"Export file");
  stage("export click returned; pumping");
  filePump([&] { return fileHas(host, L"File exported."); });
  automationWorker.join(); assert(SUCCEEDED(automationResult.load()));
  file = CreateFileW(output.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  assert(file != INVALID_HANDLE_VALUE);
  char restored[5]{};
  assert(ReadFile(file, restored, sizeof(restored), &count, nullptr) && count == sizeof(data));
  assert(!memcmp(data, restored, sizeof(data)) && CloseHandle(file));
  }
  pickerAction = [&] {
    if (!host->services->active_dialog) return;
    assert(!host->pumping);
    auto *dialog = host->services->active_dialog;
    // Deliberately queue duplicate dispatch while the current modal is active.
    PostMessageW(host->services->file_dispatcher, WM_APP + 51, 0, 0);
    PostMessageW(host->services->file_dispatcher, WM_TIMER, 1, 0);
    HRESULT hr = dialog->Close(HRESULT_FROM_WIN32(ERROR_CANCELLED));
    fprintf(stderr, "CANCEL identity=%p result=%08lx\n", static_cast<void *>(dialog), (unsigned long)hr);
    pickerAction = {};
  };
  assert(SetTimer(nullptr, 0, 50, pickerTimer));
  stage("clicking Open file");
  fileClick(host, L"Open file");
  stage("open click returned; pumping");
  filePump([&] { return fileHas(host, L"Cancelled:"); });
  std::weak_ptr<EidosServices> retired = host->services;
  pickerAction = [&] {
    if (!host->services->active_dialog) return;
    assert(!host->pumping && !host->applying && !host->settling);
    EidosHost *closing = host; host = nullptr; watchedHost = nullptr;
    pickerAction = {};
    eidos_windows_host_dispose(closing);
  };
  assert(SetTimer(nullptr, 0, 50, pickerTimer));
  stage("clicking Open file");
  fileClick(host, L"Open file");
  stage("open click returned; pumping");
  filePump([&] { return !host && retired.expired(); });
  assert(IsWindow(parent));
  KillTimer(nullptr, watchdog);
  DestroyWindow(parent);
  assert(DeleteFileW(input.c_str()));
  if (!cancelOnly) assert(DeleteFileW(output.c_str()));
  assert(RemoveDirectoryW(directory.c_str()));
  stage("completed all picker checks");
  SetEvent(finished); wallWatchdog.join(); CloseHandle(finished);
  CoUninitialize();
  puts(cancelOnly ? "PASS real Rust Windows dialog cancellation and close, no filename/accept mutation"
                  : "PASS real Rust Windows UIA file selection/export, cancellation and close");
}
