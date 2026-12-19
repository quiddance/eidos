#pragma once
#include <atomic>
#include <mutex>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Foundation.Collections.h>
namespace eidos_transfers {
namespace data = winrt::Windows::ApplicationModel::DataTransfer;
namespace storage = winrt::Windows::Storage;
namespace streams = storage::Streams;
using eidos_interactions::integer;
using eidos_interactions::put;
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
  xaml::FrameworkElement view{nullptr};
  std::vector<uint8_t> body;
  std::vector<File> files;
  std::wstring text;
  std::shared_ptr<Reservation> reservation;

  bool wasDraggable = false;
  winrt::event_token start{};
  std::atomic_bool live{true};
};
struct Target {
  uint32_t id = 0, kinds = 0, maxFiles = 0;
  uint64_t revision = 0, session = 0;
  size_t maximum = 0;
  xaml::FrameworkElement view{nullptr};
  bool wasDrop = false;
  winrt::event_token over{}, drop{};
  winrt::Windows::Foundation::IAsyncInfo operation{nullptr};
  void cancel() {
    session = 0;
    if (auto op = std::exchange(operation, nullptr))
      try {
        op.Cancel();
      } catch (winrt::hresult_error const &) {
      }
  }
};
struct Event {
  uint32_t id, state, error;
  uint64_t revision, serial;
  std::vector<uint8_t> body;
  std::shared_ptr<Reservation> reservation;
};

inline winrt::fire_and_forget
writeFile(std::shared_ptr<Source> source, File file,
          storage::StreamedFileDataRequest request) {
  try {
    // The provider may outlive the source registration and its UI thread.
    auto scratch = std::make_shared<Reservation>(source->reservation->budget,
                                                 65536, false);
    streams::DataWriter writer(request);
    for (size_t offset = 0; offset < file.size;) {
      if (!source->live)
        throw winrt::hresult_canceled();
      auto count = std::min<size_t>(65536, file.size - offset);
      auto begin = source->body.data() + file.offset + offset;
      writer.WriteBytes({begin, begin + count});
      if (co_await writer.StoreAsync() != count)
        throw winrt::hresult_error(E_FAIL);
      offset += count;
    }
    writer.DetachStream();
    request.Close();
  } catch (...) {
    try {
      request.FailAndClose(storage::StreamedFileFailureMode::Failed);
    } catch (...) {
    }
  }
}
inline winrt::fire_and_forget provide(std::shared_ptr<Source> source,
                                      xaml::DragStartingEventArgs args) {
  xaml::DragOperationDeferral deferral{nullptr};
  try {
    args.AllowedOperations(data::DataPackageOperation::Copy);
    args.Data().RequestedOperation(data::DataPackageOperation::Copy);
    if (source->kind == 1) {
      args.Data().SetText(source->text);
      co_return;
    }
    deferral = args.GetDeferral();
    auto items = winrt::single_threaded_vector<storage::IStorageItem>();
    for (auto const &file : source->files) {
      auto item = co_await storage::StorageFile::CreateStreamedFileAsync(
          file.name,
          [source, file](storage::StreamedFileDataRequest const &request) {
            writeFile(source, file, request);
          },
          nullptr);
      if (!source->live)
        throw winrt::hresult_canceled();
      items.Append(item);
    }
    args.Data().SetStorageItems(items, true);
  } catch (...) {
    try {
      args.Cancel(true);
    } catch (...) {
    }
  }
  if (deferral)
    try {
      deferral.Complete();
    } catch (...) {
    }
}
struct Coordinator : std::enable_shared_from_this<Coordinator> {
  EidosHost *host;
  std::shared_ptr<Budget> budget = std::make_shared<Budget>();
  std::unordered_map<uint32_t, std::shared_ptr<Source>> sources;
  std::unordered_map<uint32_t, std::shared_ptr<Target>> targets;
  std::vector<std::weak_ptr<Source>> snapshots;

  std::deque<Event> events;
  uint64_t serial = 0;
  bool posted = false;
  explicit Coordinator(EidosHost *h) : host(h) {}
  bool attached(uint32_t id) {
    if (!host)
      return false;
    auto node = host->nodes.find(id);
    return node != host->nodes.end() &&
           eidos_focus::active(host, node->second.view) &&
           eidos_focus::enabled(host, node->second);
  }
  void emit(Event event) {
    if (!host || host->stopped)
      return;
    for (const Event &old : events) {
      if (old.id == event.id &&
          (old.state >= 3 ? old.state : 0) ==
              (event.state >= 3 ? event.state : 0) &&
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

    if (posted)
      return;
    posted = true;
    host->defer([weak = weak_from_this()](EidosHost &h) {
      auto self = weak.lock();
      if (!self)
        return;
      self->posted = false;
      while (self->host && !self->events.empty()) {
        auto e = std::move(self->events.front());
        self->events.pop_front();
        if (e.state < 3) {
          auto it = self->targets.find(e.id);
          if (it == self->targets.end() || it->second->revision != e.revision ||
              it->second->session != e.serial)
            continue;
        }
        auto bytes = std::move(e.body);
        if (bytes.empty())
          bytes.resize(32);
        put(bytes.data(), 1, 4);
        put(bytes.data() + 4, e.id, 4);
        put(bytes.data() + 8, e.revision, 8);
        put(bytes.data() + 16, e.serial, 8);
        put(bytes.data() + 24, e.state, 4);
        put(bytes.data() + 28, e.error, 4);
        h.check(eidos_ui_transfer(h.app, {bytes.data(), bytes.size()}));
        if (self->host)
          h.flush();
      }
    });
  }
  static winrt::fire_and_forget
  receive(std::weak_ptr<Coordinator> weak, std::shared_ptr<Target> target,
          uint64_t session, uint32_t kind, xaml::DragEventArgs args,
          std::shared_ptr<Reservation> reservation) {
    xaml::DragOperationDeferral deferral{nullptr};
    uint32_t error = 0;
    std::vector<uint8_t> bytes;
    // Cancellation can race each await. Only the active session can publish.
    auto current = [&] { return target->session == session; };
    try {
      deferral = args.GetDeferral();
      auto view = args.DataView();
      size_t maximum = target->maximum;
      if (kind == 1)
        maximum = std::min<size_t>(maximum, 1024 * 1024);
      bytes.reserve(maximum + 4400);
      bytes.resize(32);
      append(bytes, kind, 4);
      if (kind == 1) {
        auto read = view.GetTextAsync();
        target->operation = read;
        auto value = co_await read;
        if (!current())
          throw 5u;
        if (value.size() > maximum)
          throw 4u;
        if (wmemchr(value.c_str(), 0, value.size()))
          throw 3u;
        int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
                                    value.c_str(), int(value.size()), nullptr,
                                    0, nullptr, nullptr);
        if (!n && !value.empty())
          throw 3u;
        if (size_t(n) > maximum)
          throw 4u;
        append(bytes, 1, 4);
        append(bytes, n, 4);
        auto start = bytes.size();
        bytes.resize(start + n);
        if (n &&
            !WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.c_str(),
                                 int(value.size()),
                                 reinterpret_cast<char *>(bytes.data() + start),
                                 n, nullptr, nullptr))
          throw 3u;
      } else {
        auto get = view.GetStorageItemsAsync();
        target->operation = get;
        auto items = co_await get;
        if (!current())
          throw 5u;
        if (!items.Size())
          throw 3u;
        if (items.Size() > target->maxFiles)
          throw 4u;
        append(bytes, items.Size(), 4);
        for (auto item : items) {
          auto file = item.try_as<storage::StorageFile>();
          if (!file)
            throw 1u;
          auto name = file.Name();
          if (name.size() > 255)
            throw 3u;
          auto label = utf8(name.c_str(), name.size());
          if (!basename(reinterpret_cast<const uint8_t *>(label.data()),
                        label.size(), false))
            throw 3u;
          append(bytes, label.size(), 4);
          auto length = bytes.size();
          append(bytes, 0, 8);
          bytes.insert(bytes.end(), label.begin(), label.end());
          auto start = bytes.size();
          auto open = file.OpenReadAsync();
          target->operation = open;
          auto stream = co_await open;
          if (!current())
            throw 5u;
          if (stream.Size() > maximum)
            throw 4u;
          streams::DataReader reader(stream.GetInputStreamAt(0));
          reader.InputStreamOptions(streams::InputStreamOptions::Partial);
          for (;;) {
            auto load = reader.LoadAsync(
                uint32_t(std::min<size_t>(65536, maximum + 1)));
            target->operation = load;
            uint32_t count = co_await load;
            if (!current())
              throw 5u;
            if (count > maximum)
              throw 4u;
            if (!count)
              break;
            auto offset = bytes.size();
            bytes.resize(offset + count);
            reader.ReadBytes(
                {bytes.data() + offset, bytes.data() + offset + count});
            maximum -= count;
          }
          put(bytes.data() + length, bytes.size() - start, 8);
          stream.Close();
        }
      }
    } catch (uint32_t code) {
      error = code;
    } catch (...) {
      error = 6;
    }
    try {
      auto self = weak.lock();
      if (!self || !current() || !self->attached(target->id))
        error = 5;
      if (error)
        args.AcceptedOperation(data::DataPackageOperation::None);
      if (self && current()) {
        target->operation = nullptr;
        if (error)
          bytes.clear();
        self->emit({target->id, error ? 2u : 1u, error, target->revision,
                    session, std::move(bytes), reservation});
      }
    } catch (...) {
    }
    if (deferral)
      try {
        deferral.Complete();
      } catch (...) {
      }
  }
  void drag(uint32_t id, xaml::DragEventArgs const &args, bool drop) {
    auto it = targets.find(id);
    if (it == targets.end() || !attached(id))
      return;
    auto target = it->second;
    if ((args.AllowedOperations() & data::DataPackageOperation::Copy) ==
        data::DataPackageOperation::None)
      return;
    auto view = args.DataView();
    uint32_t kind =
        (target->kinds & 2) &&
                view.Contains(data::StandardDataFormats::StorageItems())
            ? 2
        : (target->kinds & 1) &&
                view.Contains(data::StandardDataFormats::Text())
            ? 1
            : 0;
    if (!kind)
      return;
    args.Handled(true);
    args.AcceptedOperation(data::DataPackageOperation::Copy);
    if (!drop)
      return;
    target->cancel();
    target->session = ++serial;
    std::shared_ptr<Reservation> reservation;
    try {
      reservation =
          std::make_shared<Reservation>(budget, target->maximum + 70000, true);
    } catch (...) {
      args.AcceptedOperation(data::DataPackageOperation::None);
      emit({id, 2, 7, target->revision, serial, {}, {}});
      return;
    }
    emit({id, 0, 0, target->revision, serial, {}, reservation});
    receive(weak_from_this(), target, serial, kind, args, reservation);
  }
  void removeSource(uint32_t id) {
    auto it = sources.find(id);
    if (it == sources.end())
      return;
    auto source = it->second;
    sources.erase(it);
    source->view.DragStarting(source->start);
    try {
      source->view.CanDrag(source->wasDraggable);
    } catch (winrt::hresult_error const &) {
    }
    source->view = nullptr;
  }
  void removeTarget(uint32_t id) {
    auto it = targets.find(id);
    if (it == targets.end())
      return;
    auto target = it->second;
    targets.erase(it);
    target->cancel();
    target->view.DragOver(target->over);
    target->view.Drop(target->drop);
    try {
      target->view.AllowDrop(target->wasDrop);
    } catch (winrt::hresult_error const &) {
    }
    target->view = nullptr;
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
    auto &node = host->nodes.at(c.id);
    if (node.otp || node.kind == EIDOS_UI_INPUT || node.kind == EIDOS_UI_SEARCH_FIELD || node.kind == EIDOS_UI_NUMBER_FIELD ||
        node.kind == EIDOS_UI_SECURE_INPUT) {
      emit({c.id, c.op == 26 ? 3u : 4u, 1, revision, 0, {}, {}});
      return;
    }
    if (c.op == 26 && !sources.count(c.id) && sources.size() >= 256)
      throw std::runtime_error("Transfer source limit");
    if (c.op == 27 && !targets.count(c.id) && targets.size() >= 256)
      throw std::runtime_error("Transfer target limit");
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
      source->view = node.view;
      source->body.assign(c.text.data + 8, c.text.data + c.text.len);
      source->files = std::move(files);
      source->text = std::move(text);

      source->wasDraggable = node.view.CanDrag();
      source->start = node.view.DragStarting(
          [weak = weak_from_this(),
           id = c.id](auto const &, xaml::DragStartingEventArgs const &args) {
            auto self = weak.lock();
            if (!self || !self->attached(id) || !self->sources.count(id)) {
              args.Cancel(true);
              return;
            }
            provide(self->sources.at(id), args);
          });
      node.view.CanDrag(true);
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
      target->view = node.view;

      target->wasDrop = node.view.AllowDrop();
      target->over = node.view.DragOver(
          [weak = weak_from_this(),
           id = c.id](auto const &, xaml::DragEventArgs const &args) {
            if (auto self = weak.lock())
              self->drag(id, args, false);
          });
      target->drop =
          node.view.Drop([weak = weak_from_this(), id = c.id](
                             auto const &, xaml::DragEventArgs const &args) {
            if (auto self = weak.lock())
              self->drag(id, args, true);
          });
      node.view.AllowDrop(true);
      targets.emplace(c.id, target);
      emit({c.id, 4, 0, revision, 0, {}, {}});
    }
  }
  void remove(uint32_t id) {
    removeSource(id);
    removeTarget(id);
  }
  void close() {

    host = nullptr;
    for (auto &weak : snapshots)
      if (auto source = weak.lock())
        source->live = false;
    snapshots.clear();
    while (!sources.empty())
      removeSource(sources.begin()->first);
    while (!targets.empty())
      removeTarget(targets.begin()->first);

    events.clear();
  }
};
} // namespace eidos_transfers
