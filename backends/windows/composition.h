#pragma once
#include <cstdint>
#include <unordered_map>

// TextCompositionEnded can precede both the final text notification and
// the event for the Return that confirmed the candidate.
class CompositionTracker {
  struct State {
    uint64_t ticket;
    bool marked, finalEdit, returnDown;
  };
  uint64_t serial = 0;
  std::unordered_map<uint32_t, State> fields;

public:
  void begin(uint32_t id) { fields[id] = {++serial, true, false, false}; }
  uint64_t end(uint32_t id, bool returnDown) {
    fields[id] = {++serial, false, false, returnDown};
    return serial;
  }
  bool blockCommand(uint32_t id) const {
    return fields.count(id) != 0;
  }
  bool protectDraft(uint32_t id) const {
    auto it = fields.find(id);
    return it != fields.end() && !it->second.finalEdit;
  }
  bool isPreedit(uint32_t id) {
    auto it = fields.find(id);
    if (it == fields.end()) return false;
    if (it->second.marked) return true;
    it->second.finalEdit = true;
    return false;
  }
  // Only the matching end event may finalize this edit. A new composition,
  // a remount, or an ordinary final edit supersedes the deferred read.
  bool settle(uint32_t id, uint64_t ticket) {
    auto it = fields.find(id);
    if (it == fields.end() || it->second.ticket != ticket) return false;
    bool finish = !it->second.finalEdit;
    if (!it->second.returnDown) fields.erase(it);
    else it->second = {0, false, true, true};
    return finish;
  }
  void releaseReturn() {
    for (auto it = fields.begin(); it != fields.end();) {
      if (!it->second.ticket) it = fields.erase(it);
      else {
        it->second.returnDown = false;
        ++it;
      }
    }
  }
  template <typename Predicate> void cancelWhere(Predicate matches) {
    for (auto it = fields.begin(); it != fields.end();) {
      if (matches(it->first)) it = fields.erase(it);
      else ++it;
    }
  }
  void remove(uint32_t id) { fields.erase(id); }
};
