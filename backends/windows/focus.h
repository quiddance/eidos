#pragma once
#include "runtime.h"
#include "composition.h"
#include "focus_visibility.h"
#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Interop.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

namespace eidos_focus {
using Object = xaml::DependencyObject;
inline Object focused(EidosHost *host) {
  if (!host || host->stopped || !host->root.XamlRoot())
    return nullptr;
  return xaml::Input::FocusManager::GetFocusedElement(host->root.XamlRoot())
      .try_as<Object>();
}
inline Object parent(Object const &view) {
  return xaml::Media::VisualTreeHelper::GetParent(view);
}
inline bool active(EidosHost *host, Object view) {
  if (!host || host->stopped || !host->root.IsLoaded())
    return false;
  for (; view; view = parent(view)) {
    if (auto element = view.try_as<xaml::UIElement>();
        element && element.Visibility() != xaml::Visibility::Visible)
      return false;
    if (auto control = view.try_as<controls::Control>();
        control && !control.IsEnabled())
      return false;
    if (view == host->root)
      return true;
  }
  return false;
}
inline bool foregroundHost(EidosHost *host) noexcept {
  try {
    if (!host || host->stopped || !host->root.IsLoaded())
      return false;
    auto tree = host->root.XamlRoot();
    if (!tree)
      return false;
    auto island = tree.ContentIslandEnvironment();
    if (!island)
      return false;
    HWND window =
        winrt::Microsoft::UI::GetWindowFromWindowId(island.AppWindowId());
    HWND top = window ? GetAncestor(window, GA_ROOT) : nullptr;
    if (!top)
      return false;
    return canRequestFocus(
        tree.IsHostVisible(), IsWindowVisible(window) && IsWindowVisible(top),
        IsIconic(top), reinterpret_cast<uintptr_t>(top),
        reinterpret_cast<uintptr_t>(GetForegroundWindow()),
        reinterpret_cast<uintptr_t>(host->owner));
  } catch (...) {
    // The island can disappear during detach. Never fall back to activation.
    return false;
  }
}
inline bool enabled(EidosHost *host, EidosHost::Node const &node) {
  for (auto *n = &node; n;) {
    if (host->modal && n->parent == 0 && n->id != host->modal && n->overlayKind != 4)
      return false;
    if ((n->appearance.mask & 128) && !n->appearance.enabled)
      return false;
    if (n->parent < 0)
      return true;
    auto it = host->nodes.find(uint32_t(n->parent));
    if (it == host->nodes.end())
      return false;
    n = &it->second;
  }
  return false;
}
struct Observation : std::enable_shared_from_this<Observation> {
  EidosHost *host;
  // Use COM identity so descendants inside a control template resolve in
  // O(depth).
  std::unordered_map<Object, uint32_t> owners;
  EidosHost::Node *owner(Object view) const {
    for (; view && view != host->root; view = parent(view)) {
      auto it = owners.find(view);
      if (it == owners.end())
        continue;
      auto node = host->nodes.find(it->second);
      return node == host->nodes.end() ? nullptr : &node->second;
    }
    return nullptr;
  }
  uint32_t request = 0, last = UINT32_MAX;
  bool queued = false, observing = false, selectAll = false;
  CompositionTracker composition;
  explicit Observation(EidosHost *h) : host(h) {}
  static bool ownerKind(uint32_t kind) {
    return kind != EIDOS_UI_COLUMN && kind != EIDOS_UI_ROW &&
           kind != EIDOS_UI_STACK && kind != EIDOS_UI_SCROLL &&
           kind != EIDOS_UI_VIRTUAL_LIST && kind != EIDOS_UI_OTP_DISPLAY;
  }
  void cancelPending(uint32_t id) {
    if (request && request == id) {
      request = 0;
      selectAll = false;
    }
  }
  void cancelWithin(uint32_t id) {
    auto within = [&](uint32_t target) {
      for (auto it = host->nodes.find(target); it != host->nodes.end();) {
        if (it->first == id)
          return true;
        if (it->second.parent < 0)
          break;
        it = host->nodes.find(uint32_t(it->second.parent));
      }
      return false;
    };
    if (request && within(request))
      request = 0;
    // Collapsing a focused control may never produce TextCompositionEnded.
    composition.cancelWhere(within);
  }
  bool composing(uint32_t id) const {
    auto current = owner(focused(host));
    return composition.blockCommand(id) ||
           (current && composition.blockCommand(current->id));
  }
  // AutoSuggestBox exposes its editor through the current control template.
  // Resolve it only on demand, never retain it across a template change.
  static controls::TextBox editor(Object const &view) {
    if (auto box = view.try_as<controls::TextBox>())
      return box;
    using Tree = xaml::Media::VisualTreeHelper;
    for (int i = 0, count = Tree::GetChildrenCount(view); i < count; ++i)
      if (auto box = editor(Tree::GetChild(view, i)))
        return box;
    return nullptr;
  }
  void select(EidosHost::Node const &node) {
    auto id = node.id;
    if ((node.kind != EIDOS_UI_INPUT && node.kind != EIDOS_UI_SEARCH_FIELD) ||
        composing(id))
      return;
    auto view = node.view;
    if (auto search = view.try_as<controls::AutoSuggestBox>())
      search.ApplyTemplate();
    auto box = editor(view);
    if (!box || !active(host, box) || composing(id) || !foregroundHost(host))
      return;
    if (focused(host) != box)
      box.Focus(xaml::FocusState::Programmatic);
    // Focus handlers can tear down the surface or redirect focus.
    if (host && focused(host) == box && active(host, box) && !composing(id)) {
      auto current = owner(box);
      if (current && current->id == id && enabled(host, *current) &&
          foregroundHost(host))
        box.SelectAll();
    }
  }
  void capture(EidosCommand const &c) {
    if (c.op == EIDOS_REQUEST_FOCUS) {
      selectAll = c.index == 1;
      request = selectAll && composing(c.id) ? 0 : c.id;
    }
    observing = true;
    schedule();
  }
  void schedule() {
    if (!host || !observing || queued)
      return;
    queued = true;
    host->defer([weak = weak_from_this()](EidosHost &h) {
      auto self = weak.lock();
      if (!self || !self->host)
        return;
      self->queued = false;
      if (self->request && h.root.IsLoaded()) {
        auto it = h.nodes.find(std::exchange(self->request, 0));
        if (it != h.nodes.end()) {
          auto &node = it->second;
          if (ownerKind(node.kind) && active(&h, node.view) &&
              enabled(&h, node) && foregroundHost(&h)) {
            if (self->selectAll)
              self->select(node);
            else if (node.native.request_focus)
              node.native.request_focus(node.native.state);
            else
              node.view.Focus(xaml::FocusState::Programmatic);
          }
        }
      }
      if (!self->host)
        return;
      auto node = self->owner(focused(&h));
      uint32_t value = node && ownerKind(node->kind) && active(&h, node->view)
                           ? node->id : 0;
      if (value == self->last)
        return;
      self->last = value;
      uint8_t bytes[12] = {1};
      memcpy(bytes + 4, &value, 4);
      h.check(eidos_ui_focus(h.app, {bytes, sizeof bytes}));
      if (self->host)
        h.flush();
    });
  }
};
} // namespace eidos_focus
