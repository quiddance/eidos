#pragma once
#include "native_extensions.h"
#include <commctrl.h>
#include <UIAutomation.h>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <set>
#include <string>
#include <vector>
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "uiautomationcore.lib")
#pragma comment(lib, "oleaut32.lib")

namespace eidos_controls {
constexpr int Positions = 1048576;
constexpr UINT QueryMessage = WM_APP + 79;
constexpr wchar_t Property[] = L"EidosBuiltinControl";
struct Reader {
  EidosBytes bytes;
  size_t offset = 0;
  bool valid = true;
  explicit Reader(EidosBytes value) : bytes(value) { valid = value.data && value.len <= 1048576; }
  uint64_t integer(size_t size) {
    if (!valid || size > bytes.len - offset) { valid = false; return 0; }
    uint64_t result = 0;
    for (size_t i = 0; i < size; ++i) result |= uint64_t(bytes.data[offset++]) << (i * 8);
    return result;
  }
  double number() { uint64_t bits = integer(8); double value; std::memcpy(&value, &bits, 8); return value; }
  std::wstring text(size_t size, size_t maximum, bool nonempty) {
    if (!valid || size > maximum || size > bytes.len - offset || (nonempty && !size)) { valid = false; return {}; }
    auto *data = reinterpret_cast<const char *>(bytes.data + offset);
    if (std::memchr(data, 0, size)) { valid = false; return {}; }
    int count = size ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data, (int)size, nullptr, 0) : 0;
    if (size && !count) { valid = false; return {}; }
    std::wstring result(count, L'\0');
    if (count) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data, (int)size, result.data(), count);
    offset += size; return result;
  }
  bool done() const { return valid && offset == bytes.len; }
};
inline void put(uint8_t *bytes, uint64_t value, size_t count) {
  for (size_t i = 0; i < count; ++i) bytes[i] = uint8_t(value >> (i * 8));
}
inline bool enabled(HWND view) {
  for (HWND current = view; current; current = GetParent(current)) if (!IsWindowEnabled(current)) return false;
  return view != nullptr;
}
enum class Kind { Slider, Progress, Choice };
struct RangeProvider;
struct Control {
  std::atomic<HWND> view{nullptr};
  Kind kind;
  EidosNativeCallbacks callbacks{};
  std::wstring label;
  uint64_t revision = 0, menuRevision = 0;
  double min = 0, max = 1, value = 0, step = 0;
  int positions = Positions;
  bool updating = false, indeterminate = false, marquee = false;
  std::vector<std::wstring> keys, labels;
  RangeProvider *provider = nullptr;
  void *appearanceContext = nullptr;
  void (*paintBorder)(void *, HWND, HDC) = nullptr;
};
struct RangeQuery {
  Control *expected;
  bool write = false;
  double min = 0, max = 0, value = 0, step = 0;
  bool enabled = false, indeterminate = false;
  HRESULT result = static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
};
inline bool valid_range(double min, double max, double value, double step) {
  double width = max - min;
  if (!std::isfinite(min) || !std::isfinite(max) || !std::isfinite(value) || !std::isfinite(width)
      || min >= max || value < min || value > max || !std::isfinite(step) || step < 0) return false;
  if (step == 0) return true;
  double magnitude = std::max({std::abs(min), std::abs(max), width});
  double next = std::nextafter(magnitude, INFINITY);
  double spacing = std::isfinite(next) ? next - magnitude : magnitude - std::nextafter(magnitude, 0.);
  return std::ceil(width / step) <= Positions && step >= spacing && min + step > min && max - step < max;
}
inline double increment(double min, double max, double step, bool page) {
  if (step) return step;
  double width = max - min, magnitude = std::max({std::abs(min), std::abs(max), width});
  double next = std::nextafter(magnitude, INFINITY);
  double spacing = std::isfinite(next) ? next - magnitude : magnitude - std::nextafter(magnitude, 0.);
  return std::min(width, std::max(width / (page ? 10. : 100.), spacing));
}
inline double snap(const Control &c, double value) {
  value = std::clamp(value, c.min, c.max);
  if (!c.step) return value;
  double index = std::floor((value - c.min) / c.step);
  double lower = std::clamp(c.min + index * c.step, c.min, c.max);
  double upper = std::clamp(c.min + (index + 1) * c.step, c.min, c.max);
  return value - lower < upper - value ? lower : upper;
}
inline int position(const Control &c, double value) {
  if (c.step) {
    value = snap(c, value);
    return value == c.max ? c.positions : std::clamp((int)std::lround((value - c.min) / c.step), 0, c.positions);
  }
  return std::clamp((int)std::lround((value - c.min) / (c.max - c.min) * c.positions), 0, c.positions);
}
inline double semantic(const Control &c, int index) {
  if (index <= 0) return c.min;
  if (index >= c.positions) return c.max;
  return c.step ? std::min(c.max, c.min + index * c.step) : c.min + (double(index) / c.positions) * (c.max - c.min);
}
inline void raise_value(Control &c, double before);
inline void emit_slider(Control &c, double value) {
  if (c.updating || !enabled(c.view.load())) return;
  value = snap(c, value);
  if (value == c.value) return;
  double before = c.value; c.value = value;
  SendMessageW(c.view.load(), TBM_SETPOS, TRUE, position(c, value));
  uint8_t bytes[16]; uint64_t bits; std::memcpy(&bits, &value, 8);
  put(bytes, c.revision, 8); put(bytes + 8, bits, 8);
  c.callbacks.emit(c.callbacks.context, {bytes, sizeof(bytes)});
  raise_value(c, before);
}
struct RangeProvider final : IRawElementProviderSimple, IRangeValueProvider {
  std::atomic<ULONG> references{1};
  std::shared_ptr<Control> control;
  explicit RangeProvider(std::shared_ptr<Control> state) : control(std::move(state)) {}
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override {
    if (!out) return E_POINTER; *out = nullptr;
    if (iid == __uuidof(IUnknown) || iid == __uuidof(IRawElementProviderSimple)) *out = static_cast<IRawElementProviderSimple *>(this);
    else if (iid == __uuidof(IRangeValueProvider)) *out = static_cast<IRangeValueProvider *>(this);
    else return E_NOINTERFACE;
    AddRef(); return S_OK;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
  ULONG STDMETHODCALLTYPE Release() override { ULONG count = --references; if (!count) delete this; return count; }
  HRESULT query(RangeQuery &request) {
    HWND view = control->view.load();
    if (!view) return UIA_E_ELEMENTNOTAVAILABLE;
    SendMessageW(view, QueryMessage, 0, reinterpret_cast<LPARAM>(&request));
    return request.result;
  }
  HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions *out) override {
    if (!out) return E_POINTER; *out = ProviderOptions_ServerSideProvider; return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID id, IUnknown **out) override {
    if (!out) return E_POINTER; *out = nullptr;
    if (!control->view.load()) return UIA_E_ELEMENTNOTAVAILABLE;
    RangeQuery state{control.get()}; HRESULT result = query(state); if (FAILED(result)) return result;
    if (id == UIA_RangeValuePatternId && !state.indeterminate) { *out = static_cast<IRangeValueProvider *>(this); AddRef(); }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID id, VARIANT *out) override {
    if (!out) return E_POINTER; VariantInit(out);
    RangeQuery state{control.get()}; HRESULT result = query(state); if (FAILED(result)) return result;
    if (id == UIA_NamePropertyId) { out->vt = VT_BSTR; out->bstrVal = SysAllocString(control->label.c_str()); return out->bstrVal ? S_OK : E_OUTOFMEMORY; }
    if (id == UIA_ControlTypePropertyId) { out->vt = VT_I4; out->lVal = control->kind == Kind::Progress ? UIA_ProgressBarControlTypeId : UIA_SliderControlTypeId; }
    else if (id == UIA_ItemStatusPropertyId && state.indeterminate) {
      out->vt = VT_BSTR; out->bstrVal = SysAllocString(L"In progress"); if (!out->bstrVal) return E_OUTOFMEMORY;
    } else if (id == UIA_IsEnabledPropertyId || id == UIA_IsKeyboardFocusablePropertyId || id == UIA_IsControlElementPropertyId || id == UIA_IsContentElementPropertyId || id == UIA_IsRangeValuePatternAvailablePropertyId) {
      bool value = id == UIA_IsEnabledPropertyId ? state.enabled :
          id == UIA_IsKeyboardFocusablePropertyId ? state.enabled && control->kind == Kind::Slider :
          id == UIA_IsRangeValuePatternAvailablePropertyId ? !state.indeterminate : true;
      out->vt = VT_BOOL; out->boolVal = value ? VARIANT_TRUE : VARIANT_FALSE;
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple **out) override {
    if (!out) return E_POINTER; *out = nullptr;
    HWND view = control->view.load(); return view ? UiaHostProviderFromHwnd(view, out) : UIA_E_ELEMENTNOTAVAILABLE;
  }
  HRESULT STDMETHODCALLTYPE SetValue(double value) override {
    RangeQuery state{control.get()}; state.write = true; state.value = value; return query(state);
  }
  HRESULT STDMETHODCALLTYPE get_Value(double *out) override { return number(out, 0); }
  HRESULT STDMETHODCALLTYPE get_Minimum(double *out) override { return number(out, 1); }
  HRESULT STDMETHODCALLTYPE get_Maximum(double *out) override { return number(out, 2); }
  HRESULT STDMETHODCALLTYPE get_SmallChange(double *out) override { return number(out, 3); }
  HRESULT STDMETHODCALLTYPE get_LargeChange(double *out) override { return number(out, 4); }
  HRESULT number(double *out, int field) {
    if (!out) return E_POINTER;
    RangeQuery state{control.get()}; HRESULT result = query(state); if (FAILED(result)) return result;
    if (state.indeterminate) return UIA_E_NOTSUPPORTED;
    *out = field == 0 ? state.value : field == 1 ? state.min : field == 2 ? state.max :
        control->kind == Kind::Progress ? 0. : increment(state.min, state.max, state.step, field == 4);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL *out) override {
    if (!out) return E_POINTER; RangeQuery state{control.get()}; HRESULT result = query(state);
    if (SUCCEEDED(result)) *out = control->kind == Kind::Progress || !state.enabled; return result;
  }
};
inline void raise_value(Control &c, double before) {
  if (!c.provider || before == c.value) return;
  VARIANT oldValue{}, newValue{}; oldValue.vt = newValue.vt = VT_R8;
  oldValue.dblVal = before; newValue.dblVal = c.value;
  UiaRaiseAutomationPropertyChangedEvent(c.provider, UIA_RangeValueValuePropertyId, oldValue, newValue);
}
inline void raise_number(Control &c, PROPERTYID property, double before, double after) {
  if (!c.provider || before == after) return;
  VARIANT oldValue{}, newValue{}; oldValue.vt = newValue.vt = VT_R8;
  oldValue.dblVal = before; newValue.dblVal = after;
  UiaRaiseAutomationPropertyChangedEvent(c.provider, property, oldValue, newValue);
}
inline void raise_boolean(Control &c, PROPERTYID property, bool before, bool after) {
  if (!c.provider || before == after) return;
  VARIANT oldValue{}, newValue{}; oldValue.vt = newValue.vt = VT_BOOL;
  oldValue.boolVal = before ? VARIANT_TRUE : VARIANT_FALSE; newValue.boolVal = after ? VARIANT_TRUE : VARIANT_FALSE;
  UiaRaiseAutomationPropertyChangedEvent(c.provider, property, oldValue, newValue);
}
inline void sync_marquee(Control &c) {
  bool active = c.indeterminate && IsWindowVisible(c.view.load());
  if (active != c.marquee) { c.marquee = active; SendMessageW(c.view.load(), PBM_SETMARQUEE, active, 0); }
}
inline LRESULT CALLBACK subclass(HWND view, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR data) {
  auto &c = *reinterpret_cast<Control *>(data);
  if (message == WM_KEYDOWN && c.kind == Kind::Slider && enabled(view)) {
    bool backward = wparam == VK_LEFT || wparam == VK_DOWN || wparam == VK_PRIOR;
    bool forward = wparam == VK_RIGHT || wparam == VK_UP || wparam == VK_NEXT;
    if (backward || forward || wparam == VK_HOME || wparam == VK_END) {
      double next;
      if (wparam == VK_HOME) next = c.min;
      else if (wparam == VK_END) next = c.max;
      else {
        double change = increment(c.min, c.max, c.step, wparam == VK_PRIOR || wparam == VK_NEXT);
        next = c.value + (forward ? change : -change);
        if (next == c.value) next = std::nextafter(c.value, forward ? c.max : c.min);
      }
      emit_slider(c, next); return 0;
    }
  }
  if (message == QueryMessage) {
    auto &q = *reinterpret_cast<RangeQuery *>(lparam);
    if (q.expected != &c || c.kind == Kind::Choice) return 0;
    q.enabled = enabled(view);
    q.indeterminate = c.indeterminate;
    if (q.write) {
      if (c.kind == Kind::Progress) { q.result = UIA_E_NOTSUPPORTED; return 0; }
      if (!q.enabled) { q.result = UIA_E_ELEMENTNOTENABLED; return 0; }
      if (!std::isfinite(q.value) || q.value < c.min || q.value > c.max) { q.result = E_INVALIDARG; return 0; }
      emit_slider(c, q.value);
    }
    q.min = c.min; q.max = c.max; q.value = c.value; q.step = c.step; q.result = S_OK; return 0;
  }
  if (message == WM_GETOBJECT && static_cast<LONG>(lparam) == UiaRootObjectId && c.provider)
    return UiaReturnRawElementProvider(view, wparam, lparam, c.provider);
  LRESULT result = DefSubclassProc(view, message, wparam, lparam);
  if (message == WM_ENABLE) raise_boolean(c, UIA_IsEnabledPropertyId, !bool(wparam), bool(wparam));
  if (c.kind == Kind::Progress && (message == WM_SHOWWINDOW || message == WM_WINDOWPOSCHANGED)) sync_marquee(c);
  if (c.paintBorder && (message == WM_PAINT || message == WM_PRINTCLIENT)) {
    HDC dc = message == WM_PRINTCLIENT ? (HDC)wparam : GetDC(view);
    c.paintBorder(c.appearanceContext, view, dc);
    if (message == WM_PAINT) ReleaseDC(view, dc);
  }
  return result;
}
inline bool update(void *state, EidosBytes bytes) {
  auto &c = **static_cast<std::shared_ptr<Control> *>(state);
  Reader reader(bytes);
  if (c.kind == Kind::Slider) {
    auto revision = reader.integer(8);
    double min = reader.number(), max = reader.number(), value = reader.number(), step = reader.number();
    if (!reader.done() || !revision || !valid_range(min, max, value, step)) return false;
    double before = c.value, oldMin = c.min, oldMax = c.max;
    c.updating = true; c.revision = revision; c.min = min; c.max = max; c.value = value; c.step = step;
    c.positions = step ? (int)std::ceil((max - min) / step) : Positions;
    SendMessageW(c.view.load(), TBM_SETRANGEMIN, FALSE, 0);
    SendMessageW(c.view.load(), TBM_SETRANGEMAX, FALSE, c.positions);
    SendMessageW(c.view.load(), TBM_SETLINESIZE, 0, step ? 1 : std::max(1, c.positions / 100));
    SendMessageW(c.view.load(), TBM_SETPAGESIZE, 0, std::max(1, c.positions / 10));
    SendMessageW(c.view.load(), TBM_SETPOS, TRUE, position(c, value));
    c.updating = false;
    raise_value(c, before);
    raise_number(c, UIA_RangeValueMinimumPropertyId, oldMin, c.min);
    raise_number(c, UIA_RangeValueMaximumPropertyId, oldMax, c.max);
  } else if (c.kind == Kind::Progress) {
    auto mode = reader.integer(4); double value = reader.number();
    if (!reader.done() || mode > 1 || !std::isfinite(value) || value < 0 || value > 1 || (mode == 1 && value != 0)) return false;
    double before = c.value; bool wasIndeterminate = c.indeterminate;
    c.value = value; c.indeterminate = mode == 1;
    raise_boolean(c, UIA_IsRangeValuePatternAvailablePropertyId, !wasIndeterminate, !c.indeterminate);
    LONG_PTR style = GetWindowLongPtrW(c.view.load(), GWL_STYLE);
    SetWindowLongPtrW(c.view.load(), GWL_STYLE, c.indeterminate ? style | PBS_MARQUEE : style & ~PBS_MARQUEE);
    sync_marquee(c);
    if (!c.indeterminate) {
      SendMessageW(c.view.load(), PBM_SETRANGE32, 0, Positions); SendMessageW(c.view.load(), PBM_SETPOS, (WPARAM)std::lround(value * Positions), 0);
      if (before != value) raise_value(c, before);
    }
  } else {
    auto revision = reader.integer(8), count = reader.integer(4), selected = reader.integer(4);
    if (!revision || count > 4096 || (selected != UINT32_MAX && selected >= count)) return false;
    std::vector<std::wstring> keys, labels; std::set<std::wstring> unique;
    for (uint64_t i = 0; i < count && reader.valid; ++i) {
      size_t keySize = reader.integer(4), labelSize = reader.integer(4);
      auto key = reader.text(keySize, 256, true), label = reader.text(labelSize, 4096, false);
      if (!unique.insert(key).second) return false;
      keys.push_back(std::move(key)); labels.push_back(std::move(label));
    }
    if (!reader.done()) return false;
    bool changed = keys != c.keys || labels != c.labels;
    if (c.revision && revision == c.revision && changed) return false;
    c.updating = true;
    if (changed) {
      SendMessageW(c.view.load(), CB_SHOWDROPDOWN, FALSE, 0);
      SendMessageW(c.view.load(), CB_RESETCONTENT, 0, 0);
      for (const auto &label : labels) if (SendMessageW(c.view.load(), CB_ADDSTRING, 0, (LPARAM)label.c_str()) < 0) { c.updating = false; return false; }
      c.menuRevision = revision;
    }
    c.revision = revision; c.keys = std::move(keys); c.labels = std::move(labels);
    SendMessageW(c.view.load(), CB_SETCURSEL, selected == UINT32_MAX ? -1 : selected, 0);
    c.updating = false;
  }
  return true;
}
inline EidosUiSize measure(void *state, float width, float) {
  auto &c = **static_cast<std::shared_ptr<Control> *>(state);
  float scale = GetDpiForWindow(c.view.load()) / 96.f;
  if (c.kind == Kind::Choice) {
    HDC dc = GetDC(c.view.load()); HGDIOBJ old = SelectObject(dc, (HFONT)SendMessageW(c.view.load(), WM_GETFONT, 0, 0));
    TEXTMETRICW metrics{}; GetTextMetricsW(dc, &metrics); int natural = 80;
    int count = (int)SendMessageW(c.view.load(), CB_GETCOUNT, 0, 0);
    for (int i = 0; i < count; ++i) {
      int length = (int)SendMessageW(c.view.load(), CB_GETLBTEXTLEN, i, 0);
      if (length < 0) continue;
      std::wstring text(length + 1, L'\0'); SendMessageW(c.view.load(), CB_GETLBTEXT, i, (LPARAM)text.data());
      SIZE size{}; GetTextExtentPoint32W(dc, text.data(), length, &size); natural = std::max(natural, (int)size.cx);
    }
    SelectObject(dc, old); ReleaseDC(c.view.load(), dc);
    return {width < 0 ? natural / scale + 32 : std::min(width, natural / scale + 32), metrics.tmHeight / scale + 12};
  }
  return {width < 0 ? 240.f : std::min(width, 240.f), c.kind == Kind::Slider ? 32.f : 16.f};
}
inline void tag_choice_parts(HWND view, bool remove = false) {
  auto *c = reinterpret_cast<Control *>(GetPropW(view, Property));
  if (!c || c->kind != Kind::Choice) return;
  COMBOBOXINFO info{sizeof(info)}; if (!GetComboBoxInfo(view, &info)) return;
  HANDLE token = GetPropW(view, L"EidosNode");
  for (HWND child : {info.hwndItem, info.hwndList}) {
    if (!child || child == view) continue;
    if (remove) { if (GetPropW(child, L"EidosNode") == token) RemovePropW(child, L"EidosNode"); }
    else if (token) SetPropW(child, L"EidosNode", token);
  }
}
inline void dispose(void *state) {
  auto *owned = static_cast<std::shared_ptr<Control> *>(state); auto &c = **owned;
  HWND view = c.view.load();
  if (c.kind == Kind::Progress) SendMessageW(view, PBM_SETMARQUEE, FALSE, 0);
  tag_choice_parts(view, true);
  RemoveWindowSubclass(view, subclass, 1); RemovePropW(view, Property); c.view.store(nullptr);
  if (c.provider) { UiaDisconnectProvider(c.provider); c.provider->Release(); c.provider = nullptr; }
  delete owned;
}
inline bool create(Kind kind, HWND parent, EidosBytes label, EidosBytes properties, EidosNativeCallbacks callbacks, EidosNativeView *out) {
  INITCOMMONCONTROLSEX classes{sizeof(classes), ICC_BAR_CLASSES | ICC_PROGRESS_CLASS};
  if (!InitCommonControlsEx(&classes)) return false;
  Reader text(label); auto name = text.text(label.len, 1048576, false); if (!text.done()) return false;
  auto c = std::make_shared<Control>(); c->kind = kind; c->callbacks = callbacks; c->label = std::move(name);
  const wchar_t *type = kind == Kind::Slider ? TRACKBAR_CLASSW : kind == Kind::Progress ? PROGRESS_CLASSW : WC_COMBOBOXW;
  DWORD style = WS_CHILD | WS_VISIBLE | (kind == Kind::Progress ? 0 : WS_TABSTOP) |
                (kind == Kind::Slider ? TBS_HORZ | TBS_NOTICKS : kind == Kind::Choice ? CBS_DROPDOWNLIST | WS_VSCROLL : 0);
  HWND view = CreateWindowExW(0, type, L"", style, 0, 0, 0, 0, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
  if (!view) return false; c->view.store(view);
  auto *owned = new std::shared_ptr<Control>(c);
  if (!SetPropW(view, Property, c.get()) || !SetWindowSubclass(view, subclass, 1, (DWORD_PTR)c.get()) || !update(owned, properties)) {
    RemoveWindowSubclass(view, subclass, 1); RemovePropW(view, Property); delete owned; DestroyWindow(view); return false;
  }
  if (kind != Kind::Choice) c->provider = new RangeProvider(c);
  if (kind == Kind::Choice) SendMessageW(view, CB_SETMINVISIBLE, 8, 0);
  *out = {view, owned, update, measure, dispose}; return true;
}
inline bool slider(void *, HWND p, EidosBytes l, EidosBytes b, EidosNativeCallbacks c, EidosNativeView *o) { return create(Kind::Slider, p, l, b, c, o); }
inline bool progress(void *, HWND p, EidosBytes l, EidosBytes b, EidosNativeCallbacks c, EidosNativeView *o) { return create(Kind::Progress, p, l, b, c, o); }
inline bool choice(void *, HWND p, EidosBytes l, EidosBytes b, EidosNativeCallbacks c, EidosNativeView *o) { return create(Kind::Choice, p, l, b, c, o); }
inline EidosNativeFactory factory(const std::string &name, uint32_t version) {
  if (version != 1) return nullptr;
  if (name == "dev.eidos.slider") return slider;
  if (name == "dev.eidos.progress") return progress;
  if (name == "dev.eidos.choice") return choice;
  return nullptr;
}
inline bool notification(HWND view, UINT message, int code) {
  auto *c = reinterpret_cast<Control *>(GetPropW(view, Property));
  if (!c) return false;
  if (c->updating || !enabled(view)) return true;
  if (message == WM_HSCROLL && c->kind == Kind::Slider) emit_slider(*c, semantic(*c, (int)SendMessageW(view, TBM_GETPOS, 0, 0)));
  if (message == WM_COMMAND && c->kind == Kind::Choice) {
    if (code == CBN_DROPDOWN) { c->menuRevision = c->revision; tag_choice_parts(view); }
    if (code == CBN_SELCHANGE) {
      auto index = SendMessageW(view, CB_GETCURSEL, 0, 0);
      if (index >= 0 && (size_t)index < c->keys.size()) {
        uint8_t bytes[12]; put(bytes, c->menuRevision, 8); put(bytes + 8, (uint32_t)index, 4);
        c->callbacks.emit(c->callbacks.context, {bytes, sizeof(bytes)});
      }
    }
  }
  return true;
}
} // namespace eidos_controls
