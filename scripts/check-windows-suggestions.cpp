#include "../backends/windows/suggestion_model.h"
#include <cassert>

using Bytes = std::vector<std::uint8_t>;
using Labels = std::vector<std::string>;

static Bytes encode(std::uint64_t revision, const Labels &rows,
                    const std::string &empty = {}) {
  Bytes bytes;
  auto word = [&](std::uint32_t value) {
    for (int i = 0; i < 4; ++i)
      bytes.push_back(std::uint8_t(value >> (8 * i)));
  };
  auto text = [&](const std::string &s) {
    word(std::uint32_t(s.size()));
    bytes.insert(bytes.end(), s.begin(), s.end());
  };
  word(std::uint32_t(revision));
  word(std::uint32_t(revision >> 32));
  word(std::uint32_t(rows.size()));
  text(empty);
  for (auto &row : rows)
    text(row);
  return bytes;
}

static void checkBatch(bool styleFirst) {
  struct Command {
    int id;
    Bytes data;
    bool open;
  };
  const Command first{1, encode(1, {"first"}), true};
  const Command next{1, encode(2, {"next"}), true};
  const Command close{1, next.data, false};
  const Command removed{2, encode(3, {"removed"}), true};
  eidos_suggestions::Pending<Command> pending;
  eidos_suggestions::Model model;
  eidos_suggestions::Rows<int> rows;
  int syncs = 0, applied = 0;
  bool enabled = false, desired = false, visible = false;
  auto sync = [&] {
    ++syncs;
    enabled = desired;
    if (!enabled)
      visible = false;
  };
  auto apply = [&](Command const &command) {
    if (command.id != 1)
      return; // Removed before the end of this batch.
    ++applied;
    assert(model.apply(command.data.data(), command.data.size(), command.open));
    rows.reset();
    visible = enabled && model.open;
    if (visible)
      rows.choices.push_back(42);
  };
  if (styleFirst)
    desired = true;
  pending.add(first);
  if (!styleFirst)
    desired = true;
  pending.finish(true, sync, apply);
  assert(visible && applied == 1 && syncs == 1);
  pending.add(next);
  pending.finish(false, sync, apply);
  assert(visible && model.revision == 2 && applied == 2 && syncs == 1);
  const auto stale = rows.ticket(42);
  pending.add(close);
  pending.add(next);
  pending.finish(false, sync, apply);
  assert(visible && stale && !rows.current(*stale) && applied == 4);

  visible = false; // Native dismissal, no new suggestion command.
  pending.finish(true, sync, apply);
  assert(!visible && applied == 4 && syncs == 2);
  pending.add(removed);
  pending.finish(false, sync, apply);
  assert(!visible && applied == 4 && model.revision == 2);
  pending.add(next);
  desired = false;
  pending.finish(true, sync, apply);
  assert(!visible && !enabled && applied == 5 && syncs == 3);

  // An explicit close wins even if the field becomes enabled in that batch.
  pending.add(next);
  pending.add(close);
  desired = true;
  pending.finish(true, sync, apply);
  assert(enabled && !visible && !model.open && applied == 7);
  pending.finish(false, sync, apply);
  assert(!visible && applied == 7);
}

int main() {
  checkBatch(true);
  checkBatch(false);
  // Distinct row objects may share a display label. Disabled status rows
  // are never added to the set of selectable objects.
  eidos_suggestions::Rows<int> native;
  native.choices = {10, 20};
  const auto ticket = native.ticket(20);
  assert(ticket && ticket->index == 1 && native.current(*ticket));
  assert(!native.ticket(30));
  native.reset();
  assert(!native.current(*ticket));
  native.choices = {10, 20};
  assert(!native.current(*ticket) && native.current(*native.ticket(20)));
  native.reset();
  native.choices = {40, 50};
  assert(!native.ticket(20) && !native.current(*ticket));
  eidos_suggestions::Model model;
  auto apply = [&](const Bytes &bytes, bool open = true) {
    return model.apply(bytes.data(), bytes.size(), open);
  };
  assert(!model.open && !model.revision && !model.apply(nullptr, 16, true));
  assert(!apply(encode(0, {})));
  constexpr std::uint64_t revision = 0x100000002ULL;
  const Labels rows{"été", "東京", "🦋", "été"};
  const auto initial = encode(revision, rows, "Nothing");
  assert(apply(initial) && model.open && model.revision == revision);
  const auto *identity = model.labels.data();
  assert(apply(initial, false) && !model.open &&
         model.labels.data() == identity);
  assert(apply(initial) && model.open);
  auto reject = [&](const Bytes &bytes) {
    assert(!apply(bytes, false));
    assert(model.revision == revision && model.open && model.labels == rows &&
           model.labels.data() == identity && model.emptyLabel == "Nothing");
  };
  reject(encode(revision - 1, rows, "Nothing"));
  reject(encode(revision, rows, "Changed"));
  reject(encode(revision, {"Changed"}, "Nothing"));
  constexpr auto next = revision + 1;
  auto truncated = encode(next, rows, "Something");
  truncated.push_back(0);
  reject(truncated);
  truncated.pop_back();
  while (!truncated.empty()) {
    truncated.pop_back();
    reject(truncated);
  }
  reject(encode(next, {""}));
  reject(encode(next, Labels(4097, "x")));
  reject(encode(next, {std::string(4097, 'x')}));
  reject(encode(next, {}, std::string(4097, 'x')));
  for (auto &bad : Labels{std::string("a\0b", 3), "\x80", "\xc0\x80", "\xc3",
                          "\xe0\x80\x80", "\xed\xa0\x80", "\xe2\x82x",
                          "\xf0\x80\x80\x80", "\xf4\x90\x80\x80", "\xff"}) {
    reject(encode(next, {"first", bad}));
    reject(encode(next, {}, bad));
  }
  Labels full(256, std::string(4096, 'x'));
  full.back().resize(4096 - 256 * 4 - 16 + 1);
  reject(encode(next, full));
  full.back().pop_back();
  auto limit = encode(next, full);
  assert(limit.size() == 1024 * 1024 && apply(limit));
  assert(apply(encode(next + 1, Labels(4096, "x"))));
  assert(apply(encode(next + 2, {}, "Nothing")) && model.labels.empty() &&
         model.emptyLabel == "Nothing" && model.open);
  assert(apply(encode(UINT64_MAX, {}), false) && model.emptyLabel.empty() &&
         !model.open);
}
