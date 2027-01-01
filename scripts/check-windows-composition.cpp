// Run without a dispatcher or window. The WinUI adapters use this exact tracker.
#include "../backends/windows/composition.h"
#include <cassert>

int main() {
  CompositionTracker a, b;
  constexpr uint32_t field = 7;
  a.begin(field);
  assert(a.isPreedit(field));
  assert(a.blockCommand(field) && !b.blockCommand(field));
  auto first = a.end(field, true);
  // Same Return reaches QuerySubmitted or PreviewKeyDown after End.
  assert(a.blockCommand(field) && a.protectDraft(field));
  assert(!a.isPreedit(field)); // ordinary final edit, before the deferred read
  assert(!a.protectDraft(field) && a.blockCommand(field));
  assert(!a.settle(field, first));
  assert(a.blockCommand(field)); // still held, including repeat
  a.releaseReturn();
  assert(!a.blockCommand(field));

  a.begin(field);
  auto second = a.end(field, false);
  assert(a.blockCommand(field) && a.protectDraft(field)); // intervening snapshot
  assert(a.settle(field, second)); // same characters, unmarked once
  assert(!a.settle(field, second));
  assert(!a.blockCommand(field) && !a.protectDraft(field));

  auto old = a.end(field, false);
  a.begin(field);
  assert(!a.settle(field, old) && a.isPreedit(field));
  old = a.end(field, true);
  a.remove(field);
  auto fresh = a.end(field, false);
  assert(!a.settle(field, old));
  assert(a.settle(field, fresh));
  assert(!a.blockCommand(field));

  auto hidden = a.end(field, false);
  a.begin(field + 1);
  a.cancelWhere([&](uint32_t id) { return id == field; });
  assert(!a.settle(field, hidden) && !a.blockCommand(field));
  assert(a.isPreedit(field + 1));
}
