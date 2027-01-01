#pragma once
#include "interactions.h"

namespace eidos_keys {
using Node = EidosHost::Node;

inline bool button(Node const &n) {
  return n.kind == EIDOS_UI_BUTTON || n.kind == EIDOS_UI_CONTENT_BUTTON;
}

inline bool within(EidosHost &h, Node const &n, uint32_t scope) {
  for (auto parent = n.parent; parent >= 0;) {
    if (uint32_t(parent) == scope)
      return true;
    auto it = h.nodes.find(parent);
    if (it == h.nodes.end())
      break;
    parent = it->second.parent;
  }
  return false;
}

// The Canvas collection reflects keyed moves. Disabled cells still occupy
// their column, collapsed cells do not participate in layout.
inline std::vector<Node *> cells(EidosHost &h, Node &grid) {
  std::vector<Node *> result;
  for (auto const &child : grid.content.Children()) {
    auto n = h.input->focus->owner(child);
    if (n && n->parent == int32_t(grid.id) && button(*n))
      result.push_back(n);
  }
  return result;
}
inline bool available(Node const &n) {
  return !n.disabled && n.view.Visibility() == xaml::Visibility::Visible &&
         n.view.as<controls::Control>().IsEnabled();
}

inline void sync(EidosHost &h, Node &grid) {
  auto items = cells(h, grid);
  auto focused = h.input->focus->owner(eidos_focus::focused(&h));
  Node *tab = nullptr;
  for (auto n : items) {
    if (!available(*n))
      continue;
    if (!tab || n->listSelected || n == focused)
      tab = n;
    if (tab == focused)
      break;
  }
  for (auto n : items)
    if (n->view.IsTabStop() != (n == tab))
      n->view.IsTabStop(n == tab);
}

inline void move(EidosHost &h, Node &grid, Node &source, uint32_t columns,
                 uint32_t key, xaml::Input::KeyRoutedEventArgs const &args) {
  auto items = cells(h, grid);
  std::erase_if(items, [](Node *n) {
    return n->view.Visibility() != xaml::Visibility::Visible;
  });
  auto current = std::find(items.begin(), items.end(), &source);
  if (current == items.end() || !columns)
    return;
  int64_t start = current - items.begin(), count = int64_t(items.size());
  int64_t step = 1, index = start;
  bool horizontal = false;
  switch (key) {
  case VK_HOME:
    index = -1;
    break;
  case VK_END:
    index = count;
    step = -1;
    break;
  case VK_LEFT:
    horizontal = true;
    step = -1;
    break;
  case VK_RIGHT:
    horizontal = true;
    break;
  case VK_UP:
    step = -int64_t(columns);
    break;
  case VK_DOWN:
    step = columns;
    break;
  default:
    return;
  }
  args.Handled(true);
  for (index += step; index >= 0 && index < count; index += step) {
    if (horizontal && index / columns != start / columns)
      break;
    auto target = items[size_t(index)];
    if (!available(*target) || !eidos_focus::active(&h, target->view))
      continue;
    // WinUI requires a tab stop before keyboard focus can move. Focus may
    // synchronously remove the grid, so re-resolve it before normalizing.
    auto id = grid.id;
    auto view = target->view;
    view.IsTabStop(true);
    view.Focus(xaml::FocusState::Keyboard);
    if (!h.stopped && h.iconGrids.contains(id))
      sync(h, h.nodes.at(id));
    break;
  }
}

inline void bind(EidosHost &host, EidosCommand const &c) {
  auto &scope = host.nodes.at(c.id);
  auto weak = host.weak_from_this();
  auto id = c.id;
  if (c.op == EIDOS_ICON_GRID_NAVIGATION) {
    if (host.iconGrids.insert_or_assign(id, c.index).second) {
      auto changed = [weak, id](auto const &sender, auto const &) {
        try {
          auto h = weak.lock();
          if (h && !h->stopped && !h->applying && h->iconGrids.contains(id) &&
              h->nodes.at(id).view == sender)
            sync(*h, h->nodes.at(id));
        } catch (...) {
          recordException();
        }
      };
      scope.view.GotFocus(changed);
      scope.view.LostFocus(changed);
    }
  } else {
    scope.defaultButton = c.index;
    scope.cancelButton = c.kind;
  }
  if (scope.keyScope)
    return;
  scope.keyScope = true;
  // Bubble only after shortcuts, field submit and native controls declined.
  scope.view.KeyDown([weak, id](auto const &sender,
                                xaml::Input::KeyRoutedEventArgs const &args) {
    try {
      auto h = weak.lock();
      if (!h || h->stopped || h->applying || h->pumping || args.Handled() ||
          submitModifiers(0xff) || !eidos_focus::foregroundHost(h.get()))
        return;
      auto it = h->nodes.find(id);
      if (it == h->nodes.end() || it->second.view != sender)
        return;
      auto &scope = it->second;
      auto focus = h->input->focus;
      auto source = focus->owner(eidos_focus::focused(h.get()));
      if (!source ||
          focus->owner(args.OriginalSource().try_as<eidos_focus::Object>()) !=
              source ||
          !within(*h, *source, id) ||
          !eidos_focus::active(h.get(), source->view) ||
          focus->composition.blockCommand(source->id))
        return;
      auto key = uint32_t(args.Key());
      if (key != VK_RETURN && key != VK_ESCAPE) {
        if (auto grid = h->iconGrids.find(id); grid != h->iconGrids.end())
          move(*h, scope, *source, grid->second, key, args);
        return;
      }
      if (source->kind == EIDOS_UI_EXTENSION ||
          source->kind == EIDOS_UI_SEARCH_FIELD ||
          (key == VK_RETURN && (button(*source) || source->submitEnabled)))
        return;
      auto target = key == VK_RETURN ? scope.defaultButton : scope.cancelButton;
      auto found = h->nodes.find(target);
      if (!target || found == h->nodes.end() || !button(found->second) ||
          !within(*h, found->second, id) ||
          !eidos_focus::enabled(h.get(), found->second) ||
          !eidos_focus::active(h.get(), found->second.view))
        return;
      args.Handled(true);
      if (!args.KeyStatus().WasKeyDown)
        sendControl(weak, target, EIDOS_CLICK);
    } catch (...) {
      recordException();
    }
  });
}
} // namespace eidos_keys
