#pragma once
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Text.h>
namespace eidos_editor {
namespace text_api = winrt::Microsoft::UI::Text;
using namespace eidos_controls;
struct Run {
  uint32_t start, end, flags, rgba;
};
struct Document {
  uint64_t revision = 0;
  uint32_t flags = 0, start = 0, end = 0, markedStart = UINT32_MAX,
           markedEnd = UINT32_MAX;
  std::wstring text;
  std::vector<Run> runs;
};
inline bool boundary(const std::wstring &s, uint32_t n) {
  return n <= s.size() &&
         !(n && n < s.size() && s[n] >= 0xdc00 && s[n] <= 0xdfff &&
           s[n - 1] >= 0xd800 && s[n - 1] <= 0xdbff);
}
inline bool parse(EidosBytes bytes, Document &d) {
  eidos_controls::Reader r(bytes);
  d.revision = r.integer(8);
  auto serial = r.integer(8);
  d.flags = (uint32_t)r.integer(4);
  d.start = (uint32_t)r.integer(4);
  d.end = (uint32_t)r.integer(4);
  d.markedStart = (uint32_t)r.integer(4);
  d.markedEnd = (uint32_t)r.integer(4);
  auto length = r.integer(4), count = r.integer(4);
  d.text = r.text((size_t)length, 1048576, false);
  if (d.text.find(L'\r') != std::wstring::npos || !r.valid || !d.revision ||
      serial || d.flags > 1 || count > 4096 || d.start > d.end ||
      !boundary(d.text, d.start) || !boundary(d.text, d.end))
    return false;
  if ((d.markedStart != UINT32_MAX || d.markedEnd != UINT32_MAX) &&
      (d.markedStart > d.markedEnd || !boundary(d.text, d.markedStart) ||
       !boundary(d.text, d.markedEnd)))
    return false;
  uint32_t end = 0;
  for (uint64_t i = 0; i < count; i++) {
    Run run{(uint32_t)r.integer(4), (uint32_t)r.integer(4),
            (uint32_t)r.integer(4), (uint32_t)r.integer(4)};
    if (!r.valid || run.start < end || run.start >= run.end || run.flags > 31 ||
        (!(run.flags & 16) && run.rgba) || !boundary(d.text, run.start) ||
        !boundary(d.text, run.end))
      return false;
    d.runs.push_back(run);
    end = run.end;
  }
  return r.done();
}

struct Editor {
  ui::RichEditBox view;
  EidosNativeCallbacks callbacks{};
  uint64_t revision = 0, serial = 0;
  uint32_t markedStart = UINT32_MAX, markedEnd = UINT32_MAX;
  bool updating = false, posted = false;
  std::vector<uint8_t> last, stable;
  std::vector<Run> readonlyRuns;
};
inline std::wstring read(Editor &e) {
  winrt::hstring value;
  // RichEdit stores an implicit final paragraph. Include it explicitly so a
  // user-entered trailing newline survives a snapshot.
  using Options = text_api::TextGetOptions;
  e.view.Document().GetText(Options::UseLf | Options::AllowFinalEop, value);
  std::wstring result(value);
  std::replace(result.begin(), result.end(), L'\r', L'\n');
  if (!result.empty() && result.back() == L'\n')
    result.pop_back();
  return result;
}
inline bool update(void *context, EidosBytes bytes) {
  auto &e = state<Editor>(context);
  if (bytes.data && bytes.len >= 44 && bytes.len <= 1048576 && e.revision &&
      Reader(bytes).integer(8) == e.revision)
    return true;
  Document d;
  if (!parse(bytes, d))
    return false;
  Updating guard(e.updating);
  e.markedStart = e.markedEnd = UINT32_MAX;
  auto doc = e.view.Document();
  bool changed = read(e) != d.text;
  Document previous;
  bool styles = e.last.empty() ||
                !parse({e.last.data(), e.last.size()}, previous) ||
                previous.runs.size() != d.runs.size() ||
                (!d.runs.empty() && memcmp(previous.runs.data(), d.runs.data(),
                                           d.runs.size() * sizeof(Run)));
  if (changed || styles) {
    doc.BeginUndoGroup();
    try {
      if (changed)
        doc.SetText(text_api::TextSetOptions::None, d.text);
      doc.GetRange(0, int(d.text.size()))
          .CharacterFormat(doc.GetDefaultCharacterFormat());
      for (auto const &run : d.runs) {
        auto format = doc.GetRange(run.start, run.end).CharacterFormat();
        using Effect = text_api::FormatEffect;
        format.Bold(run.flags & 1 ? Effect::On : Effect::Off);
        format.Italic(run.flags & 2 ? Effect::On : Effect::Off);
        format.Underline(run.flags & 4 ? text_api::UnderlineType::Single
                                       : text_api::UnderlineType::None);
        format.Strikethrough(run.flags & 8 ? Effect::On : Effect::Off);
        if (run.flags & 16)
          format.ForegroundColor({uint8_t(run.rgba), uint8_t(run.rgba >> 24),
                                  uint8_t(run.rgba >> 16),
                                  uint8_t(run.rgba >> 8)});
      }
    } catch (...) {
      doc.EndUndoGroup();
      throw;
    }
    doc.EndUndoGroup();
  }
  doc.Selection().SetRange(d.start, d.end);
  e.view.IsReadOnly(d.flags & 1);
  e.readonlyRuns = d.flags ? d.runs : std::vector<Run>{};
  e.revision = d.revision;
  e.serial = 0;
  e.last.assign(bytes.data, bytes.data + bytes.len);
  e.stable = e.last;
  return true;
}
inline void rollback(Owner<Editor> owner) {
  auto &e = *owner;
  if (e.stable.empty())
    return;
  auto saved = e.stable;
  auto serial = e.serial;
  e.revision = 0;
  e.last.clear();
  update(&owner, {saved.data(), saved.size()});
  e.serial = serial;
}
inline void snapshot(Owner<Editor> owner) {
  auto &e = *owner;
  e.posted = false;
  if (e.updating)
    return;
  auto doc = e.view.Document();
  auto text = read(e);
  if (text.size() > 1048576) {
    rollback(owner);
    return;
  }
  int count =
      WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
                          (int)text.size(), nullptr, 0, nullptr, nullptr);
  if (count < 0 || (count == 0 && !text.empty())) {
    rollback(owner);
    return;
  }
  std::string utf8((size_t)count, '\0');
  if (count)
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
                        (int)text.size(), utf8.data(), count, nullptr, nullptr);

  auto selection = doc.Selection();
  auto start = selection.StartPosition(), end = selection.EndPosition();
  if (start < 0 || end < start || !boundary(text, start) ||
      !boundary(text, end)) {
    rollback(owner);
    return;
  }
  std::vector<Run> runs;
  auto base = doc.GetDefaultCharacterFormat().ForegroundColor();
  for (int at = 0; at < int(text.size());) {
    auto part = doc.GetRange(at, at);
    part.MoveEnd(text_api::TextRangeUnit::CharacterFormat, 1);
    int limit = std::min(part.EndPosition(), int(text.size()));
    if (limit <= at) {
      rollback(owner);
      return;
    }
    part.SetRange(at, limit);
    auto font = part.CharacterFormat();
    Run run{uint32_t(at), uint32_t(limit), 0, 0};
    if (font.Bold() == text_api::FormatEffect::On)
      run.flags |= 1;
    if (font.Italic() == text_api::FormatEffect::On)
      run.flags |= 2;
    if (font.Underline() > text_api::UnderlineType::None)
      run.flags |= 4;
    if (font.Strikethrough() == text_api::FormatEffect::On)
      run.flags |= 8;
    auto color = font.ForegroundColor();
    if (color != base) {
      run.flags |= 16;
      run.rgba = uint32_t(color.R) << 24 | uint32_t(color.G) << 16 |
                 uint32_t(color.B) << 8 | color.A;
    }
    if (run.flags) {
      if (!runs.empty() && runs.back().end == run.start &&
          runs.back().flags == run.flags && runs.back().rgba == run.rgba)
        runs.back().end = run.end;
      else
        runs.push_back(run);
    }
    if (runs.size() > 4096) {
      rollback(owner);
      return;
    }
    at = limit;
  }

  if (e.view.IsReadOnly())
    runs = e.readonlyRuns;
  auto markedStart = e.markedStart, markedEnd = e.markedEnd;
  if (!boundary(text, markedStart) || !boundary(text, markedEnd))
    markedStart = markedEnd = UINT32_MAX;
  size_t size = 44 + utf8.size() + 16 * runs.size();
  if (size > 1048576) {
    rollback(owner);
    return;
  }
  std::vector<uint8_t> wire(size);
  auto put = eidos_controls::put;
  put(wire.data(), e.revision, 8);
  put(wire.data() + 16, e.view.IsReadOnly() ? 1 : 0, 4);
  put(wire.data() + 20, start, 4);
  put(wire.data() + 24, end, 4);
  put(wire.data() + 28, markedStart, 4);
  put(wire.data() + 32, markedEnd, 4);
  put(wire.data() + 36, utf8.size(), 4);
  put(wire.data() + 40, runs.size(), 4);
  memcpy(wire.data() + 44, utf8.data(), utf8.size());
  for (size_t i = 0; i < runs.size(); i++) {
    uint8_t *p = wire.data() + 44 + utf8.size() + i * 16;
    put(p, runs[i].start, 4);
    put(p + 4, runs[i].end, 4);
    put(p + 8, runs[i].flags, 4);
    put(p + 12, runs[i].rgba, 4);
  }
  if (wire == e.last)
    return;
  e.last = wire;
  if (markedStart == UINT32_MAX)
    e.stable = wire;
  put(wire.data() + 8, ++e.serial, 8);
  e.callbacks.emit(e.callbacks.context, {wire.data(), wire.size()});
}

inline void schedule(std::weak_ptr<Editor> weak) {
  auto e = weak.lock();
  if (!e || e->updating || e->posted)
    return;
  e->posted = e->view.DispatcherQueue().TryEnqueue([weak] {
    if (auto e = weak.lock()) {
      try {
        snapshot(e);
      } catch (...) {
        try {
          rollback(e);
        } catch (...) {
        }
      }
    }
  });
}
inline EidosUiSize measure(void *, float width, float height) {
  return {width >= 0 ? width : 240, height >= 0 ? height : 140};
}

inline uint32_t keyboard(void *context) {
  return state<Editor>(context).markedStart != UINT32_MAX
             ? EIDOS_KEYBOARD_COMPOSING
             : EIDOS_KEYBOARD_TEXT_INPUT;
}
inline bool create(void *, EidosBytes name, EidosBytes props,
                   EidosNativeCallbacks callbacks, EidosNativeView *out) {
  auto e = std::make_shared<Editor>();
  e->callbacks = callbacks;
  e->view.MaxLength(1048576);
  e->view.AcceptsReturn(true);
  e->view.TextWrapping(xaml::TextWrapping::Wrap);
  if (!label(e->view, name) || !update(&e, props))
    return false;
  std::weak_ptr<Editor> weak = e;
  auto changed = [weak](auto const &, auto const &) { schedule(weak); };
  e->view.TextChanged(changed);
  e->view.SelectionChanged(changed);
  auto composition = [weak](auto const &, auto const &args) {
    if (auto e = weak.lock(); e && !e->updating) {
      e->markedStart = args.StartIndex();
      e->markedEnd = e->markedStart + args.Length();
      schedule(weak);
    }
  };
  e->view.TextCompositionStarted(composition);
  e->view.TextCompositionChanged(composition);
  e->view.TextCompositionEnded([weak](auto const &, auto const &) {
    if (auto e = weak.lock()) {
      e->markedStart = e->markedEnd = UINT32_MAX;
      schedule(weak);
    }
  });
  *out = {e->view,
          new Owner<Editor>(e),
          update,
          measure,
          eidos_controls::dispose<Editor>,
          nullptr,
          keyboard};
  return true;
}
} // namespace eidos_editor
