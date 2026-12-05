#pragma once
#include <atomic>
#include <commctrl.h>
#include <mutex>
#include <ole2.h>
#include <shlobj.h>
#include <wrl/client.h>
namespace eidos_transfers {
using eidos_interactions::integer;
using eidos_interactions::put;
using Microsoft::WRL::ComPtr;
constexpr size_t limit = 16u * 1024u * 1024u, budgetLimit = 32u * 1024u * 1024u;
inline void append(std::vector<uint8_t> &v, uint64_t value, unsigned n) {
  size_t p = v.size();
  v.resize(p + n);
  put(v.data() + p, value, n);
}
inline std::wstring wide(const uint8_t *p, size_t size) {
  if (size > INT_MAX)
    throw std::runtime_error("Invalid transfer text");
  int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)p,
                              (int)size, nullptr, 0);
  if (size && !n)
    throw std::runtime_error("Invalid UTF-8");
  std::wstring result(n, L'\0');
  if (n)
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)p,
                        (int)size, result.data(), n);
  return result;
}
inline std::string utf8(const wchar_t *p, size_t size) {
  if (size > INT_MAX)
    throw std::runtime_error("Invalid native text");
  int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, p, (int)size,
                              nullptr, 0, nullptr, nullptr);
  if (size && !n)
    throw std::runtime_error("Invalid native Unicode");
  std::string result(n, '\0');
  if (n)
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, p, (int)size,
                        result.data(), n, nullptr, nullptr);
  return result;
}
inline bool basename(const uint8_t *p, size_t size, bool portable) {
  if (!size || size > 255 || memchr(p, 0, size))
    return false;
  std::wstring name;
  try {
    name = wide(p, size);
  } catch (...) {
    return false;
  }
  if (name == L"." || name == L"..")
    return false;
  for (wchar_t ch : name)
    if (ch < 32 || (ch >= 127 && ch <= 159) || ch == 0x2028 || ch == 0x2029 ||
        ch == L'/' || ch == L'\\' || (portable && wcschr(L":*?\"<>|", ch)))
      return false;
  if (portable) {
    if (name.back() == L'.' || name.back() == L' ')
      return false;
    auto stem = name.substr(0, name.find(L'.'));
    for (auto &c : stem)
      if (c >= L'a' && c <= L'z')
        c -= 32;
    if (stem == L"CON" || stem == L"PRN" || stem == L"AUX" || stem == L"NUL" ||
        (stem.size() == 4 &&
         (stem.substr(0, 3) == L"COM" || stem.substr(0, 3) == L"LPT") &&
         stem[3] >= L'1' && stem[3] <= L'9'))
      return false;
  }
  return true;
}
struct File {
  std::wstring name;
  size_t offset, size;
};
struct Budget {
  std::mutex mutex;
  size_t bytes = 0;
  unsigned loads = 0;
};
struct Reservation {
  std::shared_ptr<Budget> budget;
  size_t bytes = 0;
  bool load = false;
  Reservation(std::shared_ptr<Budget> b, size_t n, bool incoming)
      : budget(std::move(b)) {
    std::lock_guard lock(budget->mutex);
    if (n > budgetLimit - budget->bytes || (incoming && budget->loads >= 16))
      throw std::runtime_error("Transfer busy");
    budget->bytes += n;
    if (incoming)
      budget->loads++;
    bytes = n;
    load = incoming;
  }
  ~Reservation() {
    std::lock_guard lock(budget->mutex);
    budget->bytes -= bytes;
    if (load)
      budget->loads--;
  }
};
struct Source {
  uint32_t id = 0, kind = 0;
  uint64_t revision = 0;
  HWND window = nullptr;
  std::vector<uint8_t> body;
  std::vector<File> files;
  std::wstring text;
  std::shared_ptr<Reservation> reservation;
  POINT origin{};
  bool armed = false;
  std::atomic_bool live{true};
};
struct Coordinator;
struct Load {
  uint32_t id = 0, kind = 0, error = 0, maxFiles = 0;
  uint64_t revision = 0, serial = 0;
  size_t maximum = 0;
  std::vector<uint8_t> body;
  std::shared_ptr<Reservation> reservation;
  ComPtr<IStream> marshaled;
  std::atomic_bool cancelled{false};
  std::atomic<DWORD> thread{0};
  std::mutex cancellation;
  std::weak_ptr<Coordinator> owner;
  void cancel() {
    std::lock_guard lock(cancellation);
    cancelled = true;
    DWORD worker = thread.load();
    if (worker)
      CoCancelCall(worker, 0);
  }
};
struct Target {
  uint32_t id = 0, kinds = 0, maxFiles = 0;
  uint64_t revision = 0;
  size_t maximum = 0;
  HWND window = nullptr;
  bool registered = false;
  ComPtr<IDropTarget> native;
  std::shared_ptr<Load> load;
};
struct Event {
  uint32_t id, state, error;
  uint64_t revision, serial;
  std::vector<uint8_t> body;
  std::shared_ptr<Reservation> reservation;
};
/* Read-only streams retain immutable source bytes even after the drag retires.
 */
class FileStream final : public IStream {
  std::atomic<ULONG> refs{1};
  std::shared_ptr<Source> source;
  size_t start, length, position = 0;

public:
  FileStream(std::shared_ptr<Source> s, const File &f)
      : source(std::move(s)), start(f.offset), length(f.size) {}
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
    if (!out)
      return E_POINTER;
    *out = nullptr;
    if (id == IID_IUnknown || id == IID_ISequentialStream ||
        id == IID_IStream) {
      *out = static_cast<IStream *>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
  ULONG STDMETHODCALLTYPE Release() override {
    ULONG n = --refs;
    if (!n)
      delete this;
    return n;
  }
  HRESULT STDMETHODCALLTYPE Read(void *out, ULONG count, ULONG *read) override {
    if (!out && count)
      return STG_E_INVALIDPOINTER;
    size_t n = std::min<size_t>(count, length - position);
    if (n)
      memcpy(out, source->body.data() + start + position, n);
    position += n;
    if (read)
      *read = (ULONG)n;
    return n == count ? S_OK : S_FALSE;
  }
  HRESULT STDMETHODCALLTYPE Write(const void *, ULONG, ULONG *) override {
    return STG_E_ACCESSDENIED;
  }
  HRESULT STDMETHODCALLTYPE Seek(LARGE_INTEGER move, DWORD origin,
                                 ULARGE_INTEGER *out) override {
    int64_t base = origin == STREAM_SEEK_SET   ? 0
                   : origin == STREAM_SEEK_CUR ? (int64_t)position
                   : origin == STREAM_SEEK_END ? (int64_t)length
                                               : -1;
    if (base < 0 || move.QuadPart < -base || move.QuadPart > INT64_MAX - base)
      return STG_E_INVALIDFUNCTION;
    uint64_t next = base + move.QuadPart;
    if (next > length)
      return STG_E_INVALIDFUNCTION;
    position = (size_t)next;
    if (out)
      out->QuadPart = position;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetSize(ULARGE_INTEGER) override {
    return STG_E_ACCESSDENIED;
  }
  HRESULT STDMETHODCALLTYPE CopyTo(IStream *out, ULARGE_INTEGER count,
                                   ULARGE_INTEGER *read,
                                   ULARGE_INTEGER *written) override {
    if (!out)
      return E_POINTER;
    size_t n = (size_t)std::min<uint64_t>(count.QuadPart, length - position);
    ULONG done = 0;
    HRESULT hr =
        out->Write(source->body.data() + start + position, (ULONG)n, &done);
    position += done;
    if (read)
      read->QuadPart = done;
    if (written)
      written->QuadPart = done;
    return hr;
  }
  HRESULT STDMETHODCALLTYPE Commit(DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE Revert() override { return STG_E_REVERTED; }
  HRESULT STDMETHODCALLTYPE LockRegion(ULARGE_INTEGER, ULARGE_INTEGER,
                                       DWORD) override {
    return STG_E_INVALIDFUNCTION;
  }
  HRESULT STDMETHODCALLTYPE UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER,
                                         DWORD) override {
    return STG_E_INVALIDFUNCTION;
  }
  HRESULT STDMETHODCALLTYPE Stat(STATSTG *stat, DWORD) override {
    if (!stat)
      return E_POINTER;
    *stat = {};
    stat->type = STGTY_STREAM;
    stat->cbSize.QuadPart = length;
    stat->grfMode = STGM_READ;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Clone(IStream **out) override {
    if (!out)
      return E_POINTER;
    auto *copy =
        new (std::nothrow) FileStream(source, File{L"", start, length});
    if (!copy)
      return E_OUTOFMEMORY;
    copy->position = position;
    *out = copy;
    return S_OK;
  }
};
class MediumOwner final : public IUnknown {
  std::atomic<ULONG> refs{1};

public:
  HGLOBAL memory = nullptr;
  std::shared_ptr<Reservation> reservation;
  MediumOwner(std::shared_ptr<Budget> budget, size_t bytes)
      : reservation(
            std::make_shared<Reservation>(std::move(budget), bytes, false)) {}
  ~MediumOwner() {
    if (memory)
      GlobalFree(memory);
  }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
    if (!out)
      return E_POINTER;
    *out = nullptr;
    if (id != IID_IUnknown)
      return E_NOINTERFACE;
    *out = this;
    AddRef();
    return S_OK;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
  ULONG STDMETHODCALLTYPE Release() override {
    ULONG n = --refs;
    if (!n)
      delete this;
    return n;
  }
};
class DataObject final : public IDataObject {
  std::atomic<ULONG> refs{1};
  std::shared_ptr<Source> source;

public:
  explicit DataObject(std::shared_ptr<Source> s) : source(std::move(s)) {}
  static CLIPFORMAT descriptor() {
    return (CLIPFORMAT)RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW);
  }
  static CLIPFORMAT contents() {
    return (CLIPFORMAT)RegisterClipboardFormatW(CFSTR_FILECONTENTS);
  }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
    if (!out)
      return E_POINTER;
    *out = nullptr;
    if (id == IID_IUnknown || id == IID_IDataObject) {
      *out = static_cast<IDataObject *>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
  ULONG STDMETHODCALLTYPE Release() override {
    ULONG n = --refs;
    if (!n)
      delete this;
    return n;
  }
  HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC *f) override {
    if (!f)
      return E_POINTER;
    if (!source->live)
      return E_ABORT;
    if (f->dwAspect != DVASPECT_CONTENT)
      return DV_E_DVASPECT;
    if (source->kind == 1 && f->cfFormat == CF_UNICODETEXT &&
        (f->tymed & TYMED_HGLOBAL))
      return S_OK;
    if (source->kind == 2 && f->cfFormat == descriptor() &&
        (f->tymed & TYMED_HGLOBAL))
      return S_OK;
    if (source->kind == 2 && f->cfFormat == contents() &&
        (f->tymed & TYMED_ISTREAM) && f->lindex >= 0 &&
        (size_t)f->lindex < source->files.size())
      return S_OK;
    return DV_E_FORMATETC;
  }
  HRESULT STDMETHODCALLTYPE GetData(FORMATETC *f, STGMEDIUM *out) override {
    if (!out)
      return E_POINTER;
    *out = {};
    HRESULT hr = QueryGetData(f);
    if (FAILED(hr))
      return hr;
    if (f->cfFormat == contents()) {
      auto *stream = new (std::nothrow)
          FileStream(source, source->files[(size_t)f->lindex]);
      if (!stream)
        return E_OUTOFMEMORY;
      out->tymed = TYMED_ISTREAM;
      out->pstm = stream;
      return S_OK;
    }
    size_t bytes = source->kind == 1
                       ? (source->text.size() + 1) * sizeof(wchar_t)
                       : offsetof(FILEGROUPDESCRIPTORW, fgd) +
                             source->files.size() * sizeof(FILEDESCRIPTORW);
    ComPtr<MediumOwner> owner;
    try {
      owner.Attach(new MediumOwner(source->reservation->budget, bytes));
    } catch (...) {
      return E_OUTOFMEMORY;
    }
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes);
    owner->memory = memory;
    if (!memory)
      return E_OUTOFMEMORY;
    void *p = GlobalLock(memory);
    if (!p)
      return E_OUTOFMEMORY;
    if (source->kind == 1)
      memcpy(p, source->text.c_str(), bytes);
    else {
      auto *group = (FILEGROUPDESCRIPTORW *)p;
      group->cItems = (UINT)source->files.size();
      for (size_t i = 0; i < source->files.size(); i++) {
        auto &file = group->fgd[i];
        file.dwFlags = FD_FILESIZE | FD_ATTRIBUTES;
        file.dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
        file.nFileSizeLow = (DWORD)source->files[i].size;
        wcsncpy_s(file.cFileName, source->files[i].name.c_str(), _TRUNCATE);
      }
    }
    GlobalUnlock(memory);
    out->tymed = TYMED_HGLOBAL;
    out->hGlobal = memory;
    out->pUnkForRelease = owner.Detach();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC *, STGMEDIUM *) override {
    return DATA_E_FORMATETC;
  }
  HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC *,
                                                  FORMATETC *out) override {
    if (out)
      out->ptd = nullptr;
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE SetData(FORMATETC *, STGMEDIUM *, BOOL) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD direction,
                                          IEnumFORMATETC **out) override {
    if (direction != DATADIR_GET)
      return E_NOTIMPL;
    FORMATETC formats[2]{};
    formats[0] = {
        (CLIPFORMAT)(source->kind == 1 ? CF_UNICODETEXT : descriptor()),
        nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    formats[1] = {contents(), nullptr, DVASPECT_CONTENT, 0, TYMED_ISTREAM};
    return SHCreateStdEnumFmtEtc(source->kind == 1 ? 1 : 2, formats, out);
  }
  HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC *, DWORD, IAdviseSink *,
                                    DWORD *) override {
    return OLE_E_ADVISENOTSUPPORTED;
  }
  HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override {
    return OLE_E_ADVISENOTSUPPORTED;
  }
  HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA **) override {
    return OLE_E_ADVISENOTSUPPORTED;
  }
};
class DropSource final : public IDropSource {
  std::atomic<ULONG> refs{1};
  std::shared_ptr<Source> source;

public:
  explicit DropSource(std::shared_ptr<Source> s) : source(std::move(s)) {}
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
    if (!out)
      return E_POINTER;
    *out = nullptr;
    if (id == IID_IUnknown || id == IID_IDropSource) {
      *out = static_cast<IDropSource *>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
  ULONG STDMETHODCALLTYPE Release() override {
    ULONG n = --refs;
    if (!n)
      delete this;
    return n;
  }
  HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL escape,
                                              DWORD keys) override {
    return escape || !source->live ? DRAGDROP_S_CANCEL
           : (keys & MK_LBUTTON)   ? S_OK
                                   : DRAGDROP_S_DROP;
  }
  HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override {
    return DRAGDROP_S_USEDEFAULTCURSORS;
  }
};
struct Medium {
  STGMEDIUM value{};
  ~Medium() {
    if (value.tymed)
      ReleaseStgMedium(&value);
  }
};
class DropTarget final : public IDropTarget {
  std::atomic<ULONG> refs{1};
  std::weak_ptr<Coordinator> owner;
  uint32_t id;
  uint64_t revision;
  ComPtr<IDataObject> object;

public:
  DropTarget(std::weak_ptr<Coordinator> o, uint32_t i, uint64_t r)
      : owner(std::move(o)), id(i), revision(r) {}
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override {
    if (!out)
      return E_POINTER;
    *out = nullptr;
    if (iid == IID_IUnknown || iid == IID_IDropTarget) {
      *out = static_cast<IDropTarget *>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
  ULONG STDMETHODCALLTYPE Release() override {
    ULONG n = --refs;
    if (!n)
      delete this;
    return n;
  }
  HRESULT STDMETHODCALLTYPE DragEnter(IDataObject *, DWORD, POINTL,
                                      DWORD *) override;
  HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL, DWORD *) override;
  HRESULT STDMETHODCALLTYPE DragLeave() override {
    ComPtr<IDropTarget> lifetime(this);
    object.Reset();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Drop(IDataObject *, DWORD, POINTL,
                                 DWORD *) override;
};
struct Coordinator : std::enable_shared_from_this<Coordinator> {
  EidosHost *host;
  HWND dispatch;
  UINT_PTR generation;
  std::atomic_bool closed{false};
  std::shared_ptr<Budget> budget = std::make_shared<Budget>();
  std::unordered_map<uint32_t, std::shared_ptr<Source>> sources;
  std::unordered_map<uint32_t, std::shared_ptr<Target>> targets;
  std::vector<std::weak_ptr<Source>> snapshots;
  std::mutex mutex;
  std::deque<Event> events;
  uint64_t serial = 0;
  bool posted = false;
  explicit Coordinator(EidosHost *h)
      : host(h), dispatch(h->root), generation(h->wakeToken.generation) {}
  bool attached(HWND window) {
    if (!host || host->stopped || !IsWindow(window) ||
        !IsWindowVisible(window) ||
        (window != host->root && !IsChild(host->root, window)))
      return false;
    for (HWND ancestor = window; ancestor; ancestor = GetParent(ancestor)) {
      if (!IsWindowEnabled(ancestor))
        return false;
      if (ancestor == host->root)
        break;
    }
    return true;
  }
  void emit(Event event) {
    std::lock_guard lock(mutex);
    if (closed)
      return;
    for (const Event &old : events) {
      if (old.id == event.id &&
          (old.state >= 3 ? old.state : 0) == (event.state >= 3 ? event.state : 0) &&
          (old.revision > event.revision ||
           (old.revision == event.revision && old.serial > event.serial)))
        return;
    }
    events.erase(std::remove_if(events.begin(), events.end(),
                                [&](const Event &old) {
                                  return old.id == event.id &&
                                         (old.state >= 3 ? old.state : 0) ==
                                             (event.state >= 3 ? event.state
                                                               : 0);
                                }),
                 events.end());
    events.push_back(std::move(event));
    if (!posted)
      posted = PostMessageW(dispatch, WM_APP + 7, generation, 0) != 0;
  }
  void schedule() {
    std::lock_guard lock(mutex);
    if (!closed && !posted && !events.empty())
      posted = PostMessageW(dispatch, WM_APP + 7, generation, 0) != 0;
  }
  void drain() {
    {
      std::lock_guard lock(mutex);
      posted = false;
    }
    if (!host || host->applying || host->settling)
      return;
    while (host) {
      Event e{};
      {
        std::lock_guard lock(mutex);
        if (events.empty())
          break;
        e = std::move(events.front());
        events.pop_front();
      }
      bool current = e.state == 3 ? (sources.find(e.id) != sources.end() &&
                                     sources.at(e.id)->revision == e.revision)
                                  : (targets.find(e.id) != targets.end() &&
                                     targets.at(e.id)->revision == e.revision);
      if (e.state == 1 || e.state == 2) {
        auto target = targets.find(e.id);
        if (target != targets.end() && target->second->load &&
            target->second->load->serial == e.serial)
          target->second->load.reset();
      }
      if (!current && e.state < 3)
        continue;
      std::vector<uint8_t> bytes = std::move(e.body);
      bytes.insert(bytes.begin(), 32, 0);
      put(bytes.data(), 1, 4);
      put(bytes.data() + 4, e.id, 4);
      put(bytes.data() + 8, e.revision, 8);
      put(bytes.data() + 16, e.serial, 8);
      put(bytes.data() + 24, e.state, 4);
      put(bytes.data() + 28, e.error, 4);
      int result = eidos_ui_transfer(host->app, {bytes.data(), bytes.size()});
      if (host && !result)
        throw std::runtime_error("Transfer callback failed");
      if (host)
        host->schedule();
    }
  }
  uint32_t offered(const Target &t, IDataObject *object) {
    if (!object)
      return 0;
    FORMATETC format{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    if ((t.kinds & 2) && SUCCEEDED(object->QueryGetData(&format)))
      return 2;
    format.cfFormat = DataObject::descriptor();
    if ((t.kinds & 2) && SUCCEEDED(object->QueryGetData(&format)))
      return 2;
    format.cfFormat = CF_UNICODETEXT;
    if ((t.kinds & 1) && SUCCEEDED(object->QueryGetData(&format)))
      return 1;
    return 0;
  }
  static bool readStream(IStream *stream, Load &load, size_t maximum,
                         std::vector<uint8_t> &out) {
    if (!stream) {
      load.error = 6;
      return false;
    }
    uint8_t buffer[16384];
    for (;;) {
      if (load.cancelled) {
        load.error = 5;
        return false;
      }
      ULONG count = 0;
      HRESULT hr = stream->Read(
          buffer, (ULONG)std::min(sizeof(buffer), maximum - out.size() + 1),
          &count);
      if (FAILED(hr)) {
        load.error = 6;
        return false;
      }
      if (count > maximum - out.size()) {
        load.error = 4;
        return false;
      }
      out.insert(out.end(), buffer, buffer + count);
      if (hr == S_FALSE || !count)
        return true;
    }
  }
  static bool readFile(const std::wstring &path, Load &load, size_t maximum,
                       std::vector<uint8_t> &out) {
    HANDLE file =
        CreateFileW(path.c_str(), GENERIC_READ,
                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING,
                    FILE_FLAG_OVERLAPPED | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
      load.error = 6;
      return false;
    }
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(file, &info) ||
        (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
      CloseHandle(file);
      load.error = 1;
      return false;
    }
    HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!event) {
      CloseHandle(file);
      load.error = 6;
      return false;
    }
    uint64_t offset = 0;
    bool success = false;
    for (;;) {
      if (load.cancelled) {
        load.error = 5;
        break;
      }
      uint8_t buffer[16384];
      OVERLAPPED operation{};
      operation.hEvent = event;
      operation.Offset = (DWORD)offset;
      operation.OffsetHigh = (DWORD)(offset >> 32);
      ResetEvent(event);
      DWORD count = 0;
      BOOL ready =
          ReadFile(file, buffer,
                   (DWORD)std::min(sizeof(buffer), maximum - out.size() + 1),
                   nullptr, &operation);
      DWORD error = ready ? ERROR_SUCCESS : GetLastError();
      if (!ready && error == ERROR_IO_PENDING) {
        while (WaitForSingleObject(event, 50) == WAIT_TIMEOUT) {
          if (load.cancelled) {
            CancelIoEx(file, &operation);
            break;
          }
        }
        ready = GetOverlappedResult(file, &operation, &count, TRUE);
        error = ready ? ERROR_SUCCESS : GetLastError();
      } else if (ready) {
        ready = GetOverlappedResult(file, &operation, &count, TRUE);
        error = ready ? ERROR_SUCCESS : GetLastError();
      }
      if (error == ERROR_HANDLE_EOF) {
        success = true;
        break;
      }
      if (!ready) {
        load.error = load.cancelled ? 5 : 6;
        break;
      }
      if (count > maximum - out.size()) {
        load.error = 4;
        break;
      }
      out.insert(out.end(), buffer, buffer + count);
      offset += count;
      if (!count) {
        success = true;
        break;
      }
    }
    CloseHandle(event);
    CloseHandle(file);
    return success;
  }
  static void intake(Load &load, IDataObject *object) {
    FORMATETC format{(CLIPFORMAT)(load.kind == 1 ? CF_UNICODETEXT : CF_HDROP),
                     nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    Medium medium;
    if (load.kind == 1) {
      if (FAILED(object->GetData(&format, &medium.value)) ||
          medium.value.tymed != TYMED_HGLOBAL) {
        load.error = 6;
        return;
      }
      size_t size = GlobalSize(medium.value.hGlobal);
      if (size > 2 * (1024u * 1024u + 1) || size % sizeof(wchar_t)) {
        load.error = 4;
        return;
      }
      auto *p = (const wchar_t *)GlobalLock(medium.value.hGlobal);
      if (!p) {
        load.error = 6;
        return;
      }
      size_t count = 0;
      while (count < size / 2 && p[count])
        ++count;
      int needed =
          count < size / 2
              ? WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, p,
                                    (int)count, nullptr, 0, nullptr, nullptr)
              : 0;
      if (count == size / 2 || (count && !needed))
        load.error = 3;
      else if ((size_t)needed > std::min(load.maximum, size_t(1024u * 1024u)))
        load.error = 4;
      else {
        append(load.body, 1, 4);
        append(load.body, 1, 4);
        append(load.body, (size_t)needed, 4);
        load.body.resize(12 + (size_t)needed);
        if (needed)
          WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, p, (int)count,
                              (char *)load.body.data() + 12, needed, nullptr,
                              nullptr);
      }
      GlobalUnlock(medium.value.hGlobal);
      return;
    }
    bool paths = SUCCEEDED(object->QueryGetData(&format));
    if (!paths)
      format.cfFormat = DataObject::descriptor();
    if (FAILED(object->GetData(&format, &medium.value)) ||
        medium.value.tymed != TYMED_HGLOBAL) {
      load.error = 6;
      return;
    }
    size_t size = GlobalSize(medium.value.hGlobal);
    if (size > 128u * 1024u) {
      load.error = 4;
      return;
    }
    void *locked = GlobalLock(medium.value.hGlobal);
    if (!locked) {
      load.error = 6;
      return;
    }
    std::vector<std::wstring> names;
    std::vector<std::wstring> filenames;
    if (paths) {
      if (size < sizeof(DROPFILES)) {
        GlobalUnlock(medium.value.hGlobal);
        load.error = 3;
        return;
      }
      auto *drop = (const DROPFILES *)locked;
      if (!drop->fWide || drop->pFiles < sizeof(DROPFILES) ||
          drop->pFiles >= size || (size - drop->pFiles) % 2) {
        GlobalUnlock(medium.value.hGlobal);
        load.error = 3;
        return;
      }
      const wchar_t *list =
          (const wchar_t *)((const uint8_t *)locked + drop->pFiles);
      size_t remaining = (size - drop->pFiles) / 2;
      if (remaining < 2 || list[remaining - 1] || list[remaining - 2]) {
        GlobalUnlock(medium.value.hGlobal);
        load.error = 3;
        return;
      }
      UINT count =
          DragQueryFileW((HDROP)medium.value.hGlobal, 0xffffffff, nullptr, 0);
      if (!count || count > load.maxFiles)
        load.error = 4;
      for (UINT i = 0; i < count && !load.error; i++) {
        UINT n = DragQueryFileW((HDROP)medium.value.hGlobal, i, nullptr, 0);
        if (!n || n > 32767) {
          load.error = 3;
          break;
        }
        std::wstring path(n + 1, L'\0');
        DragQueryFileW((HDROP)medium.value.hGlobal, i, path.data(), n + 1);
        path.resize(n);
        auto slash = path.find_last_of(L"/\\");
        names.push_back(
            path.substr(slash == std::wstring::npos ? 0 : slash + 1));
        filenames.push_back(std::move(path));
      }
    } else {
      if (size < offsetof(FILEGROUPDESCRIPTORW, fgd)) {
        load.error = 3;
      } else {
        auto *group = (FILEGROUPDESCRIPTORW *)locked;
        UINT count = group->cItems;
        if (!count || count > load.maxFiles ||
            size < offsetof(FILEGROUPDESCRIPTORW, fgd) +
                       size_t(count) * sizeof(FILEDESCRIPTORW))
          load.error = 4;
        for (UINT i = 0; i < count && !load.error; i++) {
          size_t n = wcsnlen_s(group->fgd[i].cFileName, MAX_PATH);
          if (n == MAX_PATH ||
              (group->fgd[i].dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            load.error = 3;
            break;
          }
          names.emplace_back(group->fgd[i].cFileName, n);
        }
      }
    }
    GlobalUnlock(medium.value.hGlobal);
    if (load.error)
      return;
    append(load.body, 2, 4);
    append(load.body, names.size(), 4);
    size_t total = 0;
    for (size_t i = 0; i < names.size(); i++) {
      if (load.cancelled) {
        load.error = 5;
        return;
      }
      std::string name = utf8(names[i].data(), names[i].size());
      if (!basename((const uint8_t *)name.data(), name.size(), false)) {
        load.error = 3;
        return;
      }
      append(load.body, name.size(), 4);
      size_t lengthOffset = load.body.size();
      append(load.body, 0, 8);
      load.body.insert(load.body.end(), name.begin(), name.end());
      size_t start = load.body.size();
      size_t maximum = start + load.maximum - total;
      if (paths) {
        if (!readFile(filenames[i], load, maximum, load.body))
          return;
      } else {
        FORMATETC content{DataObject::contents(), nullptr, DVASPECT_CONTENT,
                          (LONG)i, TYMED_ISTREAM | TYMED_HGLOBAL};
        Medium data;
        if (FAILED(object->GetData(&content, &data.value))) {
          load.error = 6;
          return;
        }
        if (data.value.tymed == TYMED_ISTREAM) {
          if (!readStream(data.value.pstm, load, maximum, load.body))
            return;
        } else if (data.value.tymed == TYMED_HGLOBAL) {
          size_t n = GlobalSize(data.value.hGlobal);
          if (n > load.maximum - total) {
            load.error = 4;
            return;
          }
          auto *p = (uint8_t *)GlobalLock(data.value.hGlobal);
          if (!p && n) {
            load.error = 6;
            return;
          }
          if (n)
            load.body.insert(load.body.end(), p, p + n);
          if (p)
            GlobalUnlock(data.value.hGlobal);
        } else {
          load.error = 1;
          return;
        }
      }
      size_t bytes = load.body.size() - start;
      put(load.body.data() + lengthOffset, bytes, 8);
      total += bytes;
    }
  }
  static void CALLBACK worker(PTP_CALLBACK_INSTANCE, void *context) {
    std::unique_ptr<std::shared_ptr<Load>> holder(
        static_cast<std::shared_ptr<Load> *>(context));
    auto load = *holder;
    HRESULT initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(initialized)) {
      CoEnableCallCancellation(nullptr);
      load->thread = GetCurrentThreadId();
      ComPtr<IDataObject> object;
      HRESULT hr = CoGetInterfaceAndReleaseStream(load->marshaled.Detach(),
                                                  IID_PPV_ARGS(&object));
      try {
        if (FAILED(hr) || !object)
          load->error = 6;
        else if (load->cancelled)
          load->error = 5;
        else {
          load->body.reserve(load->maximum + 32 + 8 + 16 * (12 + 255));
          intake(*load, object.Get());
        }
      } catch (...) {
        load->error = 6;
      }
      object.Reset();
      {
        std::lock_guard lock(load->cancellation);
        load->thread = 0;
      }
      CoDisableCallCancellation(nullptr);
      CoUninitialize();
    } else
      load->error = 6;
    if (load->error)
      load->body.clear();
    if (load->cancelled)
      return;
    if (auto owner = load->owner.lock()) {
      Event event{
          load->id,     load->error ? 2u : 1u, load->error,      load->revision,
          load->serial, std::move(load->body), load->reservation};
      owner->emit(std::move(event));
    }
  }
  bool drop(uint32_t id, uint64_t revision, IDataObject *object) {
    auto it = targets.find(id);
    if (it == targets.end() || it->second->revision != revision ||
        !attached(it->second->window))
      return false;
    auto target = it->second;
    uint32_t kind = offered(*target, object);
    auto current = targets.find(id);
    if (!kind || !host || closed || current == targets.end() ||
        current->second != target || !attached(target->window))
      return false;
    if (target->load) {
      target->load->cancel();
      target->load.reset();
    }
    auto load = std::make_shared<Load>();
    load->id = id;
    load->revision = revision;
    load->serial = ++serial;
    load->kind = kind;
    load->maximum = target->maximum;
    load->maxFiles = target->maxFiles;
    load->owner = shared_from_this();
    try {
      load->reservation =
          std::make_shared<Reservation>(budget, load->maximum + 70000, true);
    } catch (...) {
      emit({id, 2, 7, revision, load->serial, {}, {}});
      return false;
    }
    if (FAILED(CoMarshalInterThreadInterfaceInStream(IID_IDataObject, object,
                                                     &load->marshaled))) {
      emit({id, 2, 6, revision, load->serial, {}, {}});
      return false;
    }
    current = targets.find(id);
    if (!host || closed || current == targets.end() ||
        current->second != target) {
      CoReleaseMarshalData(load->marshaled.Get());
      load->marshaled.Reset();
      return false;
    }
    auto *job = new (std::nothrow) std::shared_ptr<Load>(load);
    if (!job)
      return false;
    target->load = load;
    emit({id, 0, 0, revision, load->serial, {}, {}});
    if (!TrySubmitThreadpoolCallback(worker, job, nullptr)) {
      delete job;
      target->load.reset();
      emit({id, 2, 6, revision, load->serial, {}, {}});
      return false;
    }
    return true;
  }
  static LRESULT CALLBACK sourceProc(HWND window, UINT message, WPARAM wparam,
                                     LPARAM lparam, UINT_PTR,
                                     DWORD_PTR context) {
    auto *raw = reinterpret_cast<Coordinator *>(context);
    auto self = raw->shared_from_this();
    std::shared_ptr<Source> source;
    for (auto &entry : self->sources)
      if (entry.second->window == window) {
        source = entry.second;
        break;
      }
    if (source && self->host && !self->host->applying &&
        !self->host->settling && !self->host->pumping) {
      if (message == WM_LBUTTONDOWN) {
        source->origin = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        source->armed = true;
      } else if (message == WM_LBUTTONUP || message == WM_CAPTURECHANGED)
        source->armed = false;
      else if (message == WM_MOUSEMOVE && source->armed &&
               (wparam & MK_LBUTTON) && self->attached(window)) {
        POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        if (abs(point.x - source->origin.x) >= GetSystemMetrics(SM_CXDRAG) ||
            abs(point.y - source->origin.y) >= GetSystemMetrics(SM_CYDRAG)) {
          source->armed = false;
          ComPtr<IDataObject> data;
          data.Attach(new DataObject(source));
          ComPtr<IDropSource> native;
          native.Attach(new DropSource(source));
          DWORD effect = 0;
          DoDragDrop(data.Get(), native.Get(), DROPEFFECT_COPY, &effect);
          return 0; /* Nested native loop may have destroyed this window and
                       host. */
        }
      }
    }
    return DefSubclassProc(window, message, wparam, lparam);
  }
  void removeSource(uint32_t id) {
    auto it = sources.find(id);
    if (it == sources.end())
      return;
    RemoveWindowSubclass(it->second->window, sourceProc, (UINT_PTR)this);
    sources.erase(it);
  }
  void removeTarget(uint32_t id) {
    auto it = targets.find(id);
    if (it == targets.end())
      return;
    auto target = it->second;
    if (target->load)
      target->load->cancel();
    if (target->registered)
      RevokeDragDrop(target->window);
    targets.erase(it);
  }
  void capture(const EidosCommand &c) {
    if (c.op == 28 || c.op == 29) {
      if (c.text.len)
        throw std::runtime_error("Invalid transfer removal");
      if (c.op == 28)
        removeSource(c.id);
      else
        removeTarget(c.id);
      return;
    }
    if (c.index != 1 || !c.text.data || c.text.len < 8)
      throw std::runtime_error("Invalid transfer registration");
    uint64_t revision = integer(c.text.data, 8);
    if (!revision)
      throw std::runtime_error("Invalid transfer revision");
    auto &node = host->lookup(c.id);
    if (node.kind == 4) {
      emit({c.id, c.op == 26 ? 3u : 4u, 1, revision, 0, {}, {}});
      return;
    }
    if (c.op == 26) {
      if (c.text.len < 16 || c.text.len > limit + 4300)
        throw std::runtime_error("Invalid transfer body");
      uint32_t kind = (uint32_t)integer(c.text.data + 8, 4),
               count = (uint32_t)integer(c.text.data + 12, 4);
      size_t offset = 16, total = 0;
      std::vector<File> files;
      std::wstring text;
      if (kind == 1) {
        if (count != 1 || c.text.len < 20)
          throw std::runtime_error("Invalid transfer text");
        size_t n = (size_t)integer(c.text.data + 16, 4);
        if (n > 1024u * 1024u || n != c.text.len - 20 ||
            memchr(c.text.data + 20, 0, n))
          throw std::runtime_error("Invalid transfer text");
        text = wide(c.text.data + 20, n);
      } else if (kind == 2 && count && count <= 16) {
        for (uint32_t i = 0; i < count; i++) {
          if (c.text.len - offset < 12)
            throw std::runtime_error("Invalid file record");
          size_t name = (size_t)integer(c.text.data + offset, 4);
          uint64_t bytes = integer(c.text.data + offset + 4, 8);
          offset += 12;
          if (name > c.text.len - offset ||
              !basename(c.text.data + offset, name, true))
            throw std::runtime_error("Invalid file name");
          auto filename = wide(c.text.data + offset, name);
          offset += name;
          if (bytes > limit - total || bytes > c.text.len - offset)
            throw std::runtime_error("Invalid file size");
          files.push_back({std::move(filename), offset - 8, (size_t)bytes});
          offset += (size_t)bytes;
          total += (size_t)bytes;
        }
        if (offset != c.text.len)
          throw std::runtime_error("Trailing transfer bytes");
      } else
        throw std::runtime_error("Invalid transfer kind");
      auto old = sources.find(c.id);
      if (old != sources.end() && old->second->revision >= revision)
        throw std::runtime_error("Stale transfer source");
      removeSource(c.id);
      auto source = std::make_shared<Source>();
      try {
        source->reservation = std::make_shared<Reservation>(
            budget, c.text.len - 8 + text.size() * 2, false);
      } catch (...) {
        emit({c.id, 3, 7, revision, 0, {}, {}});
        return;
      }
      source->id = c.id;
      source->kind = kind;
      source->revision = revision;
      source->window = node.view;
      source->body.assign(c.text.data + 8, c.text.data + c.text.len);
      source->files = std::move(files);
      source->text = std::move(text);
      if (!SetWindowSubclass(node.view, sourceProc, (UINT_PTR)this,
                             (DWORD_PTR)this)) {
        emit({c.id, 3, 2, revision, 0, {}, {}});
        return;
      }
      snapshots.erase(std::remove_if(snapshots.begin(), snapshots.end(),
                                     [](const auto &s) { return s.expired(); }),
                      snapshots.end());
      snapshots.push_back(source);
      sources.emplace(c.id, std::move(source));
      emit({c.id, 3, 0, revision, 0, {}, {}});
    } else {
      if (c.text.len != 24)
        throw std::runtime_error("Invalid transfer target");
      uint32_t kinds = (uint32_t)integer(c.text.data + 8, 4),
               files = (uint32_t)integer(c.text.data + 12, 4);
      uint64_t maximum = integer(c.text.data + 16, 8);
      if (!kinds || (kinds & ~3u) || !files || files > 16 || !maximum ||
          maximum > limit)
        throw std::runtime_error("Invalid transfer options");
      auto old = targets.find(c.id);
      if (old != targets.end() && old->second->revision >= revision)
        throw std::runtime_error("Stale transfer target");
      removeTarget(c.id);
      auto target = std::make_shared<Target>();
      target->id = c.id;
      target->revision = revision;
      target->kinds = kinds;
      target->maxFiles = files;
      target->maximum = (size_t)maximum;
      target->window = node.view;
      target->native.Attach(new DropTarget(shared_from_this(), c.id, revision));
      HRESULT hr = RegisterDragDrop(node.view, target->native.Get());
      target->registered = SUCCEEDED(hr);
      targets.emplace(c.id, target);
      emit({c.id, 4, SUCCEEDED(hr) ? 0u : 2u, revision, 0, {}, {}});
    }
  }
  void remove(uint32_t id) {
    removeSource(id);
    removeTarget(id);
  }
  void close() {
    closed = true;
    host = nullptr;
    for (auto &weak : snapshots)
      if (auto source = weak.lock())
        source->live = false;
    snapshots.clear();
    while (!sources.empty())
      removeSource(sources.begin()->first);
    while (!targets.empty())
      removeTarget(targets.begin()->first);
    std::lock_guard lock(mutex);
    events.clear();
  }
};
inline HRESULT DropTarget::DragEnter(IDataObject *data, DWORD, POINTL,
                                     DWORD *effect) {
  ComPtr<IDropTarget> lifetime(this);
  if (!effect)
    return E_POINTER;
  object = data;
  return DragOver(0, {}, effect);
}
inline HRESULT DropTarget::DragOver(DWORD, POINTL, DWORD *effect) {
  ComPtr<IDropTarget> lifetime(this);
  if (!effect)
    return E_POINTER;
  DWORD allowed = *effect;
  *effect = DROPEFFECT_NONE;
  auto hub = owner.lock();
  if (!hub)
    return S_OK;
  try {
    auto t = hub->targets.find(id);
    std::shared_ptr<Target> target =
        t == hub->targets.end() ? nullptr : t->second;
    ComPtr<IDataObject> retained = object;
    if (target && target->revision == revision &&
        hub->attached(target->window) && (allowed & DROPEFFECT_COPY)) {
      uint32_t kind = hub->offered(*target, retained.Get());
      auto current = hub->targets.find(id);
      if (kind && hub->host && !hub->closed && current != hub->targets.end() &&
          current->second == target && hub->attached(target->window))
        *effect = DROPEFFECT_COPY;
    }
  } catch (...) {
    return E_FAIL;
  }
  return S_OK;
}
inline HRESULT DropTarget::Drop(IDataObject *data, DWORD, POINTL,
                                DWORD *effect) {
  ComPtr<IDropTarget> lifetime(this);
  if (!effect)
    return E_POINTER;
  DWORD allowed = *effect;
  *effect = DROPEFFECT_NONE;
  auto hub = owner.lock();
  try {
    if (hub && (allowed & DROPEFFECT_COPY) && hub->drop(id, revision, data))
      *effect = DROPEFFECT_COPY;
  } catch (...) {
    object.Reset();
    return E_FAIL;
  }
  object.Reset();
  return S_OK;
}
} // namespace eidos_transfers
