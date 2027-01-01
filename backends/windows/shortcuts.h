#pragma once
#include "focus.h"
#include <winrt/Windows.UI.Core.h>
#include <unordered_set>
namespace eidos_shortcuts {
using eidos_focus::Object;
struct Binding {
  uint32_t id, scope, kind, key, modifiers, enabled, editing;
  uint64_t revision;
};

struct Coordinator : std::enable_shared_from_this<Coordinator> {
  EidosHost *host;
  std::shared_ptr<eidos_focus::Observation> focus;
  std::map<uint32_t, Binding> bindings;
  struct Subscription {
    Object editor;
    std::function<void()> detach;
  };
  std::unordered_map<uint32_t, Subscription> subscriptions;
  void compositionStarted(uint32_t id);
  EidosHost::Node *current(uint32_t id, Object const &sender) {
    if (!host || host->stopped) return nullptr;
    auto it = subscriptions.find(id);
    if (it == subscriptions.end() || it->second.editor != sender) return nullptr;
    auto node = host->nodes.find(id);
    if (node == host->nodes.end()) return nullptr;
    return &node->second;
  }
  CompositionTracker &composition;
  uint64_t epoch = 0;
  size_t pending = 0;
  Coordinator(EidosHost *h, std::shared_ptr<eidos_focus::Observation> f)
      : host(h), focus(std::move(f)), composition(focus->composition) {}
  void finishComposition(uint32_t id, bool returnDown) {
    auto ticket = composition.end(id, returnDown);
    ++epoch;
    // A commit can remove the marked range without changing the text.
    if (host) host->defer([weak = weak_from_this(), id, ticket](EidosHost &h) {
      auto owner = weak.lock();
      if (!owner || owner->host != &h || !owner->composition.settle(id, ticket)) return;
      auto it = h.nodes.find(id);
      if (it == h.nodes.end()) return;
      auto &node = it->second;
      if (node.kind != EIDOS_UI_INPUT && node.kind != EIDOS_UI_SEARCH_FIELD) return;
      if (node.observeComposition &&
          (node.disabled || !eidos_focus::active(&h, node.view))) return;
      auto text = winrt::to_string(node.kind == EIDOS_UI_INPUT
          ? node.view.as<controls::TextBox>().Text()
          : node.view.as<controls::AutoSuggestBox>().Text());
      h.check(eidos_ui_event(h.app, id, EIDOS_TEXT_EDIT,
               {reinterpret_cast<const uint8_t *>(text.data()), text.size()}, 2));
      h.flush();
    });
  }
  template <class Editor> void track(uint32_t id, Editor editor) {
    auto start = editor.TextCompositionStarted(
        [weak = weak_from_this(), id](auto const &sender, auto const &) {
          if (auto self = weak.lock()) {
            auto editorView = sender.template try_as<Object>();
            auto node = self->current(id, editorView);
            if (!node) return;
            if (node->observeComposition &&
                (self->host->applying || node->disabled ||
                 !eidos_focus::active(self->host, editorView))) return;
            self->composition.begin(id);
            // A queued selection must not outlive a new IME session.
            if (self->focus->selectAll)
              self->focus->request = 0;
            ++self->epoch;
            // Dispatch last. A listener can synchronously remove this field.
            if (node->observeComposition) self->compositionStarted(id);
          }
        });
    auto end = editor.TextCompositionEnded(
        [weak = weak_from_this(), id](auto const &sender, auto const &) {
          if (auto self = weak.lock()) {
            auto editorView = sender.template try_as<Object>();
            auto node = self->current(id, editorView);
            if (!node || (node->observeComposition &&
                          !self->composition.blockCommand(id))) return;
            self->finishComposition(id, (GetKeyState(VK_RETURN) & 0x8000) != 0);
          }
        });
    subscriptions.insert_or_assign(id, Subscription{editor, [editor, start, end] {
      editor.TextCompositionStarted(start);
      editor.TextCompositionEnded(end);
    }});
  }
  void attach(EidosHost::Node &node) {
    if (auto editor = node.view.try_as<controls::TextBox>())
      track(node.id, editor);
    else if (auto search = node.view.try_as<controls::AutoSuggestBox>()) {
      // AutoSuggestBox owns a TextBox inside its control template.
      search.GotFocus([weak = weak_from_this(), id = node.id](auto const &sender,
                                                            auto const &args) {
        auto self = weak.lock();
        if (!self || !self->host) return;
        auto it = self->host->nodes.find(id);
        if (it == self->host->nodes.end() || it->second.view != sender) return;
        if (auto box = args.OriginalSource().template try_as<controls::TextBox>()) {
          if (auto prior = self->subscriptions.find(id); prior != self->subscriptions.end()) {
            if (it->second.observeComposition && prior->second.editor == box) return;
            prior->second.detach();
          }
          // A template replacement may detach the old editor without an end
          // notification. Settle from the retained search control unless a
          // new composition or edit supersedes the pending read.
          if (it->second.observeComposition && self->composition.protectDraft(id))
            self->finishComposition(id, false);
          else
            self->composition.remove(id);
          self->track(id, box);
        }
      });
    } else if (auto rich = node.view.try_as<controls::RichEditBox>())
      track(node.id, rich);
  }
  struct Context {
    uint32_t owner = 0, state = 0;
    std::vector<uint32_t> scopes;
  };
  Context context(Object const &origin) {
    if (!host || !origin ||
        (host->owner && host->owner != GetForegroundWindow()) ||
        !eidos_focus::active(host, origin))
      return {};
    auto node = focus->owner(origin);
    if (!node || composition.blockCommand(node->id) ||
        !eidos_focus::enabled(host, *node))
      return {};
    Context result{node->id, EIDOS_KEYBOARD_NAVIGATION, {}};
    if (node->selectableText || node->kind == EIDOS_UI_SECURE_INPUT ||
        (node->kind != EIDOS_UI_EXTENSION && subscriptions.count(node->id)))
      result.state = EIDOS_KEYBOARD_TEXT_INPUT;
    else if (node->kind == EIDOS_UI_EXTENSION) {
      if (!node->native.keyboard_state)
        return {};
      result.state = node->native.keyboard_state(node->native.state);
      if (!host || result.state == EIDOS_KEYBOARD_UNKNOWN ||
          result.state >= EIDOS_KEYBOARD_COMPOSING)
        return {};
      node = focus->owner(origin);
      if (!node || node->id != result.owner)
        return {};
    }
    while (node) {
      result.scopes.push_back(node->id);
      if (node->parent < 0)
        break;
      auto it = host->nodes.find(uint32_t(node->parent));
      if (it == host->nodes.end())
        return {};
      node = &it->second;
    }
    return result;
  }
  static uint64_t integer(const uint8_t *p, unsigned n) {
    uint64_t value = 0;
    for (unsigned i = 0; i < n; ++i)
      value |= uint64_t(p[i]) << (8 * i);
    return value;
  }
  Binding winner(const Context &context, uint32_t kind, uint32_t key,
                 uint32_t modifiers) {
    for (uint32_t scope : context.scopes)
      for (const auto &entry : bindings) {
        const Binding &b = entry.second;
        if (b.scope == scope && b.kind == kind && b.key == key &&
            b.modifiers == modifiers && b.enabled &&
            (b.editing || context.state != EIDOS_KEYBOARD_TEXT_INPUT))
          return b;
      }
    return {};
  }
  void capture(const EidosCommand &command) {
    if (!command.id)
      throw std::runtime_error("invalid shortcut registration");
    if (command.op == EIDOS_SHORTCUT_REMOVE) {
      if (command.text.len || command.label.len)
        throw std::runtime_error("invalid shortcut removal");
      bindings.erase(command.id);

      return;
    }
    if (command.index != 1 || command.parent < 0 || command.text.len != 28 ||
        !command.text.data || !command.label.data || !command.label.len ||
        command.label.len > 256)
      throw std::runtime_error("invalid shortcut payload");
    int count =
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                            reinterpret_cast<const char *>(command.label.data),
                            static_cast<int>(command.label.len), nullptr, 0);
    if (!count)
      throw std::runtime_error("invalid shortcut label");
    std::wstring label(count, 0);
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                        reinterpret_cast<const char *>(command.label.data),
                        static_cast<int>(command.label.len), label.data(),
                        count);
    for (wchar_t c : label)
      if (c < 32 || (c >= 127 && c <= 159) || c == 0x2028 || c == 0x2029)
        throw std::runtime_error("invalid shortcut label");
    const uint8_t *p = command.text.data;
    Binding b{command.id,
              static_cast<uint32_t>(command.parent),
              static_cast<uint32_t>(integer(p + 8, 4)),
              static_cast<uint32_t>(integer(p + 12, 4)),
              static_cast<uint32_t>(integer(p + 16, 4)),
              static_cast<uint32_t>(integer(p + 20, 4)),
              static_cast<uint32_t>(integer(p + 24, 4)),
              integer(p, 8)};
    bool character =
        b.kind == 0 &&
        (b.key >= 32 && b.key <= 126 && !(b.key >= 'A' && b.key <= 'Z')) &&
        (b.modifiers == 1 || b.modifiers == 2);
    if (!b.revision || b.enabled > 1 || b.editing > 1 ||
        (!character && !(b.kind == 1 && !b.key && !b.modifiers)) ||
        (!bindings.count(b.id) && bindings.size() >= 1024))
      throw std::runtime_error("invalid shortcut descriptor");
    bindings[b.id] = b;
  }
  void removeNode(uint32_t id) {
    if (auto it = subscriptions.find(id); it != subscriptions.end()) {
      it->second.detach();
      subscriptions.erase(it);
    }
    composition.remove(id);
    for (auto it = bindings.begin(); it != bindings.end();) {
      if (it->second.scope == id)
        it = bindings.erase(it);
      else
        ++it;
    }
  }

  EidosHost::Node *backTarget() {
    EidosHost::Node *best = nullptr;
    int deepest = -1;
    for (auto &[id, node] : host->nodes) {
      if (!node.navigationBack || !node.view.IsLoaded() ||
          !node.view.as<controls::Primitives::ButtonBase>().IsEnabled()) continue;
      auto *ancestor = &node;
      int depth = 0;
      while (!ancestor->disabled && ancestor->mounted().Visibility() == xaml::Visibility::Visible) {
        if (ancestor->parent < 0) {
          if (depth > deepest) { best = &node; deepest = depth; }
          break;
        }
        ancestor = &host->nodes.at(ancestor->parent);
        ++depth;
      }
    }
    return best;
  }
  void invoke(xaml::Input::KeyRoutedEventArgs const &args) {
    if (!host || host->applying || pending >= 64 ||
        args.Handled())
      return;
    BYTE keys[256];
    if (!GetKeyboardState(keys))
      return;
    if (!(keys[VK_RETURN] & 128)) composition.releaseReturn();
    if (uint32_t(args.Key()) == VK_ESCAPE) {
      auto node = focus->owner(eidos_focus::focused(host));
      if (node && composition.blockCommand(node->id)) return;
    }
    if (host->modal && (uint32_t(args.Key()) == VK_ESCAPE ||
        (uint32_t(args.Key()) == VK_LEFT && (keys[VK_MENU] & 128)))) {
      args.Handled(true);
      host->overlayEvent(host->modal, EIDOS_DISMISS_OVERLAY);
      return;
    }
    if (uint32_t(args.Key()) == VK_LEFT && (keys[VK_MENU] & 128) &&
        !((keys[VK_CONTROL] | keys[VK_SHIFT] | keys[VK_LWIN] | keys[VK_RWIN]) & 128)) {
      if (auto target = backTarget()) {
        args.Handled(true);
        host->defer([weak = weak_from_this(), id = target->id](EidosHost &h) {
          auto self = weak.lock();
          if (!self || !self->host) return;
          auto current = self->backTarget();
          if (!current || current->id != id) return;
          h.check(eidos_ui_event(h.app, id, EIDOS_CLICK, {}, false));
          if (self->host) h.flush();
        });
      }
      return;
    }
    if (!((keys[VK_MENU] | keys[VK_CONTROL] | keys[VK_SHIFT] |
           keys[VK_LWIN] | keys[VK_RWIN]) & 128)) {
      auto code = uint32_t(args.Key());
      uint8_t direction = code == VK_UP ? 1 : code == VK_DOWN ? 2 :
                          code == VK_LEFT ? 4 : code == VK_RIGHT ? 8 : 0;
      if (direction) {
        auto origin = eidos_focus::focused(host);
        auto current = context(origin);
        auto it = host->nodes.find(current.owner);
        if (!current.owner || it == host->nodes.end() ||
            !(it->second.navigationKeys & direction)) return;
        args.Handled(true);
        ++pending;
        host->defer([weak = weak_from_this(), origin, id = current.owner,
                     direction, when = epoch](EidosHost &h) {
          auto self = weak.lock();
          if (!self || !self->host) return;
          --self->pending;
          if (when != self->epoch || eidos_focus::focused(&h) != origin ||
              self->context(origin).owner != id) return;
          h.check(eidos_ui_event(h.app, id, EIDOS_NAVIGATION_KEY, {}, direction));
          if (self->host) h.flush();
        });
        return;
      }
    }
    if (bindings.empty()) return;
    if ((keys[VK_MENU] | keys[VK_LWIN] | keys[VK_RWIN] | keys[VK_RMENU]) & 128)
      return;
    bool ctrl = keys[VK_CONTROL] & 128, shift = keys[VK_SHIFT] & 128;
    uint32_t code = uint32_t(args.Key()), kind = 0, key = 0, modifiers = 0;
    if (code == VK_ESCAPE && !ctrl && !shift)
      kind = 1;
    else {
      if (!ctrl)
        return;
      keys[VK_CONTROL] = keys[VK_LCONTROL] = keys[VK_RCONTROL] = 0;
      keys[VK_SHIFT] = keys[VK_LSHIFT] = keys[VK_RSHIFT] = keys[VK_CAPITAL] = 0;
      wchar_t text[8]{};
      if (ToUnicodeEx(code, args.KeyStatus().ScanCode, keys, text, 8, 4,
                      GetKeyboardLayout(0)) != 1)
        return;
      key = text[0];
      if (key >= 'A' && key <= 'Z')
        key += 'a' - 'A';
      modifiers = shift ? 2 : 1;
    }
    auto origin = eidos_focus::focused(host);
    auto current = context(origin);
    auto binding = winner(current, kind, key, modifiers);
    if (!host || !binding.id)
      return;
    args.Handled(true);
    ++pending;
    host->defer([weak = weak_from_this(), origin, binding,
                 owner = current.owner, when = epoch](EidosHost &h) {
      auto self = weak.lock();
      if (!self || !self->host)
        return;
      --self->pending;
      if (when != self->epoch || eidos_focus::focused(&h) != origin)
        return;
      auto context = self->context(origin);
      if (!self->host || context.owner != owner || when != self->epoch)
        return;
      auto selected =
          self->winner(context, binding.kind, binding.key, binding.modifiers);
      if (selected.id != binding.id || selected.revision != binding.revision)
        return;
      uint8_t bytes[16] = {1};
      memcpy(bytes + 4, &selected.id, 4);
      memcpy(bytes + 8, &selected.revision, 8);
      h.check(eidos_ui_shortcut(h.app, {bytes, sizeof bytes}));
      if (self->host)
        h.flush();
    });
  }
  void close() {
    host = nullptr;
    for (auto &[id, subscription] : subscriptions)
      subscription.detach();
    subscriptions.clear();
    bindings.clear();
  }
};
} // namespace eidos_shortcuts
