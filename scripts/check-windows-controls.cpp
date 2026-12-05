#define EIDOS_EXTERNAL_HOST
#include "main.cpp"
#include <cassert>
#include <cstdio>

using namespace eidos_controls;
static std::vector<uint8_t> slider_bytes(uint64_t revision, double min, double max, double value, double step) {
  std::vector<uint8_t> bytes(40); put(bytes.data(), revision, 8);
  double values[]{min, max, value, step};
  for (size_t i = 0; i < 4; ++i) { uint64_t bits; std::memcpy(&bits, &values[i], 8); put(bytes.data() + 8 + i * 8, bits, 8); }
  return bytes;
}
static std::vector<uint8_t> choice_bytes(uint64_t revision, bool reversed) {
  std::vector<uint8_t> bytes(16); put(bytes.data(), revision, 8); put(bytes.data() + 8, 2, 4); put(bytes.data() + 12, 0, 4);
  for (const char *text : reversed ? std::vector<const char *> {"b", "a"} : std::vector<const char *> {"a", "b"}) {
    size_t offset = bytes.size(); bytes.resize(offset + 10); put(bytes.data() + offset, 1, 4); put(bytes.data() + offset + 4, 1, 4);
    bytes[offset + 8] = bytes[offset + 9] = (uint8_t)*text;
  }
  return bytes;
}
static EidosBytes bytes(const std::vector<uint8_t> &value) { return {value.data(), value.size()}; }
static Control *find_control(EidosHost *host, Kind kind) {
  for (auto &entry : host->nodes) {
    auto *control = reinterpret_cast<Control *>(GetPropW(entry.second.view, Property));
    if (control && control->kind == kind) return control;
  }
  std::abort();
}
static HWND find_text(EidosHost *host, const wchar_t *text) {
  for (auto &entry : host->nodes) if (readText(entry.second.view) == text) return entry.second.view;
  std::abort();
}
static void click(EidosHost *host, const wchar_t *label) {
  SendMessageW(find_text(host, label), BM_CLICK, 0, 0); eidos_windows_host_drain(host);
}
static int overridden = 0;
static bool override_slider(void *, HWND parent, EidosBytes label, EidosBytes props, EidosNativeCallbacks callbacks, EidosNativeView *out) {
  ++overridden; return eidos_controls::slider(nullptr, parent, label, props, callbacks, out);
}
int main() {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  assert(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
  HWND parent = CreateWindowExW(0, L"STATIC", L"Controls fixture", WS_OVERLAPPEDWINDOW, 0, 0, 640, 800, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
  assert(parent);
  EidosNativeRegistry registry;
  auto *host = eidos_windows_host_create(parent, eidos_app_create(), &registry);
  assert(host); assert(eidos_windows_host_resize(host, 640, 800)); assert(eidos_windows_host_drain(host));
  Control *range = find_control(host, Kind::Slider);
  auto *provider = range->provider; assert(provider);
  double value; assert(SUCCEEDED(provider->get_Minimum(&value)) && value == -1.);
  assert(SUCCEEDED(provider->get_Maximum(&value)) && value == 1.);
  assert(SUCCEEDED(provider->get_Value(&value)) && value == 0.);
  IRawElementProviderSimple *native = nullptr;
  assert(SUCCEEDED(provider->get_HostRawElementProvider(&native)) && native); native->Release();
  VARIANT name{}; assert(SUCCEEDED(provider->GetPropertyValue(UIA_NamePropertyId, &name)));
  assert(name.vt == VT_BSTR && std::wstring(name.bstrVal) == L"Adjustment"); VariantClear(&name);
  assert(SUCCEEDED(provider->SetValue(-0.3))); eidos_windows_host_drain(host);
  assert(SUCCEEDED(provider->get_Value(&value)) && value == -0.25);
  assert(provider->SetValue(2.) == E_INVALIDARG);
  assert(SUCCEEDED(provider->SetValue(1.))); eidos_windows_host_drain(host);
  assert(SUCCEEDED(provider->get_Value(&value)) && value == 1.);
  click(host, L"Enable controls");
  BOOL readOnly = FALSE; assert(SUCCEEDED(provider->get_IsReadOnly(&readOnly)) && readOnly);
  assert(provider->SetValue(0.) == UIA_E_ELEMENTNOTENABLED);
  click(host, L"Enable controls");
  SendMessageW(range->view.load(), TBM_SETPOS, TRUE, 0);
  SendMessageW(GetParent(range->view.load()), WM_HSCROLL, TB_THUMBPOSITION, (LPARAM)range->view.load());
  eidos_windows_host_drain(host);
  assert(SUCCEEDED(provider->get_Value(&value)) && value == -1.);
  assert(!factory("dev.eidos.slider", 2));
  assert(!valid_range(1e16, 1e16 + 20, 1e16, 1.5));
  assert(valid_range(0, 1, .35, .1));

  std::vector<std::vector<uint8_t>> events;
  EidosNativeCallbacks callbacks{&events, [](void *context, EidosBytes payload) {
    static_cast<std::vector<std::vector<uint8_t>> *>(context)->emplace_back(payload.data, payload.data + payload.len);
  }, [](void *) {}};
  EidosNativeView tinyRange{};
  const uint8_t rangeLabel[] = {'R'};
  auto tiny = slider_bytes(1, 1e16, std::nextafter(1e16, INFINITY), 1e16, 0);
  assert(slider(nullptr, parent, {rangeLabel, 1}, bytes(tiny), callbacks, &tinyRange));
  auto *tinyControl = reinterpret_cast<Control *>(GetPropW(tinyRange.view, Property));
  assert(SUCCEEDED(tinyControl->provider->get_SmallChange(&value)) && value > 0.);
  SendMessageW(tinyRange.view, WM_KEYDOWN, VK_RIGHT, 0);
  assert(tinyControl->value == tinyControl->max);
  tiny = slider_bytes(2, 1e-300, std::nextafter(1e-300, INFINITY), 1e-300, 0);
  assert(tinyRange.update(tinyRange.state, bytes(tiny)));
  SendMessageW(tinyRange.view, WM_KEYDOWN, VK_RIGHT, 0);
  assert(tinyControl->value == tinyControl->max);
  tinyRange.dispose(tinyRange.state); DestroyWindow(tinyRange.view);
  events.clear();
  EidosNativeView choiceView{};
  auto initial = choice_bytes(7, false);
  const uint8_t label[] = {'C'};
  assert(choice(nullptr, parent, {label, 1}, bytes(initial), callbacks, &choiceView));
  assert(events.empty());
  SendMessageW(choiceView.view, CB_SETCURSEL, 1, 0);
  assert(notification(choiceView.view, WM_COMMAND, CBN_SELCHANGE));
  assert(events.size() == 1 && events[0][0] == 7 && events[0][8] == 1);
  auto replacement = choice_bytes(8, true); assert(choiceView.update(choiceView.state, bytes(replacement)));
  assert(events.size() == 1 && events[0][0] == 7);
  replacement.push_back(0); assert(!choiceView.update(choiceView.state, bytes(replacement)));
  choiceView.dispose(choiceView.state); DestroyWindow(choiceView.view);

  Control *activity = find_control(host, Kind::Progress);
  HWND progressView = activity->view.load();
  auto *progressProvider = activity->provider;
  assert(SUCCEEDED(progressProvider->get_Minimum(&value)) && value == 0.);
  assert(SUCCEEDED(progressProvider->get_Maximum(&value)) && value == 1.);
  assert(SUCCEEDED(progressProvider->get_Value(&value)) && value == .25);
  assert(SUCCEEDED(progressProvider->get_IsReadOnly(&readOnly)) && readOnly);
  assert(progressProvider->SetValue(.5) == UIA_E_NOTSUPPORTED);
  VARIANT role{}; assert(SUCCEEDED(progressProvider->GetPropertyValue(UIA_ControlTypePropertyId, &role)));
  assert(role.vt == VT_I4 && role.lVal == UIA_ProgressBarControlTypeId); VariantClear(&role);
  click(host, L"Indeterminate progress");
  assert(activity->indeterminate && !activity->marquee); // Hidden parent: no native animation.
  IUnknown *pattern = nullptr;
  assert(SUCCEEDED(progressProvider->GetPatternProvider(UIA_RangeValuePatternId, &pattern)) && !pattern);
  assert(progressProvider->get_Value(&value) == UIA_E_NOTSUPPORTED);
  click(host, L"Indeterminate progress");
  assert(!activity->indeterminate && !activity->marquee);
  assert(IsWindow(progressView));

  provider->AddRef();
  click(host, L"Mount controls");
  assert(provider->get_Value(&value) == UIA_E_ELEMENTNOTAVAILABLE);
  pattern = reinterpret_cast<IUnknown *>(1);
  assert(provider->GetPatternProvider(UIA_RangeValuePatternId, &pattern) == UIA_E_ELEMENTNOTAVAILABLE && !pattern);
  provider->Release();
  eidos_windows_host_dispose(host);
  registry.add("dev.eidos.slider", 1, override_slider);
  host = eidos_windows_host_create(parent, eidos_app_create(), &registry);
  assert(host && overridden == 1); eidos_windows_host_dispose(host);
  DestroyWindow(parent); CoUninitialize();
  puts("PASS: hidden embedded controls, semantic UIA range/actions, disabled state, fractional steps, stale choice payload, override and disposal");
}
