#pragma once
#include <functional>
/* An owned IDataObject proxy exercises hostile-but-valid COM return/reentry
 * boundaries without changing the production host or any desktop input. */
class FixtureTransferObject final : public IDataObject {
  std::atomic<ULONG> references{1};
  Microsoft::WRL::ComPtr<IDataObject> inner;

public:
  std::function<void()> query;
  bool null_stream = false;
  explicit FixtureTransferObject(IDataObject *object) : inner(object) {}
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override {
    if (!out)
      return E_POINTER;
    *out = nullptr;
    if (iid != IID_IUnknown && iid != IID_IDataObject)
      return E_NOINTERFACE;
    *out = static_cast<IDataObject *>(this);
    AddRef();
    return S_OK;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
  ULONG STDMETHODCALLTYPE Release() override {
    ULONG count = --references;
    if (!count)
      delete this;
    return count;
  }
  HRESULT STDMETHODCALLTYPE GetData(FORMATETC *format,
                                    STGMEDIUM *out) override {
    if (null_stream && format &&
        format->cfFormat == eidos_transfers::DataObject::contents()) {
      if (!out)
        return E_POINTER;
      *out = {};
      out->tymed = TYMED_ISTREAM;
      return S_OK;
    }
    return inner->GetData(format, out);
  }
  HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC *format,
                                        STGMEDIUM *out) override {
    return inner->GetDataHere(format, out);
  }
  HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC *format) override {
    if (query) {
      auto callback = std::move(query);
      callback();
    }
    return inner->QueryGetData(format);
  }
  HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC *in,
                                                  FORMATETC *out) override {
    return inner->GetCanonicalFormatEtc(in, out);
  }
  HRESULT STDMETHODCALLTYPE SetData(FORMATETC *format, STGMEDIUM *medium,
                                    BOOL release) override {
    return inner->SetData(format, medium, release);
  }
  HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD direction,
                                          IEnumFORMATETC **out) override {
    return inner->EnumFormatEtc(direction, out);
  }
  HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC *format, DWORD flags,
                                    IAdviseSink *sink,
                                    DWORD *connection) override {
    return inner->DAdvise(format, flags, sink, connection);
  }
  HRESULT STDMETHODCALLTYPE DUnadvise(DWORD connection) override {
    return inner->DUnadvise(connection);
  }
  HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA **out) override {
    return inner->EnumDAdvise(out);
  }
};
