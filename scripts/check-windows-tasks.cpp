#include <windows.h>
#include <uiautomation.h>
#include <wrl/client.h>
#include <cstdio>
#include <functional>
#include <stdexcept>
#include <string>
using Microsoft::WRL::ComPtr;
static void check(HRESULT result) {
  if (FAILED(result)) throw std::runtime_error("UI Automation call failed");
}
static void expect(bool value, const char *message) {
  if (!value) throw std::runtime_error(message);
}
static void waitFor(const std::function<bool()> &predicate, const char *message) {
  for (int i = 0; i < 100; i++) { if (predicate()) return; Sleep(25); }
  throw std::runtime_error(message);
}
struct AppProcess {
  PROCESS_INFORMATION process{};
  HWND window = nullptr;
  ~AppProcess() {
    if (window) PostMessageW(window, WM_CLOSE, 0, 0);
    if (process.hProcess) {
      if (WaitForSingleObject(process.hProcess, 3000) == WAIT_TIMEOUT) {
        TerminateProcess(process.hProcess, 1);
        WaitForSingleObject(process.hProcess, 3000);
      }
      CloseHandle(process.hProcess);
    }
    if (process.hThread) CloseHandle(process.hThread);
  }
};
static BOOL CALLBACK findWindow(HWND window, LPARAM context) {
  auto &app = *reinterpret_cast<AppProcess *>(context); DWORD pid;
  GetWindowThreadProcessId(window, &pid);
  if (pid == app.process.dwProcessId && IsWindowVisible(window)) {
    app.window = window; return FALSE;
  }
  return TRUE;
}
static BOOL CALLBACK findScroll(HWND window, LPARAM context) {
  if (GetWindowLongPtrW(window, GWL_STYLE) & WS_VSCROLL) {
    *reinterpret_cast<HWND *>(context) = window; return FALSE;
  }
  return TRUE;
}
int wmain(int argc, wchar_t **argv) {
  if (argc != 2) { fwprintf(stderr, L"usage: check-windows-tasks.exe Eidos.exe\n"); return 2; }
  check(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
  int result = 0;
  try {
    AppProcess app; STARTUPINFOW startup = {sizeof(startup)};
    expect(CreateProcessW(argv[1], nullptr, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &app.process), "launch failed");
    WaitForInputIdle(app.process.hProcess, 5000);
    waitFor([&] { EnumWindows(findWindow, reinterpret_cast<LPARAM>(&app)); return app.window != nullptr; }, "window missing");
    ComPtr<IUIAutomation> automation;
    check(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation)));
    ComPtr<IUIAutomationElement> root; check(automation->ElementFromHandle(app.window, &root));
    auto condition = [&](PROPERTYID property, const wchar_t *value) {
      VARIANT variant; VariantInit(&variant); variant.vt = VT_BSTR; variant.bstrVal = SysAllocString(value);
      ComPtr<IUIAutomationCondition> found;
      HRESULT status = automation->CreatePropertyCondition(property, variant, &found);
      VariantClear(&variant); check(status); return found;
    };
    auto find = [&](const wchar_t *name) {
      auto filter = condition(UIA_NamePropertyId, name); ComPtr<IUIAutomationElement> element;
      check(root->FindFirst(TreeScope_Descendants, filter.Get(), &element)); return element;
    };
    auto count = [&](const wchar_t *name) {
      auto filter = condition(UIA_NamePropertyId, name); ComPtr<IUIAutomationElementArray> items;
      check(root->FindAll(TreeScope_Descendants, filter.Get(), &items)); int length; check(items->get_Length(&length)); return length;
    };
    auto required = [&](const wchar_t *name) { auto element = find(name); expect(element != nullptr, "required control missing"); return element; };
    auto invoke = [&](const wchar_t *name) {
      ComPtr<IUIAutomationInvokePattern> pattern;
      check(required(name)->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&pattern)));
      expect(pattern != nullptr, "Invoke pattern missing"); check(pattern->Invoke());
    };
    auto setValue = [&](IUIAutomationElement *element, const wchar_t *text) {
      ComPtr<IUIAutomationValuePattern> value;
      check(element->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&value)));
      expect(value != nullptr, "Value pattern missing");
      BSTR input = SysAllocString(text); HRESULT status = value->SetValue(input); SysFreeString(input); check(status);
    };
    auto getValue = [&](IUIAutomationElement *element) {
      ComPtr<IUIAutomationValuePattern> value;
      check(element->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&value)));
      BSTR text = nullptr; check(value->get_CurrentValue(&text)); std::wstring result(text); SysFreeString(text); return result;
    };
    auto expectText = [&](const wchar_t *text) { waitFor([&] { return find(text) != nullptr; }, "expected text missing"); };
    expectText(L"3 remaining");
    auto first = required(L"Task title"); UIA_HWND retained = 0;
    check(first->get_CurrentNativeWindowHandle(&retained)); expect(retained != 0, "native row handle missing");
    BSTR automationId = nullptr; check(first->get_CurrentAutomationId(&automationId));
    std::wstring originalId(automationId); SysFreeString(automationId);
    RECT before; check(first->get_CurrentBoundingRectangle(&before));
    setValue(first.Get(), L"Plan revised on Windows");
    invoke(L"Reverse order");
    waitFor([&] { RECT after; check(first->get_CurrentBoundingRectangle(&after)); return after.top > before.top; }, "keyed row did not move");
    UIA_HWND afterHandle = 0; check(first->get_CurrentNativeWindowHandle(&afterHandle));
    expect(afterHandle == retained && getValue(first.Get()) == L"Plan revised on Windows", "keyed row lost native identity or value");
    auto idFilter = condition(UIA_AutomationIdPropertyId, originalId.c_str()); ComPtr<IUIAutomationElement> same;
    check(root->FindFirst(TreeScope_Descendants, idFilter.Get(), &same)); expect(same != nullptr, "keyed row AutomationId changed");
    ComPtr<IUIAutomationTogglePattern> toggle;
    check(required(L"Done")->GetCurrentPatternAs(UIA_TogglePatternId, IID_PPV_ARGS(&toggle)));
    setValue(required(L"New task").Get(), L"Windows dynamic task"); invoke(L"Add task"); expectText(L"4 remaining");
    expect(getValue(required(L"New task").Get()).empty(), "draft was not cleared");
    check(toggle->Toggle()); expectText(L"3 remaining"); invoke(L"Clear completed");
    waitFor([&] { return count(L"Task title") == 3; }, "completed row not removed");
    setValue(required(L"Filter tasks").Get(), L"Windows dynamic");
    waitFor([&] { return count(L"Task title") == 1; }, "filter failed");
    expect(getValue(required(L"Task title").Get()) == L"Windows dynamic task", "filter selected wrong task");
    setValue(required(L"Filter tasks").Get(), L"no-match-here"); expectText(L"No tasks match your filter.");
    expect(count(L"Task title") == 0, "empty branch retained task rows");
    setValue(required(L"Filter tasks").Get(), L""); waitFor([&] { return count(L"Task title") == 3; }, "filter reset failed");
    invoke(L"Delete"); expectText(L"2 remaining");
    for (int i = 0; i < 20; i++) {
      std::wstring title = L"Scroll task " + std::to_wstring(i);
      setValue(required(L"New task").Get(), title.c_str()); invoke(L"Add task");
    }
    expectText(L"22 remaining");
    HWND scroll = nullptr; EnumChildWindows(app.window, findScroll, reinterpret_cast<LPARAM>(&scroll));
    expect(scroll != nullptr, "native scroll container missing");
    SCROLLINFO info = {sizeof(info), SIF_ALL}; expect(GetScrollInfo(scroll, SB_VERT, &info), "scroll range missing");
    expect(info.nMax > (int)info.nPage, "list did not overflow native viewport");
    SendMessageW(scroll, WM_VSCROLL, SB_BOTTOM, 0);
    info.fMask = SIF_POS; expect(GetScrollInfo(scroll, SB_VERT, &info) && info.nPos > 0, "native scrolling failed");
    SetWindowPos(app.window, nullptr, 0, 0, 1000, 800, SWP_NOMOVE | SWP_NOZORDER);
    SendMessageW(app.window, WM_SETTINGCHANGE, 0, 0); expectText(L"22 remaining");
    printf("PASS: per-app native UIA edit/add/toggle/clear/filter/empty/delete, retained HWND+AutomationId on reorder, native scrolling, resize/settings\n");
  } catch (const std::exception &error) { fprintf(stderr, "FAIL: %s\n", error.what()); result = 1; }
  CoUninitialize(); return result;
}
