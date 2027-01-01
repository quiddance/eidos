// No HWNDs or dispatcher required. A loaded XAML tree can still be hidden.
#include "../backends/windows/focus_visibility.h"
#include <cassert>
#include <initializer_list>

int main() {
  using eidos_focus::canRequestFocus;
  constexpr uintptr_t window = 1, other = 2;
  for (uintptr_t owner : {uintptr_t{0}, window}) {
    assert(canRequestFocus(true, true, false, window, window, owner));
    assert(!canRequestFocus(false, true, false, window, window, owner));
    assert(!canRequestFocus(true, false, false, window, window, owner));
    assert(!canRequestFocus(true, true, true, window, window, owner));
    assert(!canRequestFocus(true, true, false, window, other, owner));
    assert(!canRequestFocus(true, true, false, window, 0, owner));
    assert(!canRequestFocus(true, true, false, 0, window, owner));
  }
  assert(!canRequestFocus(true, true, false, 0, 0, 0));
  assert(!canRequestFocus(true, true, false, window, window, other));
  // An active dialog owner cannot confer focus on another hidden surface.
  assert(!canRequestFocus(true, false, false, other, window, window));
}
