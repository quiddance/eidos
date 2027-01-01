#pragma once
#include "suggestion_model.h"

// Included after sendControl. A node owns its binding, never the reverse.
namespace eidos_suggestions {
using Object = winrt::Windows::Foundation::IInspectable;
using Box = controls::AutoSuggestBox;
struct Binding {
  Model model;
  Rows<Object> rows;
  bool reported = false, pending = false;
  unsigned selections = 0;
  bool containsRows() const {
    return !rows.choices.empty() || !model.emptyLabel.empty();
  }
};

inline std::string payload(uint64_t revision, uint32_t index) {
  std::string bytes(12, '\0');
  for (int i = 0; i < 8; ++i)
    bytes[i] = char(revision >> (8 * i));
  for (int i = 0; i < 4; ++i)
    bytes[8 + i] = char(index >> (8 * i));
  return bytes;
}

// Coalesce dependency-property notifications. Never reenter Rust while
// replacing ItemsSource or borrow a native event argument across turns.
inline void observe(EidosHost &host, uint32_t id, Binding &binding) {
  if (binding.pending)
    return;
  binding.pending = true;
  host.defer([id](EidosHost &h) {
    auto it = h.nodes.find(id);
    if (it == h.nodes.end() || !it->second.suggestions)
      return;
    auto &b = *it->second.suggestions;
    b.pending = false;
    // WinUI may close the list before QuerySubmitted for the same gesture.
    // Deliver the chosen key first, even if the close observer was queued
    // first.
    if (b.selections) {
      observe(h, id, b);
      return;
    }
    auto box = it->second.view.as<Box>();
    if (box.IsSuggestionListOpen() && (!b.model.open || !b.containsRows()))
      box.IsSuggestionListOpen(false);
    bool open = box.IsSuggestionListOpen();
    if (b.reported == open && b.model.open == open)
      return;
    b.reported = open;
    b.model.open = open;
    if (!open) {
      b.rows.reset();
      box.ItemsSource(nullptr);
    }
    sendControl(h.weak_from_this(), id, EIDOS_SUGGESTIONS_OPEN,
                payload(b.model.revision, open));
  });
}

inline void selection(EidosHost &host, uint32_t id, Object const &item,
                      uint32_t event) {
  auto &node = host.nodes.at(id);
  auto binding = node.suggestions;
  if (!binding || !binding->model.open || node.disabled || host.applying ||
      host.input->shortcuts->composition.blockCommand(id))
    return;
  // Row object identity distinguishes duplicate labels and old popup peers.
  auto ticket = binding->rows.ticket(item);
  if (!ticket)
    return; // Includes the disabled empty-state row.
  auto revision = binding->model.revision;
  ++binding->selections;
  host.defer([id, revision, event, ticket = *ticket](EidosHost &h) {
    auto it = h.nodes.find(id);
    if (it == h.nodes.end() || !it->second.suggestions)
      return;
    auto &active = *it->second.suggestions;
    --active.selections;
    if (!active.rows.current(ticket) || it->second.disabled ||
        !eidos_focus::active(&h, it->second.view) ||
        h.input->shortcuts->composition.blockCommand(id))
      return;
    sendControl(h.weak_from_this(), id, event, payload(revision, ticket.index));
  });
}

inline void apply(EidosHost &host, EidosCommand const &c) {
  auto &node = host.nodes.at(c.id);
  auto box = node.view.as<Box>();
  if (!node.suggestions) {
    node.suggestions = std::make_shared<Binding>();
    box.UpdateTextOnSelect(false);
    auto weak = host.weak_from_this();
    auto id = c.id;
    box.SuggestionChosen([weak, id](Box const &, auto const &args) {
      if (auto h = weak.lock(); h && !h->stopped && h->nodes.contains(id))
        selection(*h, id, args.SelectedItem(), EIDOS_SUGGESTION_CHOSEN);
    });
    box.RegisterPropertyChangedCallback(
        Box::IsSuggestionListOpenProperty(),
        [weak, id](auto const &, auto const &) {
          auto h = weak.lock();
          if (!h || h->stopped)
            return;
          auto it = h->nodes.find(id);
          if (it != h->nodes.end() && it->second.suggestions)
            observe(*h, id, *it->second.suggestions);
        });
  }
  auto &binding = *node.suggestions;
  auto &model = binding.model;
  auto previous = model.revision;
  if (!model.apply(c.text.data, c.text.len, c.checked != 0))
    throw std::invalid_argument("Invalid search suggestions");
  if (!model.open) {
    binding.rows.reset();
    box.IsSuggestionListOpen(false);
    box.ItemsSource(nullptr);
  } else if (previous != model.revision || !box.ItemsSource()) {
    binding.rows.reset();
    std::vector<Object> items;
    auto add = [&](std::string const &label, bool enabled) {
      controls::ListViewItem row;
      auto name = winrt::to_hstring(label);
      row.Content(winrt::box_value(name));
      xaml::Automation::AutomationProperties::SetName(row, name);
      if (!enabled) {
        row.IsEnabled(false);
        row.IsTabStop(false);
        row.IsHitTestVisible(false);
      } else {
        binding.rows.choices.push_back(row);
      }
      items.push_back(row);
    };
    for (auto &label : model.labels)
      add(label, true);
    if (items.empty() && !model.emptyLabel.empty())
      add(model.emptyLabel, false);
    box.ItemsSource(
        winrt::single_threaded_observable_vector<Object>(std::move(items)));
  }
  bool open = model.open && binding.containsRows() && box.IsEnabled();
  if (box.IsSuggestionListOpen() != open)
    box.IsSuggestionListOpen(open);
  if (box.IsSuggestionListOpen() != model.open ||
      binding.reported != model.open)
    observe(host, c.id, binding);
}
} // namespace eidos_suggestions
