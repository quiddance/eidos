#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace eidos_suggestions {
// Commands borrow the current batch's storage. Drain them after the final
// inherited enabled state is known, before returning the batch to Rust.
template <typename Command> class Pending {
  std::vector<Command const *> commands;

public:
  void add(Command const &command) { commands.push_back(&command); }

  template <typename Sync, typename Apply>
  void finish(bool dirty, Sync syncEnabled, Apply applyIfLive) {
    std::vector<Command const *> batch;
    batch.swap(commands);
    if (dirty)
      syncEnabled();
    for (auto command : batch)
      applyIfLive(*command);
  }
};

// Use native object identity, never display text, to map an event to a row.
// Replacing or closing the list invalidates tickets already in the dispatcher.
template <typename Row> struct Rows {
  struct Ticket {
    std::uint64_t generation;
    std::uint32_t index;
  };
  std::vector<Row> choices;
  std::uint64_t generation = 0;

  void reset() {
    ++generation;
    choices.clear();
  }
  std::optional<Ticket> ticket(Row const &item) const {
    auto found = std::find(choices.begin(), choices.end(), item);
    if (found == choices.end())
      return std::nullopt;
    return Ticket{generation,
                  static_cast<std::uint32_t>(found - choices.begin())};
  }
  bool current(Ticket ticket) const {
    return ticket.generation == generation && ticket.index < choices.size();
  }
};

struct Model {
  std::uint64_t revision = 0;
  std::vector<std::string> labels;
  std::string emptyLabel;
  bool open = false;

  bool apply(const std::uint8_t *data, std::size_t length, bool requestedOpen) {
    if (!data || length < 16 || length > 1024 * 1024)
      return false;
    auto word = [&]() {
      std::uint32_t value = 0;
      for (unsigned i = 0; i < 4; ++i)
        value |= std::uint32_t(data[i]) << (8 * i);
      data += 4;
      length -= 4;
      return value;
    };
    auto label = [&](std::string &out, bool optional) {
      if (length < 4)
        return false;
      const auto size = word();
      if ((!optional && !size) || size > 4096 || size > length ||
          !validText(data, size))
        return false;
      out.assign(reinterpret_cast<const char *>(data), size);
      data += size;
      length -= size;
      return true;
    };

    Model next;
    next.revision = word();
    next.revision |= std::uint64_t(word()) << 32;
    if (!next.revision || next.revision < revision)
      return false;
    const auto count = word();
    if (count > 4096 || !label(next.emptyLabel, true))
      return false;
    next.labels.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i)
      if (!label(next.labels.emplace_back(), false))
        return false;
    if (length)
      return false;
    if (next.revision == revision) {
      if (labels != next.labels || emptyLabel != next.emptyLabel)
        return false;
      open = requestedOpen;
    } else {
      next.open = requestedOpen;
      *this = std::move(next);
    }
    return true;
  }

private:
  static bool validText(const std::uint8_t *p, std::size_t size) {
    const auto end = p + size;
    while (p != end) {
      const auto first = *p++;
      if (!first)
        return false;
      if (first < 0x80)
        continue;
      if (first < 0xc2 || first > 0xf4)
        return false;
      const int extra = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
      if (end - p < extra)
        return false;
      // Reject overlong encodings, UTF-16 surrogates and values above U+10FFFF.
      if ((first == 0xe0 && *p < 0xa0) || (first == 0xed && *p >= 0xa0) ||
          (first == 0xf0 && *p < 0x90) || (first == 0xf4 && *p >= 0x90))
        return false;
      for (int i = 0; i < extra; ++i)
        if ((*p++ & 0xc0) != 0x80)
          return false;
    }
    return true;
  }
};
} // namespace eidos_suggestions
