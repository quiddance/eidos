#pragma once
#include "appearance.h"
#include <chrono>

inline void EidosHost::overlayEvent(uint32_t id, uint32_t kind) {
  defer([id, kind](EidosHost &h) {
    auto it = h.nodes.find(id);
    if (it == h.nodes.end() || it->second.disabled ||
        (kind == EIDOS_DISMISS_OVERLAY && h.modal != id &&
         it->second.overlayKind != 4))
      return;
    h.check(eidos_ui_event(h.app, id, kind, {}, 0));
    h.flush();
  });
}
namespace eidos_overlays {
using Properties = xaml::Automation::AutomationProperties;
inline void bind(EidosHost &h, EidosHost::Node &n) {
  if (std::exchange(n.contextMenu, true))
    return;
  n.view.ContextRequested(
      [weak = h.weak_from_this(), id = n.id](auto const &, auto const &args) {
        if (args.Handled())
          return;
        if (auto host = weak.lock(); host && !host->stopped) {
          args.Handled(true);
          host->overlayEvent(id, EIDOS_CONTEXT_MENU);
        }
      });
}
inline void present(EidosHost &h, EidosHost::Node &n, EidosCommand const &c) {
  n.overlayKind = c.kind;
  n.opener = c.parent;
  h.overlays.push_back(n.id);
  auto weak = h.weak_from_this();
  auto id = n.id;
  auto parent = h.nodes.at(0).content;
  if (!n.decoration)
    eidos_appearance::decorate(h, n);
  // Appearance commands can precede presentation. Transfer any early fill
  // from the column to the same rounded surface used for later updates.
  n.content.ClearValue(controls::Panel::BackgroundProperty());
  eidos_appearance::overlayAppearance(
      n, n.appearance, eidos_appearance::Background | eidos_appearance::Radius);
  Properties::SetName(n.decoration, wide(c.label));
  controls::Canvas::SetZIndex(n.decoration, int32_t(h.overlays.size() * 2));
  if (c.kind == 4) {
    n.decoration.IsHitTestVisible(false);
    Properties::SetLiveSetting(
        n.decoration, xaml::Automation::Peers::AutomationLiveSetting::Polite);
    if (c.index) {
      n.timer = h.queue.CreateTimer();
      n.timer.Interval(std::chrono::milliseconds(c.index));
      n.timer.IsRepeating(false);
      n.timer.Tick([weak, id](auto const &, auto const &) {
        if (auto host = weak.lock(); host && !host->stopped)
          host->overlayEvent(id, EIDOS_DISMISS_OVERLAY);
      });
      n.timer.Start();
    }
    return;
  }
  // A second modal cannot stack above a native dialog on the same
  // XamlRoot. Return its owner to the canvas before presenting the child.
  if (h.modal) {
    auto &owner = h.nodes.at(h.modal);
    if (owner.flyout || owner.dialog) {
      auto flyout = std::exchange(owner.flyout, nullptr);
      auto dialog = std::exchange(owner.dialog, nullptr);
      if (dialog) owner.shield.Background(eidos_appearance::brush(0x00000055));
      if (flyout) {
        flyout.Hide();
        flyout.Content(nullptr);
      } else {
        dialog.Hide();
        dialog.Content(nullptr);
      }
      uint32_t index;
      if (!parent.Children().IndexOf(owner.decoration, index))
        parent.Children().Append(owner.decoration);
    }
  }
  // Embedded hosts own their presentation policy. Keep stacked surfaces,
  // bottom sheets and custom placement inside the measured canvas.
  if (h.window && !h.modal && !n.appearance.mask && h.root.XamlRoot()) {
    if (c.kind == 1 && c.checked && h.nodes.contains(c.parent)) {
      n.flyout = controls::Flyout();
      n.flyout.Closed([weak, id](auto const &, auto const &) {
        if (auto host = weak.lock(); host && !host->stopped && host->nodes.contains(id) &&
            host->nodes.at(id).flyout)
          host->overlayEvent(id, EIDOS_DISMISS_OVERLAY);
      });
    } else if (c.kind == 2 && !c.checked) {
      n.dialog = controls::ContentDialog();
      n.dialog.XamlRoot(h.root.XamlRoot());
      n.dialog.RequestedTheme(h.root.ActualTheme());
      Properties::SetName(n.dialog, wide(c.label));
      n.dialog.Closed([weak, id](auto const &, auto const &) {
        if (auto host = weak.lock(); host && !host->stopped && host->nodes.contains(id) &&
            host->nodes.at(id).dialog)
          host->overlayEvent(id, EIDOS_DISMISS_OVERLAY);
      });
    }
  }
  h.modal = id;
  n.shield = controls::Border();
  n.shield.Background(eidos_appearance::brush(c.kind == 1 || n.dialog ? 0 : 0x00000055));
  controls::Canvas::SetZIndex(n.shield, int32_t(h.overlays.size() * 2 - 1));
  n.shield.PointerPressed(
      [weak, id, outside = c.checked](auto const &, auto const &args) {
        args.Handled(true);
        if (auto host = weak.lock();
            outside && host && !host->stopped && host->modal == id)
          host->overlayEvent(id, EIDOS_DISMISS_OVERLAY);
      });
  parent.Children().Append(n.shield);
  Properties::SetIsDialog(n.decoration, true);
  n.decoration.TabFocusNavigation(xaml::Input::KeyboardNavigationMode::Cycle);
  if (auto focused = eidos_focus::focused(&h))
    n.previousFocus = focused.try_as<xaml::UIElement>();
  h.defer([id](EidosHost &host) {
    if (host.modal != id)
      return;
    auto const &view = host.nodes.at(id).decoration;
    auto first = xaml::Input::FocusManager::FindFirstFocusableElement(view);
    if (first) {
      if (auto element = first.try_as<xaml::UIElement>())
        element.Focus(xaml::FocusState::Programmatic);
    }
  });
}
inline void remove(EidosHost &h, EidosHost::Node &n) {
  if (!n.overlayKind)
    return;
  if (n.timer)
    n.timer.Stop();
  if (n.flyout)
    n.flyout.Hide();
  if (n.dialog)
    n.dialog.Hide();
  std::erase(h.overlays, n.id);
  int32_t z = 0;
  for (auto id : h.overlays) {
    auto &other = h.nodes.at(id);
    z += 2;
    if (other.shield)
      controls::Canvas::SetZIndex(other.shield, z - 1);
    controls::Canvas::SetZIndex(other.decoration, z);
  }
  if (!n.shield)
    return;
  auto children = h.nodes.at(0).content.Children();
  uint32_t index;
  if (children.IndexOf(n.shield, index))
    children.RemoveAt(index);
  if (h.modal != n.id)
    return;
  h.modal = 0;
  for (auto id : h.overlays)
    if (h.nodes.at(id).shield)
      h.modal = id;
  h.defer([prior = n.previousFocus, origin = n.opener,
           modal = h.modal](EidosHost &host) {
    if (host.modal != modal)
      return;
    auto it = host.nodes.find(uint32_t(origin));
    if (it != host.nodes.end() && eidos_focus::active(&host, it->second.view) &&
        it->second.view.Focus(xaml::FocusState::Programmatic))
      return;
    if (prior && eidos_focus::active(&host, prior))
      prior.Focus(xaml::FocusState::Programmatic);
  });
}
inline void layout(EidosHost &h) {
  for (auto id : h.overlays) {
    auto &n = h.nodes.at(id);
    if (!n.shield)
      continue;
    auto root = h.nodes.at(0).frame;
    n.shield.Width(root.width);
    n.shield.Height(root.height);
    if (n.flyout || n.dialog) {
      auto children = h.nodes.at(0).content.Children();
      uint32_t index;
      if (children.IndexOf(n.decoration, index)) {
        children.RemoveAt(index);
        try {
          if (n.flyout) {
            n.flyout.Content(n.decoration);
            n.flyout.ShowAt(h.nodes.at(n.opener).view);
          } else {
            n.dialog.Content(n.decoration);
            n.dialog.ShowAsync();
          }
        } catch (winrt::hresult_error const &) {
          // A host can already own a native dialog on this XamlRoot.
          if (n.flyout) n.flyout.Content(nullptr);
          if (n.dialog) n.dialog.Content(nullptr);
          n.flyout = nullptr;
          n.dialog = nullptr;
          if (n.overlayKind == 2)
            n.shield.Background(eidos_appearance::brush(0x00000055));
          children.InsertAt(index, n.decoration);
        }
      }
      if (n.flyout || n.dialog)
        continue;
    }
    if (n.overlayKind != 1)
      continue;
    auto it = h.nodes.find(uint32_t(n.opener));
    if (it == h.nodes.end())
      continue;
    auto &anchor = it->second;
    double y = anchor.frame.y;
    for (auto p = anchor.parent; p >= 0; p = h.nodes.at(p).parent) {
      auto &owner = h.nodes.at(p);
      if (owner.kind == EIDOS_UI_SCROLL)
        y -= owner.view.as<controls::ScrollViewer>().VerticalOffset();
    }
    if (y == anchor.frame.y) {
      controls::Canvas::SetTop(n.mounted(), n.frame.y);
      continue;
    }
    double below = y + anchor.frame.height + 8;
    y = (below + n.frame.height > root.height && y > root.height - below)
            ? y - n.frame.height - 8
            : below;
    double extent = std::max(0., double(root.height - n.frame.height));
    double inset = std::min(8., extent / 2);
    controls::Canvas::SetTop(n.mounted(), std::clamp(y, inset, extent - inset));
  }
}
} // namespace eidos_overlays
