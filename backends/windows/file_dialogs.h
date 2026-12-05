#pragma once
static constexpr size_t eidosFileLimit = 16u * 1024u * 1024u;
static uint32_t fileU32(const uint8_t *bytes) {
  return uint32_t(bytes[0]) | uint32_t(bytes[1]) << 8 |
         uint32_t(bytes[2]) << 16 | uint32_t(bytes[3]) << 24;
}
static bool portableFileName(const std::wstring &name) {
  if (name.empty() || name == L"." || name == L".." || name.back() == L'.' || name.back() == L' ')
    return false;
  std::vector<WORD> categories(name.size());
  if (!GetStringTypeW(CT_CTYPE1, name.data(), (int)name.size(), categories.data())) return false;
  for (size_t i = 0; i < name.size(); ++i)
    if ((categories[i] & C1_CNTRL) || wcschr(L"/\\:*?\"<>|", name[i])) return false;
  auto base = name.substr(0, name.find(L'.'));
  for (auto &c : base) if (c >= L'a' && c <= L'z') c -= L'a' - L'A';
  if (base == L"CON" || base == L"PRN" || base == L"AUX" || base == L"NUL" ||
      base == L"CONIN$" || base == L"CONOUT$") return false;
  if (base.size() == 4 && (base.substr(0, 3) == L"COM" || base.substr(0, 3) == L"LPT")) {
    wchar_t suffix = base[3];
    if ((suffix >= L'1' && suffix <= L'9') || suffix == L'\u00b9' || suffix == L'\u00b2' || suffix == L'\u00b3')
      return false;
  }
  return true;
}
bool EidosServices::file_decode(Request &r, EidosBytes input) {
  if (!input.data || input.len < 4 || input.len > eidosFileLimit + 259) return false;
  uint32_t length = fileU32(input.data);
  if (r.kind == EIDOS_SERVICE_OPEN_FILE) {
    r.maximum = length;
    return input.len == 4 && length && length <= eidosFileLimit;
  }
  if (!length || length > 255 || input.len < 4u + length || input.len - 4u - length > eidosFileLimit)
    return false;
  if (!decode({input.data + 4, length}, 255, r.text) || !portableFileName(r.text)) return false;
  r.file_bytes.assign(input.data + 4 + length, input.data + input.len);
  return true;
}
bool EidosServices::queue_work(std::shared_ptr<Request> r) {
  if (!started) {
    try { start(); started = true; }
    catch (const std::system_error &) {
      error(*r, EIDOS_SERVICE_UNAVAILABLE, "Native worker unavailable");
      return false;
    }
  }
  std::lock_guard<std::mutex> lock(mutex);
  preferences.push_back(std::move(r));
  changed.notify_one();
  return true;
}
LRESULT CALLBACK EidosServices::file_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
  if (message == WM_NCCREATE) {
    auto *create = reinterpret_cast<CREATESTRUCTW *>(lparam);
    SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    return TRUE;
  }
  auto *state = reinterpret_cast<EidosServices *>(GetWindowLongPtrW(window, GWLP_USERDATA));
  if ((message == WM_APP + 51 || (message == WM_TIMER && wparam == 1)) && state) {
    // Modal dispatch owns its state and never runs inside an EidosHost method.
    auto owner = state->shared_from_this();
    KillTimer(window, 1);
    if (!owner->closing && owner->file_request && !owner->file_request->file_dispatched) {
      if (owner->owner_ready && owner->owner_ready(owner->window, owner->generation))
        { if (owner->file_request->kind >= 9) owner->show_prompt(); else owner->show_file(); }
      else if (IsWindow(owner->window)) SetTimer(window, 1, 10, nullptr);
      else {
        error(*owner->file_request, EIDOS_SERVICE_UNAVAILABLE, "File picker owner is unavailable");
        owner->file_complete(owner->file_request);
      }
    }
    return 0;
  }
  return DefWindowProcW(window, message, wparam, lparam);
}
bool EidosServices::begin_file(std::shared_ptr<Request> r) {
  if (file_request) { error(*r, EIDOS_SERVICE_BUSY, "A file request is already active"); return false; }
  if (!r->prepare_file()) { error(*r, EIDOS_SERVICE_UNAVAILABLE, "Cannot prepare file cancellation"); return false; }
  if (!owner_ready || !IsWindow(window)) {
    error(*r, EIDOS_SERVICE_UNAVAILABLE, "A live window is required for file selection"); return false;
  }
  if (!file_dispatcher) {
    WNDCLASSW type{};
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpfnWndProc = file_proc;
    type.lpszClassName = L"EidosFileRequests";
    if (!RegisterClassW(&type) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
      error(*r, EIDOS_SERVICE_UNAVAILABLE, "Cannot create file picker dispatch"); return false;
    }
    file_dispatcher = CreateWindowExW(0, type.lpszClassName, L"", 0, 0, 0, 0, 0,
                                      HWND_MESSAGE, nullptr, type.hInstance, this);
    if (!file_dispatcher) { error(*r, EIDOS_SERVICE_UNAVAILABLE, "Cannot create file picker dispatch"); return false; }
  }
  file_request = r;
  if (!PostMessageW(file_dispatcher, WM_APP + 51, 0, 0)) {
    file_request.reset();
    error(*r, EIDOS_SERVICE_UNAVAILABLE, "Cannot schedule file picker"); return false;
  }
  return true;
}
void EidosServices::file_complete(std::shared_ptr<Request> r) {
  std::lock_guard<std::mutex> lock(mutex);
  if (closing) return;
  completed.push_back(std::move(r));
  PostMessageW(window, WM_APP + 2, generation, 0);
}
// The default overwrite prompt decides consent. Remember its destination only;
// a later choice of another filename must not inherit that consent.
struct EidosOverwriteEvents final : IFileDialogEvents {
  ULONG references = 1;
  std::wstring destination;
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **result) override {
    if (!result) return E_POINTER;
    *result = nullptr;
    if (iid == IID_IUnknown || iid == IID_IFileDialogEvents) {
      *result = static_cast<IFileDialogEvents *>(this); AddRef(); return S_OK;
    }
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
  ULONG STDMETHODCALLTYPE Release() override { auto remaining = --references; if (!remaining) delete this; return remaining; }
  HRESULT STDMETHODCALLTYPE OnFileOk(IFileDialog *) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE OnFolderChanging(IFileDialog *, IShellItem *) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE OnFolderChange(IFileDialog *) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE OnSelectionChange(IFileDialog *) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE OnShareViolation(IFileDialog *, IShellItem *, FDE_SHAREVIOLATION_RESPONSE *response) override {
    *response = FDESVR_DEFAULT; return S_OK;
  }
  HRESULT STDMETHODCALLTYPE OnTypeChange(IFileDialog *) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE OnOverwrite(IFileDialog *, IShellItem *item, FDE_OVERWRITE_RESPONSE *response) override {
    destination.clear();
    PWSTR path = nullptr;
    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) destination = path;
    if (path) CoTaskMemFree(path);
    *response = FDEOR_DEFAULT;
    return S_OK;
  }
};
void EidosServices::show_file() {
  auto r = file_request;
  if (!r || closing || r->file_dispatched) return;
  // Modal loops may dispatch an already-queued timer/message. Each request may
  // enter native presentation only once, including while its worker is active.
  r->file_dispatched = true;
  if (r->cancelled) { file_complete(r); return; }
  Microsoft::WRL::ComPtr<IFileDialog> dialog;
  HRESULT result = CoCreateInstance(r->kind == EIDOS_SERVICE_OPEN_FILE ? CLSID_FileOpenDialog : CLSID_FileSaveDialog,
      nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
  FILEOPENDIALOGOPTIONS options = 0;
  if (SUCCEEDED(result)) result = dialog->GetOptions(&options);
  if (SUCCEEDED(result)) result = dialog->SetOptions((options & ~FOS_ALLOWMULTISELECT) |
      FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR | FOS_DONTADDTORECENT |
      (r->kind == EIDOS_SERVICE_OPEN_FILE ? FOS_FILEMUSTEXIST : FOS_OVERWRITEPROMPT));
  if (SUCCEEDED(result) && r->kind == EIDOS_SERVICE_EXPORT_FILE) result = dialog->SetFileName(r->text.c_str());
  if (FAILED(result)) {
    error(*r, EIDOS_SERVICE_UNAVAILABLE, "Native file picker is unavailable"); file_complete(r); return;
  }
  Microsoft::WRL::ComPtr<EidosOverwriteEvents> overwrite;
  DWORD cookie = 0;
  if (r->kind == EIDOS_SERVICE_EXPORT_FILE) {
    overwrite.Attach(new EidosOverwriteEvents());
    if (FAILED(dialog->Advise(overwrite.Get(), &cookie))) {
      error(*r, EIDOS_SERVICE_UNAVAILABLE, "Cannot observe overwrite consent"); file_complete(r); return;
    }
  }
  EidosPresentationLease lease(GetAncestor(window, GA_ROOT));
  if (!lease.acquired) { error(*r, EIDOS_SERVICE_BUSY, "Window already has a presentation"); file_complete(r); return; }
  active_dialog = dialog.Get();
  result = dialog->Show(GetAncestor(window, GA_ROOT));
  active_dialog = nullptr;
  lease.release();
  if (overwrite) dialog->Unadvise(cookie);
  if (closing || r->cancelled) { file_complete(r); return; }
  if (result == HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
    error(*r, EIDOS_SERVICE_CANCELLED, "File selection cancelled"); file_complete(r); return;
  }
  Microsoft::WRL::ComPtr<IShellItem> item;
  PWSTR path = nullptr;
  if (FAILED(result) || FAILED(dialog->GetResult(&item)) ||
      FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) || !path) {
    if (path) CoTaskMemFree(path);
    error(*r, EIDOS_SERVICE_FAILED, "Selected file is unavailable"); file_complete(r); return;
  }
  r->file_path = path;
  r->replace_existing = overwrite && !overwrite->destination.empty() &&
      r->file_path == overwrite->destination;
  CoTaskMemFree(path);
  auto name = r->file_path.substr(r->file_path.find_last_of(L"/\\") + 1);
  if (name.empty() || name == L"." || name == L".." || !encode(*r, name.data(), name.size(), 255)) {
    error(*r, EIDOS_SERVICE_FAILED, "Invalid selected filename"); file_complete(r); return;
  }
  r->file_name = std::move(r->output);
  r->output.clear();
  if (!queue_work(r)) file_complete(r);
}
void EidosServices::cancel_file(uint32_t id) {
  if (file_request && file_request->id == id && active_prompt)
    SendMessageW(active_prompt, TDM_CLICK_BUTTON, IDCANCEL, 0);
  if (file_request && file_request->id == id && active_dialog)
    active_dialog->Close(HRESULT_FROM_WIN32(ERROR_CANCELLED));
}
void EidosServices::close_files() {
  if (active_prompt) SendMessageW(active_prompt, TDM_CLICK_BUTTON, IDCANCEL, 0);
  if (active_dialog) active_dialog->Close(HRESULT_FROM_WIN32(ERROR_CANCELLED));
  if (file_dispatcher) {
    DestroyWindow(file_dispatcher);
    file_dispatcher = nullptr;
  }
  file_request.reset();
}
// Only the worker waits for cancellation retirement. The UI signals the request
// event, and never waits for file or provider I/O to complete.
static bool fileTransfer(EidosServices::Request &r, HANDLE handle, bool writing,
                         void *buffer, DWORD size, uint64_t offset, DWORD &count) {
  if (r.cancelled) { SetLastError(ERROR_OPERATION_ABORTED); return false; }
  OVERLAPPED operation{};
  operation.Offset = (DWORD)offset;
  operation.OffsetHigh = (DWORD)(offset >> 32);
  operation.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!operation.hEvent) return false;
  BOOL done = writing ? WriteFile(handle, buffer, size, &count, &operation)
                      : ReadFile(handle, buffer, size, &count, &operation);
  DWORD error = done ? ERROR_SUCCESS : GetLastError();
  if (!done && error == ERROR_IO_PENDING) {
    HANDLE events[] = {operation.hEvent, r.cancel_event.get()};
    DWORD wait = WaitForMultipleObjects(2, events, FALSE, 60000);
    if (wait != WAIT_OBJECT_0) {
      CancelIoEx(handle, &operation);
      // OVERLAPPED and its buffer remain live until the kernel retires them.
      GetOverlappedResult(handle, &operation, &count, TRUE);
      error = wait == WAIT_TIMEOUT ? ERROR_TIMEOUT : ERROR_OPERATION_ABORTED;
      done = FALSE;
    } else {
      done = GetOverlappedResult(handle, &operation, &count, FALSE);
      error = done ? ERROR_SUCCESS : GetLastError();
    }
  }
  CloseHandle(operation.hEvent);
  if (!writing && error == ERROR_HANDLE_EOF) { count = 0; return true; }
  SetLastError(error);
  return done != FALSE;
}
void EidosServices::file_io(Request &r) {
  auto failure = [&] {
    error(r, GetLastError() == ERROR_ACCESS_DENIED ? EIDOS_SERVICE_DENIED : EIDOS_SERVICE_FAILED,
          "File operation failed");
  };
  if (r.cancelled) return;
  if (!r.cancel_event) { error(r, EIDOS_SERVICE_UNAVAILABLE, "File cancellation is unavailable"); return; }
  if (r.kind == EIDOS_SERVICE_OPEN_FILE) {
    HANDLE handle = CreateFileW(r.file_path.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_SEQUENTIAL_SCAN | FILE_FLAG_OVERLAPPED, nullptr);
    if (handle == INVALID_HANDLE_VALUE) { failure(); return; }
    struct CloseFile { HANDLE value; ~CloseFile() { CloseHandle(value); } } close{handle};
    uint32_t name_size = (uint32_t)r.file_name.size();
    r.output.resize(4);
    for (unsigned i = 0; i < 4; ++i) r.output[i] = (char)(name_size >> (i * 8));
    r.output += r.file_name;
    size_t total = 0;
    for (;;) {
      if (r.cancelled) return;
      char chunk[65536];
      DWORD count = 0;
      if (!fileTransfer(r, handle, false, chunk,
          (DWORD)std::min(sizeof(chunk), size_t(r.maximum) - total + 1), total, count)) { failure(); return; }
      if (!count) return;
      if (count > r.maximum - total) { error(r, EIDOS_SERVICE_FAILED, "Selected file exceeds its byte limit"); return; }
      r.output.append(chunk, count);
      total += count;
    }
  }
  auto slash = r.file_path.find_last_of(L"/\\");
  if (slash == std::wstring::npos) { error(r, EIDOS_SERVICE_FAILED, "Invalid export destination"); return; }
  GUID identifier{}; wchar_t unique[40]{};
  if (FAILED(CoCreateGuid(&identifier)) || !StringFromGUID2(identifier, unique, 40)) {
    error(r, EIDOS_SERVICE_FAILED, "Cannot create export temporary name"); return;
  }
  std::wstring temporary = r.file_path.substr(0, slash + 1) + L".eidos-" + unique + L".tmp";
  HANDLE handle = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                              FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr);
  if (handle == INVALID_HANDLE_VALUE) { failure(); return; }
  struct RemoveTemporary { const std::wstring &path; ~RemoveTemporary() { DeleteFileW(path.c_str()); } } remove{temporary};
  bool success = true;
  size_t offset = 0;
  while (offset < r.file_bytes.size() && !r.cancelled) {
    DWORD written = 0;
    if (!fileTransfer(r, handle, true, r.file_bytes.data() + offset,
        (DWORD)std::min(size_t(65536), r.file_bytes.size() - offset), offset, written) || !written) {
      failure(); success = false; break;
    }
    offset += written;
  }
  if (success && !r.cancelled && !FlushFileBuffers(handle)) { failure(); success = false; }
  if (!CloseHandle(handle) && success) { failure(); success = false; }
  if (success && !r.cancelled) {
    BOOL saved = r.replace_existing
        ? ReplaceFileW(r.file_path.c_str(), temporary.c_str(), nullptr, 0, nullptr, nullptr)
        : MoveFileExW(temporary.c_str(), r.file_path.c_str(), MOVEFILE_WRITE_THROUGH);
    if (!saved) failure();
  }
}
