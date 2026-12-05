#pragma once
namespace eidos_menus {
struct Record { uint32_t kind, action, depth, flags; std::wstring label; };
struct Menu {
  uint32_t id, scope, mode, anchor = 0;
  uint64_t revision, serial = 0, actionSerial = 0;
  HMENU native = nullptr;
  bool installed = false;
  std::vector<Record> records;
  ~Menu() { if (native) DestroyMenu(native); }
};
struct Command { uint32_t op, id, parent, index, kind; std::vector<uint8_t> text; };
struct Coordinator : std::enable_shared_from_this<Coordinator> {
  EidosHost *host;
  std::map<uint32_t, std::shared_ptr<Menu>> menus;
  std::deque<Command> commands;
  bool queued = false, draining = false, tracking = false, barTracking = false;
  uint32_t trackingId = 0, barId = 0;
  std::unique_ptr<EidosPresentationLease> barLease;
  explicit Coordinator(EidosHost *value) : host(value) {}
  static uint64_t integer(const uint8_t *p, unsigned n) {
    uint64_t v = 0; for (unsigned i = 0; i < n; ++i) v |= uint64_t(p[i]) << (8 * i); return v;
  }
  void report(uint32_t id, uint64_t revision, uint64_t serial, uint32_t event, uint32_t value) {
    if (!host) return;
    uint8_t bytes[32]{};
    auto put = [&](unsigned offset, uint64_t number, unsigned width) {
      for (unsigned i = 0; i < width; ++i) bytes[offset + i] = uint8_t(number >> (8 * i));
    };
    put(0, 1, 4); put(4, id, 4); put(8, revision, 8); put(16, serial, 8); put(24, event, 4); put(28, value, 4);
    EidosUi *app = host->app;
    int ok = eidos_ui_menu(app, {bytes, sizeof bytes});
    if (host) { check(host->app, ok); host->schedule(); }
  }
  void schedule() {
    if (!host || queued || commands.empty()) return;
    queued = PostMessageW(host->root, WM_APP + 5, host->wakeToken.generation, 0) != FALSE;
    if (!queued) throw std::runtime_error("Cannot schedule native menu");
  }
  void capture(const EidosCommand &c) {
    if (c.text.len > 65536 || (c.text.len && !c.text.data) || commands.size() >= 128)
      throw std::runtime_error("Invalid native menu command");
    Command command{c.op, c.id, c.parent, c.index, c.kind, {}};
    if (c.text.len) command.text.assign(c.text.data, c.text.data + c.text.len);
    if (tracking && c.op == 18 && trackingId != c.id) command.kind = 2;
    uint64_t dismissThrough=0;
    if(c.op==19) {
      if(c.text.len!=8) throw std::runtime_error("Invalid menu dismissal");
      dismissThrough=integer(c.text.data,8);
      for(auto pending=commands.begin();pending!=commands.end();) {
        if(pending->id==c.id && pending->op==18 && pending->text.size()==16 && integer(pending->text.data()+8,8)<=dismissThrough)
          pending=commands.erase(pending);
        else ++pending;
      }
    }
    commands.push_back(std::move(command));
    auto current=menus.find(c.id);
    bool dismissCurrent=c.op!=19 || (current!=menus.end() && current->second->serial<=dismissThrough);
    if ((tracking && trackingId == c.id && dismissCurrent) || (barTracking && barId == c.id && c.op != 18 && c.op != 19)) EndMenu();
    schedule();
  }
  static std::shared_ptr<Menu> decode(const Command &c) {
    if (!c.id || c.index != 1 || c.kind > 1 || c.text.size() < 12) throw std::runtime_error("Invalid menu model");
    auto menu = std::make_shared<Menu>(); menu->id = c.id; menu->scope = c.parent; menu->mode = c.kind;
    menu->revision = integer(c.text.data(), 8);
    uint32_t count = uint32_t(integer(c.text.data() + 8, 4));
    if (!menu->revision || count > 256) throw std::runtime_error("Invalid menu revision or size");
    size_t offset = 12; std::unordered_set<uint32_t> actions;
    for (uint32_t i = 0; i < count; ++i) {
      if (c.text.size() - offset < 20) throw std::runtime_error("Truncated menu model");
      auto *p = c.text.data() + offset;
      Record row{uint32_t(integer(p,4)),uint32_t(integer(p+4,4)),uint32_t(integer(p+8,4)),uint32_t(integer(p+12,4)),{}};
      size_t length = size_t(integer(p+16,4)); offset += 20;
      if (row.kind > 2 || row.depth > 8 || length > 256 || length > c.text.size() - offset ||
          (!i && row.depth) || (i && row.depth > menu->records.back().depth &&
          (row.depth != menu->records.back().depth + 1 || menu->records.back().kind != 2)) ||
          (c.kind == 1 && row.depth == 0 && row.kind != 2)) throw std::runtime_error("Invalid menu hierarchy");
      if (row.kind == 1 ? (length || row.action || row.flags) : !length) throw std::runtime_error("Invalid menu item");
      if (row.kind == 0 && (!row.action || row.action > 256 || !actions.insert(row.action).second || (row.flags & ~7u) || ((row.flags & 4) && !(row.flags & 2)))) throw std::runtime_error("Invalid menu action");
      if (row.kind == 2 && (row.action || row.flags != 1)) throw std::runtime_error("Invalid submenu");
      if (!EidosServices::decode({c.text.data()+offset,length},256,row.label)) throw std::runtime_error("Invalid menu label");
      for (wchar_t ch : row.label) if (ch < 32 || (ch >= 127 && ch <= 159) || ch == 0x2028 || ch == 0x2029) throw std::runtime_error("Invalid menu label");
      offset += length; menu->records.push_back(std::move(row));
    }
    if (offset != c.text.size()) throw std::runtime_error("Trailing menu bytes");
    menu->native = c.kind ? CreateMenu() : CreatePopupMenu();
    if (!menu->native) throw std::runtime_error("Cannot allocate menu");
    HMENU levels[10]{}; levels[0] = menu->native;
    for (auto &row : menu->records) {
      std::wstring literal; for (wchar_t ch : row.label) { literal += ch; if (ch == L'&') literal += ch; }
      MENUITEMINFOW item{}; item.cbSize = sizeof item;
      item.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_DATA;
      item.fType = row.kind == 1 ? MFT_SEPARATOR : MFT_STRING;
      item.fState = (row.flags & 1) ? MFS_ENABLED : MFS_DISABLED;
      if (row.flags & 4) item.fState |= MFS_CHECKED;
      item.wID = row.action; item.dwItemData = row.action;
      if (row.kind != 1) { item.fMask |= MIIM_STRING; item.dwTypeData = literal.data(); }
      if (row.kind == 2) { item.fMask |= MIIM_SUBMENU; item.hSubMenu = CreatePopupMenu(); levels[row.depth + 1] = item.hSubMenu; }
      MENUINFO info{}; info.cbSize = sizeof info; info.fMask = MIM_STYLE | MIM_MENUDATA; info.dwStyle = MNS_NOTIFYBYPOS; info.dwMenuData = reinterpret_cast<ULONG_PTR>(menu.get());
      SetMenuInfo(levels[row.depth], &info);
      if (!InsertMenuItemW(levels[row.depth], UINT(-1), TRUE, &item)) throw std::runtime_error("Cannot populate menu");
    }
    return menu;
  }
  bool eligible(const Menu &menu) {
    if(!host || host->stopped || (menu.mode && !menu.installed)) return false;
    HWND top=GetAncestor(host->root,GA_ROOT);
    if(GetForegroundWindow()!=top || GetActiveWindow()!=top) return false;
    auto scope=host->nodes.find(menu.scope);
    if(scope==host->nodes.end()) return false;
    for(HWND view=scope->second.view;view;view=GetParent(view)) {
      if(!IsWindowVisible(view) || !IsWindowEnabled(view)) return false;
      if(view==top) break;
    }
    for(auto *node=&scope->second;node;) {
      if((node->appearance.mask&128) && !node->appearance.enabled) return false;
      if(node->parent<0) break;
      auto parent=host->nodes.find(uint32_t(node->parent));
      if(parent==host->nodes.end()) return false;
      node=&parent->second;
    }
    return true;
  }
  void selected(HMENU native, unsigned position) {
    MENUINFO info{}; info.cbSize = sizeof info; info.fMask = MIM_MENUDATA;
    MENUITEMINFOW item{}; item.cbSize = sizeof item; item.fMask = MIIM_DATA;
    if (!GetMenuInfo(native,&info) || !GetMenuItemInfoW(native,position,TRUE,&item)) return;
    std::shared_ptr<Menu> menu;
    for(auto &entry:menus) if(reinterpret_cast<ULONG_PTR>(entry.second.get())==info.dwMenuData) { menu=entry.second; break; }
    if (!menu || !menu->mode || !item.dwItemData || commands.size() >= 128) return;
    Command action{24, menu->id, uint32_t(item.dwItemData), 1, 0, std::vector<uint8_t>(8)};
    for (unsigned i=0;i<8;++i) action.text[i]=uint8_t(menu->revision>>(i*8));
    commands.push_back(std::move(action)); schedule();
  }
  void removeNode(uint32_t id) {
    if(tracking) { auto it=menus.find(trackingId); if(it!=menus.end() && it->second->anchor==id) EndMenu(); }
  }
  void barLoop(bool entering) {
    barTracking=entering;
    if(entering && host) {
      barLease=std::make_unique<EidosPresentationLease>(GetAncestor(host->root,GA_ROOT));
      if(!barLease->acquired) EndMenu();
    } else { barLease.reset(); schedule(); }
  }
  void close() {
    if (!host) return;
    if (tracking || barTracking) EndMenu();
    barLease.reset();
    if (barId && !host->embedded) { SetMenu(host->root,nullptr); DrawMenuBar(host->root); }
    host = nullptr; commands.clear(); menus.clear();
  }
  void drain() {
    queued = false;
    if (!host || draining || barTracking) return;
    if (host->applying || host->settling || host->pumping) return;
    auto keep = shared_from_this(); draining = true;
    struct Reset { bool &value; ~Reset() { value = false; } } reset{draining};
    while (host && !commands.empty()) {
      Command c = std::move(commands.front()); commands.pop_front();
      auto it = menus.find(c.id);
      if (c.op == 17) {
        if (it == menus.end() && menus.size() >= 64) throw std::runtime_error("Native menu registration limit");
        auto menu = decode(c);
        if (it != menus.end()) menu->actionSerial = it->second->actionSerial;
        if (it != menus.end() && it->second->mode && barId == c.id) { SetMenu(host->root,nullptr); barId=0; }
        menus[c.id] = menu;
        if (menu->mode) {
          if (host->embedded || (barId && barId != c.id)) report(c.id,menu->revision,0,0,2);
          else if(!SetMenu(host->root,menu->native)) report(c.id,menu->revision,0,0,5);
          else { menu->installed=true; barId=c.id; DrawMenuBar(host->root); host->layout(); report(c.id,menu->revision,0,0,1); }
        }
        continue;
      }
      if (it == menus.end()) continue;
      auto menu = it->second;
      if (c.op == 20) {
        if (c.text.size()) throw std::runtime_error("Invalid menu removal");
        if (barId == c.id) { SetMenu(host->root,nullptr); DrawMenuBar(host->root); barId=0; }
        menus.erase(it); continue;
      }
      if (c.op == 19) {
        if(c.text.size()!=8) throw std::runtime_error("Invalid menu dismissal");
        if(menu->serial<=integer(c.text.data(),8)) report(c.id,menu->revision,integer(c.text.data(),8),0,0);
        continue;
      }
      if (c.op == 24) {
        if (c.text.size()!=8 || integer(c.text.data(),8)!=menu->revision) continue;
        bool enabled=false; for (auto &r:menu->records) if (r.action==c.parent && (r.flags&1)) enabled=true;
        if (enabled && eligible(*menu)) report(menu->id,menu->revision,++menu->actionSerial,1,c.parent);
        continue;
      }
      if (c.op != 18 || c.index != 1 || c.text.size()!=16) throw std::runtime_error("Invalid menu presentation");
      uint64_t revision=integer(c.text.data(),8), serial=integer(c.text.data()+8,8);
      if (revision!=menu->revision || !serial) continue;
      menu->serial=serial; menu->anchor=c.parent;
      if (c.kind == 2) { report(c.id,revision,serial,0,4); continue; }
      auto node=host->nodes.find(c.parent);
      HWND top=GetAncestor(host->root,GA_ROOT);
      if (menu->mode) { report(c.id,revision,serial,0,2); continue; }
      if (node==host->nodes.end() || !IsWindowVisible(node->second.view) || !IsWindowEnabled(node->second.view) || GetForegroundWindow()!=top || GetActiveWindow()!=top) { report(c.id,revision,serial,0,3); continue; }
      EidosPresentationLease lease(top);
      if (!lease.acquired) { report(c.id,revision,serial,0,4); continue; }
      RECT rect{}; GetWindowRect(node->second.view,&rect);
      tracking=true; trackingId=c.id;
      report(c.id,revision,serial,0,1);
      UINT action=host ? TrackPopupMenuEx(menu->native,TPM_RETURNCMD|TPM_NONOTIFY,rect.left,rect.bottom,top,nullptr) : 0;
      tracking=false; trackingId=0; lease.release();
      bool stale=false; for (auto &pending:commands) if (pending.id==c.id && pending.op!=24 && (pending.op!=19 || (pending.text.size()==8 && serial<=integer(pending.text.data(),8)))) stale=true;
      if (host) { bool accepted=!stale && action && eligible(*menu); report(c.id,revision,serial,accepted?1:0,accepted?action:0); }
    }
    draining=false;
  }
};
}
