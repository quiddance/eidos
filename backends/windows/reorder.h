#pragma once
#include "focus.h"
#include <algorithm>
#include <stdexcept>
#include <winrt/Windows.Foundation.Collections.h>

// Keyed lists send the complete final order. Validate it before changing XAML
// so partial batches and unrelated moves can use the single-command path.
inline size_t reorder(EidosHost &host, EidosCommand const *first,
                      size_t available) {
  if (!available || first->index || first->parent < 0)
    return 0;
  auto parent = host.nodes.find(uint32_t(first->parent));
  if (parent == host.nodes.end() || !parent->second.content)
    return 0;
  auto siblings = parent->second.content.Children();
  const uint32_t count = siblings.Size();
  if (count < 2 || available < count)
    return 0;

  std::unordered_map<xaml::DependencyObject, uint32_t> target;
  target.reserve(count);
  std::vector<xaml::UIElement> rows;
  rows.reserve(count);
  for (uint32_t i = 0; i < count; ++i) {
    auto const &c = first[i];
    if (c.op != EIDOS_MOVE || c.parent != first->parent || c.index != i)
      return 0;
    auto node = host.nodes.find(c.id);
    if (node == host.nodes.end() || node->second.parent != c.parent)
      return 0;
    rows.push_back(node->second.mounted());
    if (!target.emplace(rows.back(), i).second)
      return 0;
  }
  std::vector<uint32_t> position(count, count);
  bool ordered = true;
  for (uint32_t i = 0; i < count; ++i) {
    auto it = target.find(siblings.GetAt(i));
    if (it == target.end() || position[it->second] != count)
      return 0;
    position[it->second] = i;
    ordered &= it->second == i;
  }
  if (ordered)
    return count;

  // Keep the longest subsequence already in order. Never detach a focused
  // descendant: find the best subsequence on each side of its row separately.
  uint32_t focus = count;
  for (auto view = eidos_focus::focused(&host); view;
       view = eidos_focus::parent(view)) {
    if (auto it = target.find(view); it != target.end()) {
      focus = it->second;
      break;
    }
  }
  std::vector<bool> keep(count);
  std::vector<uint32_t> tails, previous(count, count);
  auto retain = [&](uint32_t begin, uint32_t end, uint32_t low, uint32_t high) {
    tails.clear();
    for (uint32_t i = begin; i < end; ++i) {
      if (position[i] < low || position[i] >= high)
        continue;
      auto next = std::lower_bound(tails.begin(), tails.end(), position[i],
                                   [&](uint32_t index, uint32_t value) {
                                     return position[index] < value;
                                   });
      if (next != tails.begin())
        previous[i] = *(next - 1);
      if (next == tails.end())
        tails.push_back(i);
      else
        *next = i;
    }
    if (!tails.empty())
      for (auto i = tails.back(); i != count; i = previous[i])
        keep[i] = true;
  };
  retain(0, focus, 0, focus == count ? count : position[focus]);
  if (focus != count) {
    keep[focus] = true;
    retain(focus + 1, count, position[focus] + 1, count);
  }

  // The successor is already in its final relative order.
  for (uint32_t i = count; i-- > 0;) {
    if (keep[i])
      continue;
    uint32_t from, before = count;
    if (!siblings.IndexOf(rows[i], from) ||
        (i + 1 < count && !siblings.IndexOf(rows[i + 1], before)))
      throw std::runtime_error("WinUI children changed during reorder");
    siblings.RemoveAt(from);
    siblings.InsertAt(before - (from < before), rows[i]);
  }
  return count;
}
