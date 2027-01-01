// Dispatcher-free checks of the policy used by TextBox.PreviewKeyDown.
#include "../backends/windows/composition.h"
#include "../backends/windows/field_keys.h"
#include <cassert>

int main() {
  CompositionTracker composition;
  constexpr uint32_t id = 4;
  bool busy = false, success = true, accept = false;
  int calls = 0, consumed = 0, flushed = 0;
  auto press = [&](uint8_t modifiers = 0) {
    eidos_field_keys::plainTab(
        busy, modifiers, composition.blockCommand(id),
        [&](uint8_t *handled) {
          ++calls;
          assert(busy && !*handled);
          *handled = accept;
          eidos_field_keys::plainTab(
              busy, 0, false, [](uint8_t *) { assert(false); return true; },
              [] { assert(false); }, [] { assert(false); });
          return success;
        },
        [&] { ++consumed; }, [&] { assert(busy); ++flushed; });
    assert(!busy);
  };
  for (int mask = 1; mask <= 255; ++mask)
    press(mask);
  composition.begin(id);
  press();
  auto ticket = composition.end(id, false);
  press(); // same key after composition ended, before final edit settles
  assert(!calls && !consumed && !flushed);
  assert(composition.settle(id, ticket));
  press(); // owner declined, leave native traversal intact
  assert(calls == 1 && !consumed && flushed == 1);
  accept = true;
  success = false;
  press();
  assert(calls == 2 && !consumed && flushed == 1);
  success = true;
  press();
  assert(calls == 3 && consumed == 1 && flushed == 2);
}
