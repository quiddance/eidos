#pragma once
#include <algorithm>
#include <string>
#include <string_view>

namespace eidos_otp {
// Recover the replacement range from the original selection first. A plain
// prefix/suffix diff cannot distinguish repeated digits or masked characters.
inline bool replace(std::wstring &digits, size_t limit, std::wstring_view old,
                    std::wstring_view proposed, size_t &start, size_t length) {
  if (old.size() != digits.size() || start > old.size() ||
      length > old.size() - start)
    return false;
  size_t tail = old.size() - start - length;
  if (proposed.size() < start + tail ||
      !proposed.starts_with(old.substr(0, start)) ||
      !proposed.ends_with(old.substr(old.size() - tail))) {
    // Backspace and Delete arrive with an empty selection. Prefer the side
    // of the caret implied by the native post-edit value when unambiguous.
    start = 0;
    while (start < std::min(old.size(), proposed.size()) &&
           old[start] == proposed[start])
      ++start;
    tail = 0;
    while (tail < std::min(old.size(), proposed.size()) - start &&
           old[old.size() - 1 - tail] == proposed[proposed.size() - 1 - tail])
      ++tail;
  }
  auto insertion = proposed.substr(start, proposed.size() - start - tail);
  std::wstring filtered;
  for (auto c : insertion) {
    if (start + tail + filtered.size() >= limit)
      break;
    if (c >= L'0' && c <= L'9')
      filtered += c;
  }
  if (!insertion.empty() && filtered.empty())
    return false;
  digits.replace(start, old.size() - start - tail, filtered);
  start += filtered.size();
  return true;
}
} // namespace eidos_otp
