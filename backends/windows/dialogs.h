#pragma once

// The property belongs to the actual top-level owner, including embedded hosts.
struct EidosPresentationLease {
  HWND owner;
  bool acquired = false;
  static constexpr const wchar_t *property = L"EidosPresentationLease";
  explicit EidosPresentationLease(HWND window) : owner(window) {
    if (IsWindow(owner) && !GetPropW(owner, property))
      acquired = SetPropW(owner, property, this) != FALSE;
  }
  void release() {
    if (acquired && GetPropW(owner, property) == this) RemovePropW(owner, property);
    acquired = false;
  }
  ~EidosPresentationLease() { release(); }
};

bool EidosServices::prompt_decode(Request &r, EidosBytes bytes) {
  if (!bytes.data || bytes.len < 20 || bytes.len > 20 + 256 + 16384 + 256) return false;
  size_t cursor = 0;
  auto number = [&]() {
    uint32_t n = 0;
    for (unsigned i = 0; i < 4; ++i) n |= uint32_t(bytes.data[cursor++]) << (i * 8);
    return n;
  };
  if (number() != 1) return false;
  const size_t limits[] = {256, 16384, 128, 128};
  for (unsigned i = 0; i < 4; ++i) {
    if (bytes.len - cursor < 4) return false;
    uint32_t length = number();
    if (length > limits[i] || length > bytes.len - cursor ||
        (!length && (i == 2 || (i == 3 && r.kind == 10))) ||
        (i == 3 && r.kind == 9 && length)) return false;
    if (!decode({bytes.data + cursor, length}, limits[i], r.prompt[i])) return false;
    cursor += length;
    for (wchar_t c : r.prompt[i]) {
      bool control = c < 32 || (c >= 127 && c <= 159) || (i != 1 && (c == 0x2028 || c == 0x2029));
      if (control && !(i == 1 && (c == '\n' || c == '\t'))) return false;
    }
  }
  return cursor == bytes.len;
}

HRESULT CALLBACK EidosServices::prompt_callback(HWND dialog, UINT event, WPARAM, LPARAM, LONG_PTR data) {
  auto *owner = reinterpret_cast<EidosServices *>(data);
  if (event == TDN_CREATED) {
    owner->active_prompt = dialog;
    if (owner->closing || !owner->file_request || owner->file_request->cancelled)
      PostMessageW(dialog, TDM_CLICK_BUTTON, IDCANCEL, 0);
  } else if (event == TDN_DESTROYED) owner->active_prompt = nullptr;
  return S_OK;
}

void EidosServices::show_prompt() {
  auto keep_alive = shared_from_this();
  auto request = file_request;
  if (!request || closing || request->file_dispatched) return;
  request->file_dispatched = true;
  if (request->cancelled) { file_complete(request); return; }
  HWND top = GetAncestor(window, GA_ROOT);
  if (!IsWindow(top) || GetForegroundWindow() != top || GetActiveWindow() != top) {
    error(*request, EIDOS_SERVICE_UNAVAILABLE, "Dialog owner is inactive");
    file_complete(request);
    return;
  }
  EidosPresentationLease lease(top);
  if (!lease.acquired) {
    error(*request, EIDOS_SERVICE_BUSY, "Window already has a presentation");
    file_complete(request);
    return;
  }
  std::wstring labels[2];
  for(unsigned i=0;i<2;++i) for(wchar_t ch:request->prompt[i+2]) { labels[i]+=ch; if(ch==L'&') labels[i]+=ch; }
  TASKDIALOG_BUTTON buttons[] = {{IDOK, labels[0].c_str()}, {IDCANCEL, labels[1].c_str()}};
  TASKDIALOGCONFIG config{};
  config.cbSize = sizeof(config);
  config.hwndParent = lease.owner;
  config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
  config.pszWindowTitle = request->prompt[0].c_str();
  config.pszContent = request->prompt[1].c_str();
  config.cButtons = request->kind == 10 ? 2 : 1;
  config.pButtons = buttons;
  config.nDefaultButton = request->kind == 10 ? IDCANCEL : IDOK;
  config.pfCallback = prompt_callback;
  config.lpCallbackData = reinterpret_cast<LONG_PTR>(this);
  int choice = IDCANCEL;
  HRESULT result = TaskDialogIndirect(&config, &choice, nullptr, nullptr);
  active_prompt = nullptr;
  lease.release();
  if (!closing && !request->cancelled) {
    if (FAILED(result)) error(*request, EIDOS_SERVICE_UNAVAILABLE, "Native dialog unavailable");
    else if (request->kind == 10) {
      request->output.assign(4, '\0');
      request->output[0] = choice == IDOK ? 1 : 0;
    }
  }
  file_complete(request);
}
