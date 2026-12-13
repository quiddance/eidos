#pragma once
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
namespace eidos_menus {
struct Record {
  uint32_t kind, action, depth, flags;
  std::wstring label;
};
struct Menu {
  uint32_t id, scope, mode, anchor = 0;
  uint64_t revision, serial = 0, actionSerial = 0;
  controls::MenuFlyout popup{nullptr};
  std::vector<Record> records;
};
struct Command {
  uint32_t op, id, parent, index, kind;
  std::vector<uint8_t> text;
};
struct Coordinator : std::enable_shared_from_this<Coordinator> {
  EidosHost *host;
  std::map<uint32_t, std::shared_ptr<Menu>> menus;
  std::deque<Command> commands;
  bool queued = false;
  uint32_t barId = 0, tracking = 0;
  explicit Coordinator(EidosHost *value) : host(value) {}
  static uint64_t integer(const uint8_t *p, unsigned n) {
    uint64_t v = 0;
    for (unsigned i = 0; i < n; ++i)
      v |= uint64_t(p[i]) << (8 * i);
    return v;
  }
  void report(uint32_t id, uint64_t revision, uint64_t serial, uint32_t event,
              uint32_t value) {
    if (!host || host->stopped)
      return;
    uint8_t bytes[32]{};
    auto put = [&](unsigned offset, uint64_t number, unsigned width) {
      for (unsigned i = 0; i < width; ++i)
        bytes[offset + i] = uint8_t(number >> (8 * i));
    };
    put(0, 1, 4);
    put(4, id, 4);
    put(8, revision, 8);
    put(16, serial, 8);
    put(24, event, 4);
    put(28, value, 4);

    host->check(eidos_ui_menu(host->app, {bytes, sizeof bytes}));
    if (host)
      host->flush();
  }
  void schedule() {
    if (!host || host->stopped || queued || commands.empty())
      return;
    queued = true;
    host->defer([weak = weak_from_this()](EidosHost &) {
      if (auto self = weak.lock())
        self->drain();
    });
  }
  void capture(const EidosCommand &c) {
    if (c.text.len > 65536 || (c.text.len && !c.text.data) ||
        commands.size() >= 128)
      throw std::runtime_error("Invalid native menu command");
    Command command{c.op, c.id, uint32_t(c.parent), c.index, c.kind, {}};
    if (c.text.len)
      command.text.assign(c.text.data, c.text.data + c.text.len);
    uint64_t dismissThrough = 0;
    if (c.op == 19) {
      if (c.text.len != 8)
        throw std::runtime_error("Invalid menu dismissal");
      dismissThrough = integer(c.text.data, 8);
      for (auto pending = commands.begin(); pending != commands.end();) {
        if (pending->id == c.id && pending->op == 18 &&
            pending->text.size() == 16 &&
            integer(pending->text.data() + 8, 8) <= dismissThrough)
          pending = commands.erase(pending);
        else
          ++pending;
      }
    }
    commands.push_back(std::move(command));

    schedule();
  }
  static std::shared_ptr<Menu> decode(const Command &c) {
    if (!c.id || c.index != 1 || c.kind > 1 || c.text.size() < 12)
      throw std::runtime_error("Invalid menu model");
    auto menu = std::make_shared<Menu>();
    menu->id = c.id;
    menu->scope = c.parent;
    menu->mode = c.kind;
    menu->revision = integer(c.text.data(), 8);
    uint32_t count = uint32_t(integer(c.text.data() + 8, 4));
    if (!menu->revision || count > 256)
      throw std::runtime_error("Invalid menu revision or size");
    size_t offset = 12;
    std::unordered_set<uint32_t> actions;
    for (uint32_t i = 0; i < count; ++i) {
      if (c.text.size() - offset < 20)
        throw std::runtime_error("Truncated menu model");
      auto *p = c.text.data() + offset;
      Record row{uint32_t(integer(p, 4)),
                 uint32_t(integer(p + 4, 4)),
                 uint32_t(integer(p + 8, 4)),
                 uint32_t(integer(p + 12, 4)),
                 {}};
      size_t length = size_t(integer(p + 16, 4));
      offset += 20;
      if (row.kind > 2 || row.depth > 8 || length > 256 ||
          length > c.text.size() - offset || (!i && row.depth) ||
          (i && row.depth > menu->records.back().depth &&
           (row.depth != menu->records.back().depth + 1 ||
            menu->records.back().kind != 2)) ||
          (c.kind == 1 && row.depth == 0 && row.kind != 2))
        throw std::runtime_error("Invalid menu hierarchy");
      if (row.kind == 1 ? (length || row.action || row.flags) : !length)
        throw std::runtime_error("Invalid menu item");
      if (row.kind == 0 &&
          (!row.action || row.action > 256 ||
           !actions.insert(row.action).second || (row.flags & ~7u) ||
           ((row.flags & 4) && !(row.flags & 2))))
        throw std::runtime_error("Invalid menu action");
      if (row.kind == 2 && (row.action || row.flags != 1))
        throw std::runtime_error("Invalid submenu");
      row.label = eidos_transfers::wide(c.text.data() + offset, length);
      for (wchar_t ch : row.label)
        if (ch < 32 || (ch >= 127 && ch <= 159) || ch == 0x2028 || ch == 0x2029)
          throw std::runtime_error("Invalid menu label");
      offset += length;
      menu->records.push_back(std::move(row));
    }
    if (offset != c.text.size())
      throw std::runtime_error("Trailing menu bytes");

    return menu;
  }
  bool eligible(uint32_t id) {
    if (host->owner && host->owner != GetForegroundWindow())
      return false;
    auto it = host->nodes.find(id);
    return it != host->nodes.end() &&
           eidos_focus::active(host, it->second.view) &&
           eidos_focus::enabled(host, it->second);
  }
  void fill(std::shared_ptr<Menu> const &menu) {
    using Items = winrt::Windows::Foundation::Collections::IVector<
        controls::MenuFlyoutItemBase>;
    std::vector<Items> levels(10, nullptr);
    if (!menu->mode)
      levels[0] = menu->popup.Items();
    for (auto &r : menu->records) {
      if (menu->mode && !r.depth) {
        controls::MenuBarItem item;
        item.Title(r.label);
        host->bar.Items().Append(item);
        levels[1] = item.Items();
      } else if (r.kind == 2) {
        controls::MenuFlyoutSubItem item;
        item.Text(r.label);
        levels[r.depth].Append(item);
        levels[r.depth + 1] = item.Items();
      } else if (r.kind == 1)
        levels[r.depth].Append(controls::MenuFlyoutSeparator{});
      else {
        controls::MenuFlyoutItem item{nullptr};
        if (r.flags & 2) {
          controls::ToggleMenuFlyoutItem toggle;
          toggle.IsChecked((r.flags & 4) != 0);
          item = toggle;
        } else
          item = controls::MenuFlyoutItem{};
        item.Text(r.label);
        item.IsEnabled((r.flags & 1) != 0);
        item.Click([weak = weak_from_this(), model = std::weak_ptr<Menu>(menu),
                    serial = menu->serial,
                    action = r.action](auto const &, auto const &) {
          auto self = weak.lock();
          auto m = model.lock();
          if (self && m && self->host && self->commands.size() < 128) {
            Command c{21, m->id, action, 0, 0, std::vector<uint8_t>(16)};
            memcpy(c.text.data(), &m->revision, 8);
            memcpy(c.text.data() + 8, &serial, 8);
            self->commands.push_back(std::move(c));
            self->schedule();
          }
        });
        levels[r.depth].Append(item);
      }
    }
  }
  void hide(Menu &m) {
    if (m.popup) {
      tracking = 0;
      auto popup = std::exchange(m.popup, nullptr);
      popup.Hide();
    }
    if (barId == m.id) {
      barId = 0;
      host->bar.Items().Clear();
      host->bar.Visibility(xaml::Visibility::Collapsed);
    }
  }
  void removeNode(uint32_t id) {
    for (auto &[key, m] : menus) {
      if (m->scope == id)
        hide(*m);
      else if (m->popup && m->anchor == id)
        m->popup.Hide();
    }
  }
  void close() {
    if (!host)
      return;
    for (auto &[id, m] : menus) {
      try {
        hide(*m);
      } catch (winrt::hresult_error const &) {
      }
    }
    host = nullptr;
    menus.clear();
    commands.clear();
  }
  void drain() {
    queued = false;
    while (host && !commands.empty()) {
      auto c = std::move(commands.front());
      commands.pop_front();
      auto it = menus.find(c.id);
      if (c.op == 17) {
        if (it == menus.end() && menus.size() >= 64)
          throw std::runtime_error("Native menu registration limit");
        auto menu = decode(c);
        if (it != menus.end()) {
          menu->actionSerial = it->second->actionSerial;
          hide(*it->second);
        }
        menus[c.id] = menu;
        if (menu->mode) {
          if (!host->bar || barId)
            report(c.id, menu->revision, 0, 0, 2);
          else {
            barId = c.id;
            fill(menu);
            host->bar.Visibility(xaml::Visibility::Visible);
            report(c.id, menu->revision, 0, 0, 1);
          }
        }
        continue;
      }
      if (it == menus.end())
        continue;
      auto m = it->second;
      if (c.op == 20) {
        hide(*m);
        menus.erase(it);
        continue;
      }
      if (c.op == 19) {
        uint64_t through = integer(c.text.data(), 8);
        if (!m->mode && m->serial <= through) {
          hide(*m);
          report(c.id, m->revision, through, 0, 0);
        }
        continue;
      }
      if (c.text.size() != 16)
        throw std::runtime_error("Invalid menu event");
      auto revision = integer(c.text.data(), 8),
           serial = integer(c.text.data() + 8, 8);
      if (revision != m->revision)
        continue;
      if (c.op == 21 || c.op == 22) {
        if (m->mode ? barId != c.id : (!m->popup || serial != m->serial))
          continue;
        bool stale =
            std::any_of(commands.begin(), commands.end(), [&](auto &p) {
              return p.id == c.id && p.op <= 20 &&
                     (p.op != 19 || serial <= integer(p.text.data(), 8));
            });
        if (stale)
          continue;
        bool selected = c.op == 21 && eligible(m->scope) &&
                        (m->mode || eligible(m->anchor));
        if (!m->mode)
          hide(*m);
        if (selected)
          report(c.id, revision, m->mode ? ++m->actionSerial : serial, 1,
                 c.parent);
        else if (!m->mode)
          report(c.id, revision, serial, 0, 0);
        continue;
      }
      if (c.op != 18 || c.index != 1 || !serial)
        throw std::runtime_error("Invalid menu presentation");
      if (m->mode) {
        report(c.id, revision, serial, 0, 2);
        continue;
      }
      hide(*m);
      if (tracking) {
        report(c.id, revision, serial, 0, 4);
        continue;
      }
      if (!eligible(c.parent) || !eligible(m->scope)) {
        report(c.id, revision, serial, 0, 3);
        continue;
      }
      m->anchor = c.parent;
      m->serial = serial;
      m->popup = controls::MenuFlyout{};
      fill(m);
      m->popup.Closed([weak = weak_from_this(), id = c.id, revision,
                       serial](auto const &, auto const &) {
        if (auto self = weak.lock(); self && self->host) {
          Command close{22, id, 0, 0, 0, std::vector<uint8_t>(16)};
          memcpy(close.text.data(), &revision, 8);
          memcpy(close.text.data() + 8, &serial, 8);
          self->commands.push_back(std::move(close));
          self->schedule();
        }
      });
      tracking = c.id;
      try {
        m->popup.ShowAt(host->nodes.at(c.parent).view);
      } catch (winrt::hresult_error const &) {
        hide(*m);
        report(c.id, revision, serial, 0, 5);
        continue;
      }
      report(c.id, revision, serial, 0, 1);
    }
  }
};
} // namespace eidos_menus
