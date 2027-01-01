#pragma once
#include <stdint.h>

namespace eidos_focus {
// A supplied owner is an additional restriction. Its absence never grants
// permission to activate a hidden or background XAML host.
constexpr bool canRequestFocus(bool hostVisible, bool windowVisible,
                               bool minimized, uintptr_t root,
                               uintptr_t foreground, uintptr_t owner) noexcept {
  return hostVisible && windowVisible && !minimized && root &&
         root == foreground && (!owner || owner == foreground);
}
} // namespace eidos_focus
