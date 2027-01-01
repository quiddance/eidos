// Headless WinUI command checks. This fake never touches the system clipboard.
#include "../backends/windows/select_copy.h"
#include <cassert>
#include <string>

struct Label {
  std::wstring text = L"Version 1\nBuild 2", selected;
  int copies = 0;
  bool partial = false;
  std::wstring Text() const { return text; }
  std::wstring SelectedText() const { return selected; }
  void SelectAll() { selected = partial ? L"Version" : text; }
  void CopySelectionToClipboard() {
    assert(selected == text);
    ++copies;
  }
};

int main() {
  using namespace eidos_select_copy;
  uint32_t id = 0;
  uint8_t bytes[] = {0x78, 0x56, 0x34, 0x12};
  assert(decode(bytes, 4, 0, id) && id == 0x12345678);
  assert(!decode(nullptr, 4, 0, id) && !decode(bytes, 3, 0, id) &&
         !decode(bytes, 4, 1, id));
  assert(matches(L"a\nb", L"a\r\nb") && !matches(L"a\nb", L"ab"));
  Label label;
  auto active = [] { return true; };
  assert(!run(label, [] { return false; }) && label.selected.empty());
  int visits = 0;
  assert(!run(label, [&] { return ++visits == 1; }));
  label.partial = true;
  assert(!run(label, active));
  assert(label.copies == 0);
  label.partial = false;
  assert(run(label, active) && label.selected == label.text && label.copies == 1);
  label.text.clear();
  assert(!run(label, active) && label.copies == 1);
}
