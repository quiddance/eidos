#include <windows.h>
#include <ole2.h>
#include <UIAutomation.h>
#include <wrl/client.h>
#include <cstdio>
#include <functional>
#include <stdexcept>
#include <string>
using Microsoft::WRL::ComPtr;
static void check(HRESULT result) {
  if (FAILED(result)) {
    char message[96];
    std::snprintf(message, sizeof(message), "UI Automation call failed (0x%08lx)", static_cast<unsigned long>(result));
    throw std::runtime_error(message);
  }
}
static void expect(bool value, const char *message) {
  if (!value) throw std::runtime_error(message);
}
static void waitFor(const std::function<bool()> &predicate, const char *message) {
  for (int i = 0; i < 200; i++) { if (predicate()) return; Sleep(25); }
  throw std::runtime_error(message);
}
struct AppProcess {
  PROCESS_INFORMATION process{};
  HWND window = nullptr;
  ~AppProcess() {
    DWORD pid = 0;
    if (window && GetWindowThreadProcessId(window, &pid) && pid == process.dwProcessId)
      PostMessageW(window, WM_CLOSE, 0, 0);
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
static std::wstring automationId(IUIAutomationElement *element) {
  BSTR value = nullptr;
  check(element->get_CurrentAutomationId(&value));
  std::wstring id(value ? value : L"");
  SysFreeString(value);
  return id;
}
int wmain(int argc, wchar_t **argv) {
  if (argc != 2) { fwprintf(stderr, L"usage: check-windows-tasks.exe Eidos.exe\n"); return 2; }
  check(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
  int result = 0;
  try {
    AppProcess app; STARTUPINFOW startup = {sizeof(startup)};
    expect(CreateProcessW(argv[1], nullptr, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &app.process), "launch failed");
    WaitForInputIdle(app.process.hProcess, 5000);
    waitFor([&] { EnumThreadWindows(app.process.dwThreadId, findWindow, reinterpret_cast<LPARAM>(&app)); return app.window != nullptr; }, "window missing");
    expect(AreDpiAwarenessContextsEqual(GetWindowDpiAwarenessContext(app.window),
                                        DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2),
           "WinUI window is using virtualized display coordinates");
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
      expect(value != nullptr, "Value pattern missing");
      BSTR text = nullptr; check(value->get_CurrentValue(&text)); std::wstring result(text ? text : L""); SysFreeString(text); return result;
    };
    auto expectText = [&](const wchar_t *text) { waitFor([&] { return find(text) != nullptr; }, "expected text missing"); };
    expectText(L"3 remaining");
    auto first = required(L"Task title");
    auto originalId = automationId(first.Get());
    expect(originalId.rfind(L"eidos-", 0) == 0, "task editor has no Eidos AutomationId");
    RECT before; check(first->get_CurrentBoundingRectangle(&before));
    setValue(first.Get(), L"Plan revised on Windows");
    invoke(L"Reverse order");
    waitFor([&] { RECT after; check(first->get_CurrentBoundingRectangle(&after)); return after.top > before.top; }, "keyed row did not move");
    expect(automationId(first.Get()) == originalId, "retained row AutomationId changed");
    auto idFilter = condition(UIA_AutomationIdPropertyId, originalId.c_str());
    ComPtr<IUIAutomationElement> same;
    check(root->FindFirst(TreeScope_Descendants, idFilter.Get(), &same));
    expect(same != nullptr, "keyed row disappeared from the automation tree");
    BOOL retained = FALSE;
    check(automation->CompareElements(first.Get(), same.Get(), &retained));
    expect(retained && getValue(first.Get()) == L"Plan revised on Windows", "keyed row lost UIA identity or value");
    ComPtr<IUIAutomationTogglePattern> toggle;
    check(required(L"Done")->GetCurrentPatternAs(UIA_TogglePatternId, IID_PPV_ARGS(&toggle)));
    expect(toggle != nullptr, "Toggle pattern missing");
    setValue(required(L"New task").Get(), L"Windows dynamic task"); invoke(L"Add task"); expectText(L"4 remaining");
    expect(getValue(required(L"New task").Get()).empty(), "draft was not cleared");
    check(toggle->Toggle()); expectText(L"3 remaining"); invoke(L"Clear completed");
    waitFor([&] { return count(L"Task title") == 3; }, "completed row not removed");
    setValue(required(L"Filter tasks").Get(), L"Windows dynamic");
    waitFor([&] { return count(L"Task title") == 1; }, "filter failed");
    expect(getValue(required(L"Task title").Get()) == L"Windows dynamic task", "filter selected wrong task");
    auto viewerClass = condition(UIA_ClassNamePropertyId, L"ScrollViewer");
    ComPtr<IUIAutomationTreeWalker> viewers;
    check(automation->CreateTreeWalker(viewerClass.Get(), &viewers));
    auto expectAtTop = [&](const wchar_t *name) {
      waitFor([&] {
        auto item = find(name);
        if (!item) return false;
        ComPtr<IUIAutomationElement> viewer;
        check(viewers->GetParentElement(item.Get(), &viewer));
        if (!viewer || automationId(viewer.Get()).rfind(L"eidos-", 0) != 0) return false;
        RECT viewport{}, content{};
        check(viewer->get_CurrentBoundingRectangle(&viewport));
        check(item->get_CurrentBoundingRectangle(&content));
        return viewport.right > viewport.left && viewport.bottom > viewport.top &&
               content.right > content.left && content.bottom > content.top &&
               content.top >= viewport.top && content.top - viewport.top <= (viewport.bottom - viewport.top) / 8;
      }, "short task content is not at the top of the ScrollViewer");
    };
    expectAtTop(L"Task title");
    setValue(required(L"Filter tasks").Get(), L"no-match-here"); expectText(L"No tasks match your filter.");
    expectAtTop(L"No tasks match your filter.");
    expect(count(L"Task title") == 0, "empty branch retained task rows");
    setValue(required(L"Filter tasks").Get(), L""); waitFor([&] { return count(L"Task title") == 3; }, "filter reset failed");
    invoke(L"Delete"); expectText(L"2 remaining");
    for (int i = 0; i < 20; i++) {
      std::wstring title = L"Scroll task " + std::to_wstring(i);
      setValue(required(L"New task").Get(), title.c_str()); invoke(L"Add task");
      expectText((std::to_wstring(i+3) + L" remaining").c_str());
    }
    expectText(L"22 remaining");
    VARIANT available{};
    available.vt = VT_BOOL;
    available.boolVal = VARIANT_TRUE;
    ComPtr<IUIAutomationCondition> scrollable;
    check(automation->CreatePropertyCondition(UIA_IsScrollPatternAvailablePropertyId, available, &scrollable));
    ComPtr<IUIAutomationScrollPattern> scroll;
    waitFor([&] {
      ComPtr<IUIAutomationElementArray> items;
      check(root->FindAll(TreeScope_Descendants, scrollable.Get(), &items));
      int length = 0;
      check(items->get_Length(&length));
      for (int i = 0; i < length; ++i) {
        ComPtr<IUIAutomationElement> element;
        check(items->GetElement(i, &element));
        if (automationId(element.Get()).rfind(L"eidos-", 0) != 0) continue;
        ComPtr<IUIAutomationScrollPattern> pattern;
        check(element->GetCurrentPatternAs(UIA_ScrollPatternId, IID_PPV_ARGS(&pattern)));
        if (!pattern) continue;
        BOOL vertical = FALSE;
        double visible = 0;
        check(pattern->get_CurrentVerticallyScrollable(&vertical));
        check(pattern->get_CurrentVerticalViewSize(&visible));
        if (vertical && visible > 0 && visible < 100) {
          scroll = pattern;
          return true;
        }
      }
      return false;
    }, "no overflowing WinUI ScrollViewer");
    // A focused editor may be brought back into view on the next layout pass.
    // Scroll via the same page action exposed to assistive technology.
    int pages = 0;
    waitFor([&] {
      double percent = 0;
      check(scroll->get_CurrentVerticalScrollPercent(&percent));
      if (percent >= 99) return true;
      if (pages++ % 6 == 0) {
        check(scroll->Scroll(ScrollAmount_NoAmount, ScrollAmount_LargeIncrement));
      }
      return false;
    }, "WinUI scrolling did not reach the bottom");
    SetWindowPos(app.window, nullptr, 0, 0, 1000, 800, SWP_NOMOVE | SWP_NOZORDER);
    SendMessageW(app.window, WM_SETTINGCHANGE, 0, 0); expectText(L"22 remaining");
    printf("PASS: per-app native UIA edit/add/toggle/clear/filter/empty/delete, retained WinUI UIA element+AutomationId on reorder, ScrollPattern, resize/settings\n");
  } catch (const std::exception &error) { fprintf(stderr, "FAIL: %s\n", error.what()); result = 1; }
  CoUninitialize(); return result;
}
