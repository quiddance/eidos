#include <cstdio>
#include <stdexcept>
#include <uiautomation.h>
#include <windows.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
static void check(HRESULT result) {
  if (FAILED(result))
    throw std::runtime_error("UI Automation call failed");
}
struct AppProcess {
  PROCESS_INFORMATION process{};
  HWND window = nullptr;
  ~AppProcess() {
    if (window)
      PostMessageW(window, WM_CLOSE, 0, 0);
    if (process.hProcess) {
      WaitForSingleObject(process.hProcess, 3000);
      CloseHandle(process.hProcess);
    }
    if (process.hThread)
      CloseHandle(process.hThread);
  }
};
static BOOL CALLBACK findWindow(HWND window, LPARAM context) {
  auto &app = *reinterpret_cast<AppProcess *>(context);
  DWORD pid;
  GetWindowThreadProcessId(window, &pid);
  if (pid == app.process.dwProcessId && IsWindowVisible(window)) {
    app.window = window;
    return FALSE;
  }
  return TRUE;
}
int wmain(int argc, wchar_t **argv) {
  if (argc != 2) {
    fwprintf(stderr, L"usage: check-windows-showcase.exe Eidos.exe\n");
    return 2;
  }
  check(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
  int result = 0;
  try {
    AppProcess app;
    STARTUPINFOW startup = {sizeof(startup)};
    if (!CreateProcessW(argv[1], nullptr, nullptr, nullptr, FALSE, 0, nullptr,
                        nullptr, &startup, &app.process))
      throw std::runtime_error("launch failed");
    WaitForInputIdle(app.process.hProcess, 5000);
    EnumWindows(findWindow, reinterpret_cast<LPARAM>(&app));
    if (!app.window)
      throw std::runtime_error("window missing");
    ComPtr<IUIAutomation> automation;
    check(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER,
                           IID_PPV_ARGS(&automation)));
    ComPtr<IUIAutomationElement> root;
    check(automation->ElementFromHandle(app.window, &root));
    auto find = [&](PROPERTYID property, const wchar_t *value) {
      VARIANT v;
      VariantInit(&v);
      v.vt = VT_BSTR;
      v.bstrVal = SysAllocString(value);
      ComPtr<IUIAutomationCondition> condition;
      HRESULT hr = automation->CreatePropertyCondition(property, v, &condition);
      VariantClear(&v);
      check(hr);
      ComPtr<IUIAutomationElement> element;
      check(root->FindFirst(TreeScope_Descendants, condition.Get(), &element));
      return element;
    };
    auto byId = [&](const wchar_t *id) {
      auto e = find(UIA_AutomationIdPropertyId, id);
      if (!e)
        throw std::runtime_error("control ID missing");
      return e;
    };
    auto expectText = [&](const wchar_t *text) {
      for (int i = 0; i < 50; i++) {
        if (find(UIA_NamePropertyId, text))
          return;
        Sleep(20);
      }
      throw std::runtime_error("expected text missing");
    };
    auto invoke = [&](const wchar_t *id) {
      ComPtr<IUIAutomationInvokePattern> pattern;
      check(byId(id)->GetCurrentPatternAs(UIA_InvokePatternId,
                                          IID_PPV_ARGS(&pattern)));
      if (!pattern)
        throw std::runtime_error("Invoke pattern missing");
      check(pattern->Invoke());
    };
    invoke(L"105");
    expectText(L"Count: 1");
    auto input = byId(L"102");
    CONTROLTYPEID type;
    check(input->get_CurrentControlType(&type));
    if (type != UIA_EditControlTypeId)
      throw std::runtime_error("input control type incorrect");
    BSTR name = nullptr;
    check(input->get_CurrentName(&name));
    bool named = wcscmp(name, L"name") == 0;
    SysFreeString(name);
    if (!named)
      throw std::runtime_error("input accessible name incorrect");
    ComPtr<IUIAutomationValuePattern> value;
    check(input->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&value)));
    if (!value)
      throw std::runtime_error("Value pattern missing");
    check(value->SetValue(L"Windows"));
    expectText(L"Hello, Windows!");
    auto toggle = byId(L"108");
    check(toggle->get_CurrentControlType(&type));
    if (type != UIA_CheckBoxControlTypeId)
      throw std::runtime_error("toggle control type incorrect");
    ComPtr<IUIAutomationTogglePattern> toggler;
    check(toggle->GetCurrentPatternAs(UIA_TogglePatternId,
                                      IID_PPV_ARGS(&toggler)));
    if (!toggler)
      throw std::runtime_error("Toggle pattern missing");
    check(toggler->Toggle());
    expectText(L"Enabled: false");
    ToggleState state;
    check(toggler->get_CurrentToggleState(&state));
    if (state != ToggleState_Off)
      throw std::runtime_error("accessible toggle state incorrect");
    invoke(L"106");
    expectText(L"Count: 0");
    SendMessageW(app.window, WM_SETTINGCHANGE, 0, 0);
    SetWindowPos(app.window, nullptr, 0, 0, 1000, 800,
                 SWP_NOMOVE | SWP_NOZORDER);
    expectText(L"Count: 0");
    printf("PASS: native UIA Invoke/Value/Toggle, accessible name/IDs/state, "
           "computed updates, resize/settings; DPI=%u\n",
           GetDpiForWindow(app.window));
  } catch (const std::exception &error) {
    fprintf(stderr, "FAIL: %s\n", error.what());
    result = 1;
  }
  CoUninitialize();
  return result;
}
