#pragma once
#include <cstdint>

namespace eidos_field_keys {
// The synchronous reply determines whether WinUI should continue tab traversal.
// Keep the guard on the host, since flushing may replace the field itself.
template <class Invoke, class Consume, class Flush>
void plainTab(bool &dispatching, uint8_t modifiers, bool composing,
              Invoke invoke, Consume consume, Flush flush) {
  if (dispatching || modifiers || composing)
    return;
  struct Reset {
    bool &flag;
    ~Reset() { flag = false; }
  } reset{dispatching};
  dispatching = true;
  uint8_t handled = 0;
  if (!invoke(&handled))
    return;
  if (handled)
    consume();
  flush();
}
} // namespace eidos_field_keys
