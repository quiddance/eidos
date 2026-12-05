#pragma once
#include "native_extensions.h"
#include <wincodec.h>
#include <wrl/client.h>
#include <UIAutomation.h>
#include <commctrl.h>
#include <gdiplus.h>
#include <atomic>
#include <mutex>
#include <deque>
#include <memory>
#include <vector>
#include <unordered_map>
#include <algorithm>
#include <cstring>
#include <stdexcept>
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "uiautomationcore.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "comctl32.lib")

namespace eidos_images {
using Microsoft::WRL::ComPtr;
inline uint64_t get(const uint8_t *p, unsigned n) { uint64_t v = 0; for (unsigned i = 0; i < n; i++) v |= uint64_t(p[i]) << (i * 8); return v; }
inline void put(uint8_t *p, uint64_t v, unsigned n) { for (unsigned i = 0; i < n; i++) p[i] = uint8_t(v >> (i * 8)); }
inline uint32_t be(const uint8_t *p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
inline unsigned dimensions(unsigned format, const uint8_t *p, size_t n, uint32_t &w, uint32_t &h) {
  if (format == 1) {
    const uint8_t signature[]{137,80,78,71,13,10,26,10};
    if (n < 24 || std::memcmp(p, signature, 8) || be(p + 8) != 13 || std::memcmp(p + 12, "IHDR", 4)) return 1;
    w = be(p + 16); h = be(p + 20);
  } else if (format == 2) {
    if (n < 4 || p[0] != 255 || p[1] != 216) return 1;
    size_t at = 2; bool found = false;
    while (at < n) {
      if (p[at++] != 255) return 1;
      while (at < n && p[at] == 255) at++;
      if (at == n) return 1;
      unsigned marker = p[at++];
      if (marker == 217 || marker == 218) break;
      if (marker == 1 || (marker >= 208 && marker <= 215)) continue;
      if (n - at < 2) return 1;
      size_t length = size_t(p[at]) << 8 | p[at + 1];
      if (length < 2 || length > n - at) return 1;
      if (marker >= 192 && marker <= 207 && marker != 196 && marker != 200 && marker != 204) {
        if (length < 8) return 1;
        h = uint32_t(p[at + 3]) << 8 | p[at + 4]; w = uint32_t(p[at + 5]) << 8 | p[at + 6]; found = true; break;
      }
      at += length;
    }
    if (!found) return 1;
  } else return 2;
  if (!w || !h) return 1;
  return w > 8192 || h > 8192 || uint64_t(w) * h > 16777216 ? 3 : 0;
}
struct Resource {
  uint32_t id = 0, format = 0, width = 0, height = 0, state = 0, error = 0;
  std::atomic<bool> released{false};
  bool accepted = false;
  size_t reserved = 0;
  std::vector<uint8_t> encoded, pixels;
};
struct Pool;
struct View;
struct Accessibility {
  std::mutex mutex;
  HWND window = nullptr;
  bool decorative = true;
  std::wstring description;
};
struct Provider final : IRawElementProviderSimple {
  std::atomic<ULONG> refs{1}; std::shared_ptr<Accessibility> state;
  explicit Provider(std::shared_ptr<Accessibility> value) : state(std::move(value)) {}
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override {
    if (!out) return E_POINTER; *out = nullptr;
    if (iid == IID_IUnknown || iid == __uuidof(IRawElementProviderSimple)) { *out = static_cast<IRawElementProviderSimple *>(this); AddRef(); return S_OK; }
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
  ULONG STDMETHODCALLTYPE Release() override { ULONG n = --refs; if (!n) delete this; return n; }
  HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions *out) override { if (!out) return E_POINTER; *out = ProviderOptions_ServerSideProvider; return S_OK; }
  HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID, IUnknown **out) override { if (!out) return E_POINTER; *out = nullptr; return S_OK; }
  HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID id, VARIANT *out) override {
    if (!out) return E_POINTER; VariantInit(out); std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->window) return UIA_E_ELEMENTNOTAVAILABLE;
    if (id == UIA_NamePropertyId) { out->vt = VT_BSTR; out->bstrVal = SysAllocString(state->description.c_str()); if (!out->bstrVal) return E_OUTOFMEMORY; }
    else if (id == UIA_ControlTypePropertyId) { out->vt = VT_I4; out->lVal = UIA_ImageControlTypeId; }
    else if (id == UIA_IsControlElementPropertyId || id == UIA_IsContentElementPropertyId || id == UIA_IsKeyboardFocusablePropertyId) {
      out->vt = VT_BOOL; out->boolVal = id != UIA_IsKeyboardFocusablePropertyId && !state->decorative ? VARIANT_TRUE : VARIANT_FALSE;
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple **out) override {
    if (!out) return E_POINTER; *out = nullptr; HWND window;
    { std::lock_guard<std::mutex> lock(state->mutex); window = state->window; }
    return window ? UiaHostProviderFromHwnd(window, out) : UIA_E_ELEMENTNOTAVAILABLE;
  }
};
struct View {
  std::shared_ptr<Pool> pool;
  std::shared_ptr<Resource> resource;
  std::shared_ptr<Accessibility> accessibility = std::make_shared<Accessibility>();
  Provider *provider = nullptr;
  HWND window = nullptr;
  uint64_t revision = 0;
  uint32_t fit = 0, sent = 0;
  EidosNativeCallbacks callbacks{};
  void *appearanceContext = nullptr;
  void (*paintAppearance)(void *, HWND, HDC, bool) = nullptr;
};
inline void decode(Resource &r) {
  HRESULT apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  if (FAILED(apartment)) { r.error = 5; return; }
  struct Apartment { ~Apartment() { CoUninitialize(); } } apartmentGuard;
  ComPtr<IWICImagingFactory> factory; ComPtr<IWICStream> stream;
  ComPtr<IWICBitmapDecoder> decoder; ComPtr<IWICBitmapFrameDecode> frame;
  ComPtr<IWICFormatConverter> converter;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) { r.error = 5; return; }
  if (FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromMemory(r.encoded.data(), (DWORD)r.encoded.size())) ||
      FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) || FAILED(decoder->GetFrame(0, &frame))) { r.error = 1; return; }
  GUID container{}; UINT w = 0, h = 0;
  if (FAILED(decoder->GetContainerFormat(&container)) || container != (r.format == 1 ? GUID_ContainerFormatPng : GUID_ContainerFormatJpeg)) { r.error = 2; return; }
  if (FAILED(frame->GetSize(&w, &h)) || w != r.width || h != r.height) { r.error = 1; return; }
  unsigned orientation = 1; ComPtr<IWICMetadataQueryReader> metadata;
  if (r.format == 2 && SUCCEEDED(frame->GetMetadataQueryReader(&metadata))) {
    PROPVARIANT value; PropVariantInit(&value);
    if (SUCCEEDED(metadata->GetMetadataByName(L"/app1/ifd/{ushort=274}", &value)) && value.vt == VT_UI2 && value.uiVal >= 1 && value.uiVal <= 8) orientation = value.uiVal;
    PropVariantClear(&value);
  }
  if (r.released) return;
  if (FAILED(factory->CreateFormatConverter(&converter)) || FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) { r.error = 1; return; }
  size_t bytes = size_t(w) * h * 4;
  std::vector<uint8_t> raw(bytes);
  if (FAILED(converter->CopyPixels(nullptr, w * 4, (UINT)bytes, raw.data()))) { r.error = 1; return; }
  if (r.released) return;
  if (orientation == 1) { r.pixels = std::move(raw); return; }
  unsigned ow = orientation >= 5 ? h : w, oh = orientation >= 5 ? w : h;
  r.pixels.resize(bytes);
  for (unsigned y = 0; y < h; y++) {
    if (r.released) { std::vector<uint8_t>().swap(r.pixels); return; }
    for (unsigned x = 0; x < w; x++) {
      unsigned dx = x, dy = y;
      switch (orientation) {
      case 2: dx = w - 1 - x; break;
      case 3: dx = w - 1 - x; dy = h - 1 - y; break;
      case 4: dy = h - 1 - y; break;
      case 5: dx = y; dy = x; break;
      case 6: dx = h - 1 - y; dy = x; break;
      case 7: dx = h - 1 - y; dy = w - 1 - x; break;
      case 8: dx = y; dy = w - 1 - x; break;
      }
      std::memcpy(r.pixels.data() + (size_t(dy) * ow + dx) * 4, raw.data() + (size_t(y) * w + x) * 4, 4);
    }
  }
  r.width = ow; r.height = oh;
}
struct Pool : std::enable_shared_from_this<Pool> {
  std::mutex mutex, budget;
  bool closed = false, finished = false, draining = false;
  HWND root;
  UINT_PTR generation;
  bool (*ready)(HWND, UINT_PTR);
  std::unordered_map<uint32_t, std::shared_ptr<Resource>> resources;
  std::vector<View *> views;
  std::deque<std::shared_ptr<Resource>> queue;
  std::shared_ptr<Resource> active;
  size_t encoded = 0, decoded = 0, accepted = 0;
  Pool(HWND window, UINT_PTR token, bool (*canRun)(HWND, UINT_PTR)) : root(window), generation(token), ready(canRun) {}
  void forget(Resource &r) {
    encoded -= r.encoded.size(); std::vector<uint8_t>().swap(r.encoded);
    { std::lock_guard<std::mutex> lock(budget); decoded -= r.reserved; r.reserved = 0; }
    if (r.accepted) { accepted--; r.accepted = false; }
  }
  void capture(const EidosCommand &c) {
    if (c.op == 12) {
      if (c.text.len) throw std::runtime_error("image release payload is not empty");
      auto found = resources.find(c.id); if (found == resources.end()) return;
      auto r = found->second; r->released = true;
      if (r != active) { queue.erase(std::remove(queue.begin(), queue.end(), r), queue.end()); forget(*r); }
      resources.erase(found); return;
    }
    if (!c.id || resources.count(c.id)) throw std::runtime_error("invalid or duplicate image resource ID");
    auto r = std::make_shared<Resource>(); r->id = c.id; r->format = c.kind;
    r->error = c.index != 1 ? 2 : !c.text.data || !c.text.len ? 1 : c.text.len > 16777216 ? 3 : (c.kind != 1 && c.kind != 2) ? 2 : 0;
    if (!r->error && (accepted >= 256 || queue.size() >= 64 || c.text.len > 67108864 - encoded)) r->error = 4;
    if (!r->error) {
      try { r->encoded.assign(c.text.data, c.text.data + c.text.len); }
      catch (const std::bad_alloc &) { r->error = 4; }
      if (!r->error) { encoded += r->encoded.size(); accepted++; r->accepted = true; queue.push_back(r); }
    }
    if (r->error) r->state = 2;
    resources.emplace(c.id, std::move(r));
  }
  void notify(View &v) {
    auto r = v.resource; if (!r || r->released || (v.sent & (1u << r->state))) return;
    v.sent |= 1u << r->state;
    uint8_t bytes[28]{}; put(bytes, r->id, 4); put(bytes + 4, v.revision, 8); put(bytes + 12, r->state, 4);
    if (r->state == 1) { put(bytes + 16, r->width, 4); put(bytes + 20, r->height, 4); }
    if (r->state == 2) put(bytes + 24, r->error, 4);
    v.callbacks.emit(v.callbacks.context, {bytes, sizeof bytes});
    if (r->state) { InvalidateRect(v.window, nullptr, TRUE); v.callbacks.invalidate(v.callbacks.context); }
  }
  void drain() {
    if (draining || !ready(root, generation)) return;
    { std::lock_guard<std::mutex> lock(mutex); if (closed) return;
      if (finished) {
        auto r = std::move(active); finished = false; forget(*r);
        if (!r->released) {
          if (!r->error && !r->pixels.empty()) { { std::lock_guard<std::mutex> budgetLock(budget); r->reserved = r->pixels.size(); decoded += r->reserved; } r->accepted = true; accepted++; r->state = 1; }
          else { r->state = 2; if (!r->error) r->error = 6; std::vector<uint8_t>().swap(r->pixels); }
        }
      }
    }
    draining = true;
    for (auto *v : views) notify(*v);
    while (!active && !queue.empty()) {
      auto r = queue.front(); queue.pop_front(); active = r;
      struct Job { std::shared_ptr<Pool> pool; std::shared_ptr<Resource> resource; };
      try {
        auto job = std::make_unique<Job>(Job{shared_from_this(), r});
        bool submitted = TrySubmitThreadpoolCallback([](PTP_CALLBACK_INSTANCE, void *context) {
          std::unique_ptr<Job> job(static_cast<Job *>(context));
          auto &self = job->pool; auto &r = job->resource;
          try {
            if (!r->released) {
              r->error = dimensions(r->format, r->encoded.data(), r->encoded.size(), r->width, r->height);
              if (!r->error) {
                size_t reserve = size_t(r->width) * r->height * 8;
                std::lock_guard<std::mutex> budgetLock(self->budget);
                if (reserve > 134217728 - self->decoded) r->error = 4;
                else { r->reserved = reserve; self->decoded += reserve; }
              }
              if (!r->error && !r->released) decode(*r);
            }
          } catch (const std::bad_alloc &) { r->error = 4; }
          catch (...) { r->error = 6; }
          std::lock_guard<std::mutex> lock(self->mutex);
          if (self->closed) { self->active.reset(); return; }
          self->finished = true;
          // Only the generation is posted; the pool owns undelivered results.
          PostMessageW(self->root, WM_APP + 2, self->generation, 0);
        }, job.get(), nullptr) != FALSE;
        if (submitted) job.release();
        else { active.reset(); forget(*r); r->state = 2; r->error = 5; }
      } catch (...) { active.reset(); forget(*r); r->state = 2; r->error = 5; }
    }
    for (auto *v : views) notify(*v);
    draining = false;
  }
  void close() {
    std::lock_guard<std::mutex> lock(mutex); closed = true;
    if (active) active->released = true;
    if (finished) { active.reset(); finished = false; }
    queue.clear(); resources.clear();
  }
};
inline bool update(void *data, EidosBytes bytes) {
  auto &v = *static_cast<View *>(data);
  if (!bytes.data || bytes.len < 24 || bytes.len > 4120) return false;
  uint32_t id = (uint32_t)get(bytes.data, 4), fit = (uint32_t)get(bytes.data + 12, 4), flags = (uint32_t)get(bytes.data + 16, 4), n = (uint32_t)get(bytes.data + 20, 4);
  uint64_t revision = get(bytes.data + 4, 8);
  if (!id || !revision || fit > 2 || flags > 1 || n != bytes.len - 24 || (flags && n) || std::memchr(bytes.data + 24, 0, n)) return false;
  int count = n ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)bytes.data + 24, n, nullptr, 0) : 0;
  if (n && !count) return false;
  std::wstring description(count, L'\0');
  if (count) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)bytes.data + 24, n, description.data(), count);
  auto found = v.pool->resources.find(id); auto r = found == v.pool->resources.end() ? nullptr : found->second;
  if (!r) return false;
  if (r != v.resource || revision != v.revision) { v.resource = r; v.revision = revision; v.sent = 0; }
  v.fit = fit;
  { std::lock_guard<std::mutex> lock(v.accessibility->mutex); v.accessibility->description = description; v.accessibility->decorative = flags != 0; }
  SetWindowTextW(v.window, description.c_str()); InvalidateRect(v.window, nullptr, TRUE);
  return true;
}
inline EidosUiSize measure(void *data, float, float) {
  auto &v = *static_cast<View *>(data); auto r = v.resource;
  return r && r->state == 1 ? EidosUiSize{float(r->width), float(r->height)} : EidosUiSize{};
}
inline void paint(View &v, HDC dc, const RECT &rect) {
  HWND window = v.window;
  if (v.paintAppearance) v.paintAppearance(v.appearanceContext, window, dc, true);
  else FillRect(dc, &rect, GetSysColorBrush(COLOR_WINDOW));
  auto r = v.resource;
  if (r && r->state == 1 && !r->pixels.empty()) {
    Gdiplus::Graphics graphics(dc); graphics.SetClip(Gdiplus::Rect(0, 0, rect.right, rect.bottom));
    Gdiplus::Bitmap bitmap(r->width, r->height, r->width * 4, PixelFormat32bppPARGB, r->pixels.data());
    float w = float(rect.right), h = float(rect.bottom);
    if (v.fit != 2) { float scale = v.fit == 0 ? std::min(w / r->width, h / r->height) : std::max(w / r->width, h / r->height); w = r->width * scale; h = r->height * scale; }
    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBilinear);
    graphics.DrawImage(&bitmap, Gdiplus::RectF((rect.right - w) / 2, (rect.bottom - h) / 2, w, h));
  }
  if (v.paintAppearance) v.paintAppearance(v.appearanceContext, window, dc, false);
}
inline LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR data) {
  auto &v = *reinterpret_cast<View *>(data);
  if (message == WM_GETOBJECT && static_cast<LONG>(lparam) == UiaRootObjectId)
    return UiaReturnRawElementProvider(window, wparam, lparam, v.provider);
  if (message == WM_ERASEBKGND) return 1;
  if (message == WM_PAINT) {
    PAINTSTRUCT ps; HDC dc = BeginPaint(window, &ps); RECT rect{}; GetClientRect(window, &rect);
    paint(v, dc, rect);
    EndPaint(window, &ps); return 0;
  }
  return DefSubclassProc(window, message, wparam, lparam);
}
inline void dispose(void *data) {
  auto *v = static_cast<View *>(data);
  auto &views = v->pool->views; views.erase(std::remove(views.begin(), views.end(), v), views.end());
  { std::lock_guard<std::mutex> lock(v->accessibility->mutex); v->accessibility->window = nullptr; }
  if (v->window) RemoveWindowSubclass(v->window, window_proc, 1);
  if (v->provider) { UiaDisconnectProvider(v->provider); v->provider->Release(); } delete v;
}
inline bool create(void *context, HWND parent, EidosBytes, EidosBytes properties, EidosNativeCallbacks callbacks, EidosNativeView *out) {
  auto *pool = static_cast<Pool *>(context); auto v = std::make_unique<View>();
  v->pool = pool->shared_from_this(); v->callbacks = callbacks;
  v->window = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_BITMAP, 0, 0, 1, 1, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
  if (!v->window) return false;
  v->accessibility->window = v->window; v->provider = new Provider(v->accessibility);
  if (!SetWindowSubclass(v->window, window_proc, 1, reinterpret_cast<DWORD_PTR>(v.get())) || !update(v.get(), properties)) {
    HWND window = v->window; dispose(v.release()); DestroyWindow(window); return false;
  }
  pool->views.push_back(v.get());
  *out = {v->window, v.get(), update, measure, dispose}; v.release(); return true;
}
} // namespace eidos_images
