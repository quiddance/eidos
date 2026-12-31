#pragma once
#include <cstdint>
#include <optional>

struct ScrimPress {
  bool begin(std::uint32_t id) {
    if (pointer)
      return false;
    pointer = id;
    return true;
  }

  bool finish(std::uint32_t id) {
    if (pointer != id)
      return false;
    reset();
    return true;
  }

  void cancel(std::uint32_t id) {
    if (pointer == id)
      reset();
  }

  void reset() { pointer.reset(); }

private:
  std::optional<std::uint32_t> pointer;
};
