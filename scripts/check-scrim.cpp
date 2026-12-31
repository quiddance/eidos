#include "../backends/windows/scrim.h"
#include <cassert>

int main() {
  ScrimPress press;
  assert(!press.finish(0));
  press.cancel(0);
  assert(press.begin(0));
  assert(!press.begin(0));
  assert(!press.begin(1));
  assert(!press.finish(1));
  press.cancel(1);
  assert(press.finish(0));
  assert(!press.finish(0));

  assert(press.begin(1));
  press.cancel(1);
  assert(!press.finish(1));
  assert(press.begin(1));
  press.reset();
  assert(!press.finish(1));

  assert(press.begin(UINT32_MAX));
  assert(!press.finish(1));
  assert(press.finish(UINT32_MAX));
  assert(!press.finish(UINT32_MAX));
}
