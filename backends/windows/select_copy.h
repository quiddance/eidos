#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace eidos_select_copy {
inline bool decode(const uint8_t *data, size_t length, size_t label_length,
                   uint32_t &id) {
  if (!data || length != 4 || label_length)
    return false;
  id = uint32_t(data[0]) | (uint32_t(data[1]) << 8) |
       (uint32_t(data[2]) << 16) | (uint32_t(data[3]) << 24);
  return true;
}

// TextBlock may expose native line endings for a multiline selection.
inline bool matches(std::wstring_view text, std::wstring_view selection) {
  if (text == selection)
    return true;
  auto take = [](std::wstring_view &s) {
    wchar_t ch = s.front();
    s.remove_prefix(1);
    if (ch != L'\r')
      return ch;
    if (!s.empty() && s.front() == L'\n')
      s.remove_prefix(1);
    return L'\n';
  };
  while (!text.empty() && !selection.empty())
    if (take(text) != take(selection))
      return false;
  return text.empty() && selection.empty();
}

template <typename Label, typename Active>
bool run(Label &label, Active active) {
  if (!active())
    return false;
  const auto text = label.Text();
  if (text.empty())
    return false;
  label.SelectAll();
  // SelectionChanged can synchronously unmount or replace the label.
  if (!active() || text != label.Text() || !matches(text, label.SelectedText()))
    return false;
  label.CopySelectionToClipboard();
  return true;
}
} // namespace eidos_select_copy
