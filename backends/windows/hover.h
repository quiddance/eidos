#pragma once
#include "focus.h"

// Observe the XAML tree, including moves bubbling from child controls. An
// unpainted Canvas does not receive moves in its padding. Giving it a brush
// would change which sibling receives clicks.
struct EidosHover {
  using Handler = xaml::Input::PointerEventHandler;
  xaml::UIElement source{nullptr};
  winrt::event_token move{}, enter{}, leave{};
  std::unordered_map<uint32_t, bool> observed;
  winrt::Windows::Foundation::Point point{};
  bool inside = false, pending = false;

  bool contains(xaml::FrameworkElement const &view) const {
    auto p = source.TransformToVisual(view).TransformPoint(point);
    return p.X >= 0 && p.Y >= 0 && p.X < view.ActualWidth() &&
           p.Y < view.ActualHeight();
  }

  bool over(EidosHost &host, EidosHost::Node const &node) const {
    if (!inside || !source || !eidos_focus::active(&host, node.view) ||
        !eidos_focus::enabled(&host, node) || !contains(node.view))
      return false;
    for (auto parent = node.parent; parent >= 0;) {
      auto const &ancestor = host.nodes.at(parent);
      if (ancestor.view.try_as<controls::ScrollViewer>() && !contains(ancestor.view))
        return false;
      parent = ancestor.parent;
    }
    return true;
  }

  void schedule(EidosHost &host) {
    if (observed.empty() || std::exchange(pending, true))
      return;
    host.defer([](EidosHost &h) {
      auto &watch = *h.hover;
      watch.pending = false;
      bool changed = false;
      for (auto &[id, previous] : watch.observed) {
        auto current = watch.over(h, h.nodes.at(id));
        if (previous == current)
          continue;
        h.check(eidos_ui_event(h.app, id, EIDOS_HOVER, {}, current));
        previous = current;
        changed = true;
      }
      if (changed)
        h.flush();
    });
  }

  void detach() {
    inside = false;
    if (auto target = std::exchange(source, nullptr)) {
      target.PointerMoved(move);
      target.PointerEntered(enter);
      target.PointerExited(leave);
    }
  }

  void attach(EidosHost &host) {
    if (source || observed.empty() || !host.root.IsLoaded() || !host.root.XamlRoot())
      return;
    source = host.root.XamlRoot().Content();
    if (!source)
      return;
    auto handler = [weak = host.weak_from_this()](bool entered) {
      return Handler([weak, entered](auto const &sender,
                                    xaml::Input::PointerRoutedEventArgs const &args) {
        auto h = weak.lock();
        if (!h || h->stopped || sender != h->hover->source ||
            args.Pointer().PointerDeviceType() != winrt::Microsoft::UI::Input::PointerDeviceType::Mouse)
          return;
        auto &watch = *h->hover;
        watch.inside = entered;
        if (entered)
          watch.point = args.GetCurrentPoint(watch.source).Position();
        watch.schedule(*h);
      });
    };
    move = source.PointerMoved(handler(true));
    enter = source.PointerEntered(handler(true));
    leave = source.PointerExited(handler(false));
  }

  static void observe(EidosHost &host, uint32_t id) {
    if (!host.hover) {
      host.hover = std::make_shared<EidosHover>();
      auto weak = host.weak_from_this();
      host.root.Loaded([weak](auto const &, auto const &) {
        if (auto h = weak.lock(); h && !h->stopped)
          h->hover->attach(*h);
      });
      host.root.Unloaded([weak](auto const &, auto const &) {
        if (auto h = weak.lock(); h && !h->stopped) {
          h->hover->detach();
          h->hover->schedule(*h);
        }
      });
    }
    host.hover->observed.try_emplace(id, false);
    host.hover->attach(host);
  }
};
