#pragma once
#include "select_copy.h"
#include <shellapi.h>
#include <array>
#include <unordered_set>
#include <shobjidl.h>
#include <wrl/client.h>
#include <urlmon.h>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <system_error>
#pragma comment(lib, "urlmon.lib")
#pragma comment(lib, "oleaut32.lib")

struct EidosPresentationLease;
struct EidosServices : std::enable_shared_from_this<EidosServices> {
  struct Request {
    uint32_t id, kind, status = 0;
    std::wstring text, value;
    std::array<std::wstring, 4> prompt;
    std::string output, file_name;
    std::vector<uint8_t> file_bytes;
    std::wstring file_path;
    uint32_t maximum = 0, target = 0;
    std::atomic<bool> cancelled{false};
    bool valid = true, replace_existing = false, file_dispatched = false;
    std::shared_ptr<void> cancel_event;
    bool prepare_file() {
      cancel_event = {CreateEventW(nullptr, TRUE, FALSE, nullptr), [](void *event) {
        if (event) CloseHandle(event);
      }};
      return bool(cancel_event);
    }
    void cancel() {
      cancelled = true;
      if (cancel_event) SetEvent(cancel_event.get());
    }
  };
  std::map<uint32_t, std::shared_ptr<Request>> requests;
  std::deque<std::shared_ptr<Request>> pending, completed, preferences;
  std::mutex mutex;
  std::condition_variable changed;
  bool closing = false;
  bool started = false;
  HWND window;
  std::function<void()> notify;
  std::function<bool(Request const &)> selectCopy;
  std::wstring registryPath;

  IFileDialog *active_dialog = nullptr;
  controls::Canvas root{nullptr};
  controls::ContentDialog active_prompt{nullptr};
  std::shared_ptr<EidosPresentationLease> prompt_lease;
  static bool prompt_decode(Request &, EidosBytes);
  void show_prompt();
  void dismiss_prompt() noexcept;
  std::shared_ptr<Request> file_request;
  std::function<void(std::function<void()>)> schedule;
  static bool file_decode(Request &, EidosBytes);
  bool begin_file(std::shared_ptr<Request>);
  void show_file();
  void file_complete(std::shared_ptr<Request>);
  void cancel_file(uint32_t);
  void close_files();
  void file_io(Request &);
  bool queue_work(std::shared_ptr<Request>);
  EidosServices(EidosUi *app, HWND owner) : window(owner) {
    registryPath = L"Software\\Eidos\\" + wide(eidos_ui_identifier(app)) + L"\\Preferences";
  }
  void start() {
    std::thread([owner = shared_from_this()] {
      auto *self = owner.get();
      self->work();
    }).detach();
  }
  void work() {
      for (;;) {
        std::shared_ptr<Request> request;
        {
          std::unique_lock<std::mutex> lock(mutex);
          changed.wait(lock, [this] { return closing || !preferences.empty(); });
          if (closing) return;
          request = preferences.front();
          preferences.pop_front();
        }
        if (!request->cancelled) {
          if (request->kind == EIDOS_SERVICE_OPEN_FILE || request->kind == EIDOS_SERVICE_EXPORT_FILE)
            file_io(*request);
          else preference(*request);
        }
        {
          std::lock_guard<std::mutex> lock(mutex);
          if (closing) return;
          completed.push_back(request);
          notify();
        }
      }
  }
  ~EidosServices() { close(); }
  void close() {
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (closing) return;
      closing = true;
      for (auto &entry : requests) entry.second->cancel();
      preferences.clear();
      completed.clear();
    }
    close_files();
    root = nullptr;
    changed.notify_one();
    pending.clear();
    requests.clear();
  }
  static void error(Request &r, uint32_t status, const char *message) {
    r.status = status;
    r.output = message;
  }
  static bool decode(EidosBytes bytes, size_t limit, std::wstring &result) {
    if (bytes.len > limit || (bytes.len && (!bytes.data || memchr(bytes.data, 0, bytes.len))))
      return false;
    if (!bytes.len) return true;
    int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
        reinterpret_cast<const char *>(bytes.data), (int)bytes.len, nullptr, 0);
    if (!length) return false;
    result.resize(length);
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
        reinterpret_cast<const char *>(bytes.data), (int)bytes.len, result.data(), length) == length;
  }
  static bool encode(Request &r, const wchar_t *value, size_t length, size_t limit) {
    if (!length) { r.output.clear(); return true; }
    int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value,
        (int)length, nullptr, 0, nullptr, nullptr);
    if (!size || (size_t)size > limit) {
      error(r, EIDOS_SERVICE_FAILED, "Invalid native text");
      return false;
    }
    r.output.resize(size);
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value, (int)length,
                        r.output.data(), size, nullptr, nullptr);
    return true;
  }
  static bool key(const std::wstring &value) {
    if (value.empty() || value.size() > 128) return false;
    for (wchar_t c : value)
      if (!((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') ||
            (c >= L'0' && c <= L'9') || c == L'.' || c == L'_' || c == L'-'))
        return false;
    return true;
  }
  void capture(const EidosCommand &command) {
    auto found = requests.find(command.id);
    if (command.op == EIDOS_SERVICE_CANCEL) {
      if (found != requests.end()) { found->second->cancel(); cancel_file(command.id); }
      return;
    }
    if (found != requests.end()) return;
    auto request = std::make_shared<Request>();
    request->id = command.id;
    request->kind = command.kind;
    if (command.kind == EIDOS_SERVICE_WINDOWS_SELECT_ALL_AND_COPY) {
      request->valid = eidos_select_copy::decode(command.text.data, command.text.len,
                                                 command.label.len, request->target);
    } else if (command.kind == EIDOS_SERVICE_ALERT || command.kind == EIDOS_SERVICE_CONFIRM) {
      request->valid = command.label.len == 0 && prompt_decode(*request, command.text);
    } else if (command.kind == EIDOS_SERVICE_OPEN_FILE || command.kind == EIDOS_SERVICE_EXPORT_FILE) {
      request->valid = command.label.len == 0 && file_decode(*request, command.text);
    } else {
    size_t limit = command.kind == EIDOS_SERVICE_WRITE_CLIPBOARD_TEXT ? 1048576 : command.kind == EIDOS_SERVICE_OPEN_URL ? 8192 : 128;
    request->valid = decode(command.text, limit, request->text) &&
                     decode(command.label, 65536, request->value);
    if (command.kind >= EIDOS_SERVICE_READ_PREFERENCE && command.kind <= EIDOS_SERVICE_REMOVE_PREFERENCE)
      request->valid = request->valid && key(request->text);
    }
    requests.emplace(command.id, request);
    pending.push_back(request);
  }
  void preference(Request &r) {
    /* Encode names because registry value names are case-insensitive. */
    std::wstring name;
    const wchar_t *hex = L"0123456789abcdef";
    for (wchar_t c : r.text) { name += hex[c >> 4]; name += hex[c & 15]; }
    HKEY handle = nullptr;
    LSTATUS result = r.kind == EIDOS_SERVICE_WRITE_PREFERENCE ?
        RegCreateKeyExW(HKEY_CURRENT_USER, registryPath.c_str(), 0, nullptr, 0,
                        KEY_QUERY_VALUE | KEY_SET_VALUE, nullptr, &handle, nullptr) :
        RegOpenKeyExW(HKEY_CURRENT_USER, registryPath.c_str(), 0,
                      r.kind == EIDOS_SERVICE_READ_PREFERENCE ? KEY_QUERY_VALUE : KEY_SET_VALUE, &handle);
    if (result == ERROR_FILE_NOT_FOUND) { r.status = r.kind == EIDOS_SERVICE_READ_PREFERENCE ? 1 : 0; return; }
    if (result != ERROR_SUCCESS) {
      error(r, result == ERROR_ACCESS_DENIED ? 4 : 7, "Preferences unavailable"); return;
    }
    struct RegistryClose { HKEY key; ~RegistryClose() { RegCloseKey(key); } } closeKey{handle};
    if (r.kind == EIDOS_SERVICE_READ_PREFERENCE) {
      DWORD type = 0, size = 0;
      result = RegQueryValueExW(handle, name.c_str(), nullptr, &type, nullptr, &size);
      if (result == ERROR_SUCCESS && (type != REG_SZ || size > 131074 || size % sizeof(wchar_t))) {
        error(r, EIDOS_SERVICE_FAILED, "Invalid preference value");
      } else if (result == ERROR_SUCCESS) {
        std::vector<wchar_t> value(size / sizeof(wchar_t) + 1, 0);
        result = RegQueryValueExW(handle, name.c_str(), nullptr, &type,
                                  reinterpret_cast<BYTE *>(value.data()), &size);
        if (result == ERROR_SUCCESS) {
          size_t count = size / sizeof(wchar_t);
          if (type != REG_SZ || size % sizeof(wchar_t) || !count ||
              count >= value.size() || value[count - 1] != L'\0') {
            error(r, EIDOS_SERVICE_FAILED, "Invalid preference value");
          } else {
            --count;
            if (std::find(value.begin(), value.begin() + count, L'\0') != value.begin() + count)
              error(r, EIDOS_SERVICE_FAILED, "Invalid preference value");
            else encode(r, value.data(), count, 65536);
          }
        }
      }
    } else if (r.kind == EIDOS_SERVICE_WRITE_PREFERENCE) {
      result = RegSetValueExW(handle, name.c_str(), 0, REG_SZ,
          reinterpret_cast<const BYTE *>(r.value.c_str()), (DWORD)((r.value.size() + 1) * sizeof(wchar_t)));
    } else result = RegDeleteValueW(handle, name.c_str());
    if (result == ERROR_FILE_NOT_FOUND) r.status = r.kind == EIDOS_SERVICE_READ_PREFERENCE ? 1 : 0;
    else if (result != ERROR_SUCCESS)
      error(r, result == ERROR_ACCESS_DENIED ? 4 : 7, "Preference operation failed");
  }
  void execute(Request &r) {
    if (!r.valid) { error(r, EIDOS_SERVICE_INVALID_INPUT, "Invalid service input"); return; }
    if (r.kind == EIDOS_SERVICE_WINDOWS_SELECT_ALL_AND_COPY) {
      try {
        if (!selectCopy || !selectCopy(r))
          error(r, EIDOS_SERVICE_UNAVAILABLE, "Selectable text unavailable");
      } catch (...) {
        error(r, EIDOS_SERVICE_FAILED, "Cannot copy selection");
      }
      return;
    }
    if (r.kind == EIDOS_SERVICE_CAPABILITIES) { r.output.assign(8, '\0'); r.output[0] = (char)254; r.output[1] = 7; return; }
    if (r.kind == EIDOS_SERVICE_READ_CLIPBOARD_TEXT || r.kind == EIDOS_SERVICE_WRITE_CLIPBOARD_TEXT) {
      if (!OpenClipboard(window)) { error(r, EIDOS_SERVICE_UNAVAILABLE, "Clipboard unavailable"); return; }
      struct ClipboardClose { ~ClipboardClose() { CloseClipboard(); } } closeClipboard;
      if (r.kind == EIDOS_SERVICE_READ_CLIPBOARD_TEXT) {
        if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) r.status = 1;
        else {
          HANDLE data = GetClipboardData(CF_UNICODETEXT);
          SIZE_T bytes = data ? GlobalSize(data) : 0;
          const wchar_t *value = data ? static_cast<const wchar_t *>(GlobalLock(data)) : nullptr;
          if (!value) error(r, EIDOS_SERVICE_FAILED, "Cannot read clipboard");
          else {
            size_t capacity = bytes / sizeof(wchar_t), length = 0;
            while (length < capacity && length <= 1048576 && value[length]) ++length;
            if (length == capacity || length > 1048576) error(r, EIDOS_SERVICE_FAILED, "Invalid clipboard text");
            else encode(r, value, length, 1048576);
            GlobalUnlock(data);
          }
        }
      } else {
        HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE, (r.text.size() + 1) * sizeof(wchar_t));
        void *value = data ? GlobalLock(data) : nullptr;
        if (!value) { if (data) GlobalFree(data); error(r, EIDOS_SERVICE_FAILED, "Cannot allocate clipboard text"); }
        else {
          memcpy(value, r.text.c_str(), (r.text.size() + 1) * sizeof(wchar_t));
          GlobalUnlock(data);
          if (!EmptyClipboard() || !SetClipboardData(CF_UNICODETEXT, data)) {
            GlobalFree(data); error(r, EIDOS_SERVICE_FAILED, "Cannot write clipboard");
          }
        }
      }
    } else if (r.kind == EIDOS_SERVICE_OPEN_URL) {
      IUri *uri = nullptr;
      size_t colon = r.text.find(L':');
      bool valid = colon != std::wstring::npos && colon > 0;
      for (size_t i = 0; valid && i < colon; ++i) {
        wchar_t c = r.text[i];
        bool alpha = (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z');
        if (!alpha && (!i || !((c >= L'0' && c <= L'9') || c == L'+' || c == L'-' || c == L'.')))
          valid = false;
      }
      std::vector<WORD> categories(r.text.size());
      if (valid) valid = GetStringTypeW(CT_CTYPE1, r.text.data(), (int)r.text.size(), categories.data()) != 0;
      for (WORD category : categories)
        if (category & (C1_CNTRL | C1_SPACE)) valid = false;
      if (valid) valid = SUCCEEDED(CreateUri(r.text.c_str(), Uri_CREATE_CANONICALIZE, 0, &uri));
      BSTR scheme = nullptr;
      if (valid) valid = SUCCEEDED(uri->GetSchemeName(&scheme)) && scheme && SysStringLen(scheme);
      if (scheme) SysFreeString(scheme);
      if (uri) uri->Release();
      if (!valid) { error(r, EIDOS_SERVICE_INVALID_INPUT, "Invalid absolute URL"); return; }
      SHELLEXECUTEINFOW info{};
      info.cbSize = sizeof(info);
      info.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_ASYNCOK;
      info.hwnd = window;
      info.lpVerb = L"open";
      info.lpFile = r.text.c_str();
      info.nShow = SW_SHOWNORMAL;
      if (!ShellExecuteExW(&info)) {
        DWORD code = GetLastError();
        error(r, code == ERROR_ACCESS_DENIED ? 4 :
                 code == ERROR_NO_ASSOCIATION ? 3 : 7, "Cannot open URL");
      }
    } else error(r, EIDOS_SERVICE_UNSUPPORTED, "Unsupported service");
  }
  void drain(EidosUi *app) {
    auto queue = std::move(pending);
    pending.clear();
    for (auto &r : queue) {
      if (r->cancelled) { requests.erase(r->id); continue; }
      if (r->valid && (r->kind == EIDOS_SERVICE_OPEN_FILE || r->kind == EIDOS_SERVICE_EXPORT_FILE || r->kind == EIDOS_SERVICE_ALERT || r->kind == EIDOS_SERVICE_CONFIRM)) {
        if (begin_file(r)) continue;
        std::lock_guard<std::mutex> lock(mutex);
        completed.push_back(r);
      } else if (r->valid && r->kind >= EIDOS_SERVICE_READ_PREFERENCE && r->kind <= EIDOS_SERVICE_REMOVE_PREFERENCE) {
        if (!queue_work(r)) {
          std::lock_guard<std::mutex> lock(mutex);
          completed.push_back(r);
        }
      } else {
        execute(*r);
        if (closing) return;
        std::lock_guard<std::mutex> lock(mutex);
        completed.push_back(r);
      }
    }
    std::deque<std::shared_ptr<Request>> replies;
    { std::lock_guard<std::mutex> lock(mutex); replies.swap(completed); }
    for (auto &r : replies) {
      requests.erase(r->id);
      if (file_request == r) file_request.reset();
      if (!r->cancelled)
        check(app, eidos_ui_service_result(app, r->id, r->status,
            {reinterpret_cast<const uint8_t *>(r->output.data()), r->output.size()}));
    }
  }
};

#include "dialogs.h"
#include "file_dialogs.h"
