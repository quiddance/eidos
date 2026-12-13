#pragma once

// File pickers share the top-level HWND lease with prompts. Embedded surfaces
// can also share a XAML tree without exposing a window handle.
struct EidosPresentationLease {
  HWND owner;
  bool acquired = false;
  xaml::XamlRoot tree{nullptr};
  inline static thread_local std::unordered_set<xaml::XamlRoot> trees;
  static constexpr const wchar_t *property = L"EidosPresentationLease";
  explicit EidosPresentationLease(HWND window) : owner(window) {
    if (IsWindow(owner) && !GetPropW(owner, property))
      acquired = SetPropW(owner, property, this) != FALSE;
  }
  EidosPresentationLease(HWND window, xaml::XamlRoot const &root)
      : EidosPresentationLease(window) {
    if (window && !acquired)
      return;
    if (!trees.insert(root).second) {
      release();
      return;
    }
    tree = root;
    acquired = true;
  }
  void release() {
    if (tree) {
      trees.erase(tree);
      tree = nullptr;
    }
    if (acquired && owner && GetPropW(owner, property) == this)
      RemovePropW(owner, property);
    acquired = false;
  }
  ~EidosPresentationLease() { release(); }
};

bool EidosServices::prompt_decode(Request &r, EidosBytes bytes) {
  if (!bytes.data || bytes.len < 20 || bytes.len > 20 + 256 + 16384 + 256)
    return false;
  size_t cursor = 0;
  auto number = [&]() {
    uint32_t n = 0;
    for (unsigned i = 0; i < 4; ++i)
      n |= uint32_t(bytes.data[cursor++]) << (i * 8);
    return n;
  };
  if (number() != 1)
    return false;
  const size_t limits[] = {256, 16384, 128, 128};
  for (unsigned i = 0; i < 4; ++i) {
    if (bytes.len - cursor < 4)
      return false;
    uint32_t length = number();
    if (length > limits[i] || length > bytes.len - cursor ||
        (!length && (i == 2 || (i == 3 && r.kind == EIDOS_SERVICE_CONFIRM))) ||
        (i == 3 && r.kind == EIDOS_SERVICE_ALERT && length))
      return false;
    if (!decode({bytes.data + cursor, length}, limits[i], r.prompt[i]))
      return false;
    cursor += length;
    for (wchar_t c : r.prompt[i]) {
      bool control = c < 32 || (c >= 127 && c <= 159) ||
                     (i != 1 && (c == 0x2028 || c == 0x2029));
      if (control && !(i == 1 && (c == '\n' || c == '\t')))
        return false;
    }
  }
  return cursor == bytes.len;
}

void EidosServices::dismiss_prompt() noexcept {
  auto dialog = std::exchange(active_prompt, nullptr);
  if (!dialog)
    return;
  try {
    dialog.Hide();
  } catch (...) { /* The XAML tree may be detached. */
  }
  prompt_lease.reset();
  if (!closing && file_request)
    file_complete(file_request);
}

void EidosServices::show_prompt() {
  auto request = file_request;
  if (!request || closing || request->file_dispatched)
    return;
  request->file_dispatched = true;
  if (request->cancelled) {
    file_complete(request);
    return;
  }

  try {
    auto tree = root ? root.XamlRoot() : nullptr;
    HWND top = window ? GetAncestor(window, GA_ROOT) : nullptr;
    if (!tree || !root.IsLoaded() ||
        (window && (!IsWindow(top) || GetForegroundWindow() != top ||
                    GetActiveWindow() != top))) {
      error(*request, EIDOS_SERVICE_UNAVAILABLE, "Dialog owner is inactive");
      file_complete(request);
      return;
    }
    auto lease = std::make_shared<EidosPresentationLease>(top, tree);
    if (!lease->acquired) {
      error(*request, EIDOS_SERVICE_BUSY, "Window already has a presentation");
      file_complete(request);
      return;
    }
    const bool confirm = request->kind == EIDOS_SERVICE_CONFIRM;
    controls::ContentDialog dialog;
    dialog.XamlRoot(tree);
    dialog.RequestedTheme(root.ActualTheme());
    dialog.Title(winrt::box_value(winrt::hstring(request->prompt[0])));
    controls::TextBlock message;
    message.Text(request->prompt[1]);
    message.TextWrapping(xaml::TextWrapping::Wrap);
    dialog.Content(message);
    if (confirm)
      dialog.PrimaryButtonText(request->prompt[2]);
    dialog.CloseButtonText(request->prompt[confirm ? 3 : 2]);
    dialog.DefaultButton(controls::ContentDialogButton::Close);

    auto dispatcher = root.DispatcherQueue();
    active_prompt = dialog;
    prompt_lease = std::move(lease);
    dialog.ShowAsync().Completed(
        [weak = weak_from_this(), dispatcher,
         request](auto const &operation,
                  winrt::Windows::Foundation::AsyncStatus status) {
          if (request->cancelled)
            return;
          bool success = false, accepted = false;
          if (status == winrt::Windows::Foundation::AsyncStatus::Completed) {
            try {
              accepted = operation.GetResults() ==
                         controls::ContentDialogResult::Primary;
              success = true;
            } catch (...) {
            }
          }
          // Completion may run off-thread or inline during ShowAsync/Hide.
          // Re-check identity on the dispatcher before touching the surface.
          try {
            dispatcher.TryEnqueue([weak, request, success, accepted] {
              auto self = weak.lock();
              if (!self || self->closing || self->file_request != request ||
                  !self->active_prompt)
                return;
              self->active_prompt = nullptr;
              self->prompt_lease.reset();
              if (!success)
                error(*request, EIDOS_SERVICE_UNAVAILABLE,
                      "Native dialog unavailable");
              else if (request->kind == EIDOS_SERVICE_CONFIRM) {
                request->output.assign(4, '\0');
                request->output[0] = accepted ? 1 : 0;
              }
              self->file_complete(request);
            });
          } catch (...) { /* Dispatcher shutdown. */
          }
        });
  } catch (...) {
    error(*request, EIDOS_SERVICE_UNAVAILABLE, "Native dialog unavailable");
    if (active_prompt)
      dismiss_prompt();
    else
      file_complete(request);
  }
}
