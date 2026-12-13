#define EIDOS_EXTERNAL_HOST
#define EIDOS_HOST_STATIC
#include "main.cpp"
#include <array>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <microsoft.ui.xaml.window.h>
#include <string_view>
#include <thread>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.XamlTypeInfo.h>
#include <winrt/Microsoft.Windows.ApplicationModel.Resources.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.UI.Xaml.Interop.h>

extern "C" EidosUi *perf_create(uint32_t);
extern "C" uint64_t perf_tick(uint32_t);
extern "C" int32_t perf_drag(EidosUi *, uint32_t, uint32_t);

namespace {
constexpr unsigned warmup = 20, samples = 120;
using Times = std::array<uint64_t, samples>;
uint64_t now() {
  using namespace std::chrono;
  return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch())
      .count();
}
[[noreturn]] void fail(const char *message) {
  std::fprintf(stderr, "Surface benchmark failed: %s\n", message);
  std::fflush(stderr);
  ExitProcess(1);
}
void expect(bool condition, const char *message) {
  if (!condition)
    fail(message);
}
void checked(int ok) {
  if (!ok)
    fail(eidos_windows_host_error());
}
template <class Range> void printTimes(Range const &values) {
  for (unsigned i = 0; i < values.size(); i++)
    std::printf("%s%llu", i ? "," : "",
                static_cast<unsigned long long>(values[i]));
}

// Handwritten WinUI baseline with the same default text style and document.
struct NativeResize {
  controls::ScrollViewer scroll;
  controls::Canvas document;
  std::array<controls::TextBlock, 60> labels;
  NativeResize() {
    scroll.Height(600);
    scroll.HorizontalScrollMode(controls::ScrollMode::Disabled);
    scroll.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
    scroll.Content(document);
    unsigned i = 0;
    for (auto const &label : labels) {
      wchar_t prefix[32];
      std::swprintf(prefix, 32, L"Report %03u / revision 000000. ", i++);
      label.Text(
          std::wstring(prefix) +
          L"The latest measurements cover layout, input handling and changes "
          L"to visible rows. "
          L"Each label wraps across multiple lines as the window narrows. "
          L"The next sample tracks changes across all visible items.\n"
          L"Details for this entry include the sample period, the current "
          L"value and the previous reading.");
      label.TextWrapping(xaml::TextWrapping::Wrap);
      document.Children().Append(label);
    }
    resize(800);
  }
  void resize(float width) {
    scroll.Width(width);
    document.Width(width);
    double y = 0;
    for (auto const &label : labels) {
      label.Width(width);
      label.Measure({width, INFINITY});
      controls::Canvas::SetTop(label, y);
      y += label.DesiredSize().Height;
    }
    document.Height(y);
  }
};

struct Benchmark
    : xaml::ApplicationT<Benchmark, xaml::Markup::IXamlMetadataProvider> {
  xaml::XamlTypeInfo::XamlControlsXamlMetaDataProvider metadata;
  xaml::Window window{nullptr};
  HWND owner{};
  EidosWindowsHost *host{};
  controls::Canvas container{nullptr};
  controls::TextBox sibling{nullptr};
  controls::Button button{nullptr};
  xaml::FrameworkElement root{nullptr}, witness{nullptr};
  uint32_t witnessId{};
  unsigned kind{}, frame{};
  bool embedded{};
  std::unique_ptr<NativeResize> baseline;
  Times elapsed{}, gap{};
  std::vector<uint64_t> renderedNs;
  uint64_t previous{};
  winrt::event_token rendering{}, rendered{};

  Benchmark() {
    ResourceManagerRequested(
        [](auto const &, xaml::ResourceManagerRequestedEventArgs const &args) {
          wchar_t file[MAX_PATH];
          auto n = GetModuleFileNameW(nullptr, file, MAX_PATH);
          expect(n && n < MAX_PATH, "Cannot locate executable");
          auto pri = std::filesystem::path(file).parent_path() /
                     L"Microsoft.UI.Xaml.Controls.pri";
          args.CustomResourceManager(
              winrt::Microsoft::Windows::ApplicationModel::Resources::
                  ResourceManager(pri.c_str()));
        });
  }
  auto GetXamlType(winrt::Windows::UI::Xaml::Interop::TypeName const &type) {
    return metadata.GetXamlType(type);
  }
  auto GetXamlType(winrt::hstring const &name) {
    return metadata.GetXamlType(name);
  }
  auto GetXmlnsDefinitions() { return metadata.GetXmlnsDefinitions(); }
  void OnLaunched(xaml::LaunchActivatedEventArgs const &) {
    UnhandledException(
        [](auto const &, xaml::UnhandledExceptionEventArgs const &e) {
          fail(winrt::to_string(e.Message()).c_str());
        });
    Resources().MergedDictionaries().Append(controls::XamlControlsResources{});
    window = xaml::Window();
    winrt::com_ptr<IWindowNative> native;
    winrt::check_hresult(window.as(__uuidof(IWindowNative), native.put_void()));
    winrt::check_hresult(native->get_WindowHandle(&owner));
    window.Title(L"Eidos surface benchmark");
    mount();
    window.Activate();
    // Rendered events need not be one-to-one with Rendering callbacks.
    // Their durations are XAML metadata, not screen presentation timestamps.
    renderedNs.reserve(samples);
    rendered = xaml::Media::CompositionTarget::Rendered(
        [this](auto const &, auto const &args) {
          if (frame > warmup && frame <= warmup + samples)
            renderedNs.push_back(
                std::chrono::duration_cast<std::chrono::nanoseconds>(
                    args.FrameDuration())
                    .count());
        });
    rendering = xaml::Media::CompositionTarget::Rendering(
        [this](auto const &, auto const &) {
          try {
            if (root && frame < warmup + samples)
              step();
          } catch (...) {
            fail(winrt::to_string(winrt::to_message()).c_str());
          }
        });
  }
  void mount() {
    std::fprintf(stderr, "kind=%u embedded=%d native=%d\n", kind, embedded,
                 bool(baseline));
    std::fflush(stderr);
    frame = 0;
    renderedNs.clear();
    double scale = GetDpiForWindow(owner) / 96.;
    window.AppWindow().ResizeClient(
        {int(std::lround((embedded ? 1040 : 800) * scale)),
         int(std::lround((embedded ? 680 : 600) * scale))});
    if (baseline) {
      root = baseline->scroll;
      window.Content(root);
      root.UpdateLayout();
      return;
    }
    auto app = perf_create(kind);
    expect(app, "Fixture creation failed");
    host = eidos_windows_host_create(owner, app, nullptr);
    checked(host != nullptr);
    root = eidos_windows_root(host);
    checked(root != nullptr);
    checked(eidos_windows_host_lifecycle(host, EIDOS_LAUNCH));
    checked(eidos_windows_host_resize(host, 800, 600));
    if (embedded) {
      container = controls::Canvas();
      sibling = controls::TextBox();
      sibling.Text(L"Settings");
      sibling.Width(176);
      button = controls::Button();
      button.Content(winrt::box_value(L"Apply"));
      controls::Canvas::SetLeft(sibling, 16);
      controls::Canvas::SetTop(sibling, 40);
      controls::Canvas::SetLeft(button, 16);
      controls::Canvas::SetTop(button, 92);
      controls::Canvas::SetLeft(root, 216);
      controls::Canvas::SetTop(root, 40);
      container.Children().Append(sibling);
      container.Children().Append(button);
      container.Children().Append(root);
      window.Content(container);
    } else
      window.Content(root);
    window.Content().UpdateLayout();
    for (auto const &[id, node] : host->handle->nodes) {
      if (node.kind == EIDOS_UI_TEXT && (!witness || id < witnessId)) {
        witnessId = id;
        witness = node.view;
      }
    }
    if (kind == 6)
      checked(perf_drag(app, 0, 0));
  }
  void verify(float width) {
    expect(root.IsLoaded() && std::abs(root.ActualWidth() - width) < 1.1 &&
               std::abs(root.ActualHeight() - 600) < 1.1,
           "Unexpected viewport");
    if (baseline) {
      expect(baseline->document.Children().Size() == 60 &&
                 baseline->document.Height() > 600 &&
                 baseline->labels.back().Width() == width &&
                 baseline->labels.back().ActualHeight() > 0,
             "Invalid native document");
      return;
    }
    if (embedded)
      expect(container.Children().Size() == 3 &&
                 container.Children().GetAt(0) == sibling &&
                 container.Children().GetAt(1) == button &&
                 container.Children().GetAt(2) == root &&
                 sibling.Text() == L"Settings" && sibling.ActualWidth() > 0 &&
                 button.ActualHeight() > 0,
             "Native siblings changed");
    auto &nodes = host->handle->nodes;
    const unsigned expected[] = {1000, 500, 60, 100, 0, frame % 2 ? 0u : 100u,
                                 0,    100};
    unsigned labels = 0;
    for (auto const &[id, node] : nodes)
      labels += node.kind == EIDOS_UI_TEXT;
    expect(labels == expected[kind], "Wrong label count");
    if (witness)
      expect(nodes.at(witnessId).view == witness, "Label identity lost");
    if (kind == 0) {
      // TextBlock.ActualWidth may describe the text ink inside the assigned
      // slot.
      expect(nodes.at(witnessId).frame.width == 32 && witness.Width() == 32 &&
                 witness.ActualWidth() > 0 &&
                 witness.as<controls::TextBlock>().Text() != L"000",
             "Label update failed");
    }
    if (kind == 1)
      expect(witness.Opacity() < 1, "Opacity unchanged");
    if (kind == 3)
      expect(nodes.at(witnessId).frame.y > 0, "First keyed row did not move");
    if (kind == 4)
      expect(
          std::any_of(nodes.begin(), nodes.end(),
                      [](auto const &pair) { return pair.second.frame.x > 0; }),
          "Spring positions unchanged");
    if (kind == 6) {
      auto &canvas = nodes.at(1);
      expect(canvas.drawing && canvas.drawing->drawing &&
                 canvas.drawing->drawing->bitmap &&
                 canvas.drawing->drawing->commands.size() == 2,
             "Missing canvas drawing");
      auto x = canvas.drawing->drawing->commands.back().args[0];
      expect(std::abs(x - (148.f + 135.f * std::sin(frame * .055f))) < .1f,
             "Pointer position mismatch");
    }
    if (kind == 7)
      expect(std::wstring_view(witness.as<controls::TextBlock>().Text())
                     .find(L"revision 000000.") == std::wstring_view::npos,
             "Paragraph update failed");
  }
  void step() {
    float width = kind == 2 ? 640 + std::abs(int(frame % 80) - 40) * 4 : 800;
    auto start = now();
    if (baseline)
      baseline->resize(width);
    else {
      if (kind == 6)
        checked(perf_drag(host->handle->app, 1, frame));
      else
        perf_tick(frame);
      if (kind == 2)
        checked(eidos_windows_host_resize(host, width, 600));
      else
        checked(eidos_windows_host_drain(host));
    }
    window.Content().UpdateLayout();
    auto end = now();
    if (frame >= warmup) {
      elapsed[frame - warmup] = end - start;
      gap[frame - warmup] = start - previous;
    }
    previous = start;
    if (frame == 1 || frame == 2 || frame == warmup + samples - 1)
      verify(width);
    if (++frame == warmup + samples) {
      expect(root.DispatcherQueue().TryEnqueue([this] {
        try {
          advance();
        } catch (...) {
          fail(winrt::to_string(winrt::to_message()).c_str());
        }
      }),
             "Could not schedule next surface");
    }
  }
  void regressionChecks() {
    auto &h = *host->handle;
    auto &label = h.nodes.at(witnessId);
    auto &first = h.nodes.at(label.parent);
    auto &holder = h.nodes.at(first.parent);
    auto children = holder.content.Children();
    std::array<EidosCommand, 100> moves{};
    std::vector<xaml::UIElement> original(moves.size(),
                                          xaml::UIElement{nullptr});
    expect(children.Size() == moves.size(), "Unexpected keyed list size");
    for (auto const &[id, node] : h.nodes) {
      if (node.parent != int32_t(holder.id))
        continue;
      uint32_t index;
      expect(children.IndexOf(node.mounted(), index), "Detached keyed row");
      original[index] = node.mounted();
      // 73 is the inverse of 37 modulo 100. Row zero moves to slot 17.
      auto target = (index * 73 + 17) % 100;
      auto &move = moves[target];
      move.op = EIDOS_MOVE;
      move.parent = first.parent;
      move.id = id;
      move.index = target;
    }
    expect(original[0] == first.mounted(), "Unexpected first keyed row");
    expect(button.Focus(xaml::FocusState::Programmatic) &&
               eidos_focus::focused(&h) == button,
           "Could not focus keyed descendant");
    expect(reorder(h, moves.data(), moves.size()) == moves.size(),
           "Full keyed permutation was not consumed");
    root.UpdateLayout();
    expect(eidos_focus::focused(&h) == button, "Reorder lost focus");
    for (uint32_t i = 0; i < moves.size(); ++i) {
      auto expected = original[(37 * i + 71) % 100];
      expect(children.GetAt(i) == expected &&
                 h.nodes.at(moves[i].id).mounted() == expected,
             "Keyed order or identity changed");
    }

    EidosCommand style{};
    style.op = EIDOS_SET_APPEARANCE;
    style.id = witnessId;
    style.appearance.mask = eidos_appearance::Opacity | 128;
    style.appearance.opacity = .5f;
    h.apply(style);
    syncEnabled(h);
    expect(witness.Opacity() == .5 && !witness.IsHitTestVisible(),
           "Opacity or disabled state missing");
    style.appearance.mask |= eidos_appearance::BorderWidth;
    style.appearance.border_width = 1;
    h.apply(style);
    expect(label.decoration && label.mounted().Opacity() == .5 &&
               witness.Opacity() == 1 && !label.mounted().IsHitTestVisible(),
           "Decoration lost or doubled presentation state");
    style.appearance = {};
    h.apply(style);
    syncEnabled(h);
    expect(label.mounted().Opacity() == 1 && label.mounted().IsHitTestVisible(),
           "Clearing appearance did not restore defaults");

    auto height = [&] { return measure(&h, witnessId, 140, -1).height; };
    auto shortHeight = height();
    constexpr char paragraph[] = "This label must now wrap across several "
                                 "lines at the original measurement width.";
    EidosCommand edit{};
    edit.op = EIDOS_SET_TEXT;
    edit.id = witnessId;
    edit.text = {reinterpret_cast<const uint8_t *>(paragraph),
                 sizeof paragraph - 1};
    h.apply(edit);
    auto wrapped = height();
    expect(shortHeight > 0 && wrapped > shortHeight, "Stale text measurement");
    style.appearance.mask = eidos_appearance::FontSize;
    style.appearance.font_size = 36;
    h.apply(style);
    h.flush();
    expect(height() > wrapped, "Stale font measurement");
    window.Content(nullptr);
    eidos_windows_host_dispose(std::exchange(host, nullptr));
    std::fprintf(stderr,
                 "PASS: keyed order, focus, appearance and measurement\n");
    ExitProcess(0);
  }
  void advance() {
    if (kind == 6) {
      checked(perf_drag(host->handle->app, 2, frame));
      checked(eidos_windows_host_drain(host));
    }
    std::printf("{\"kind\":%u,\"embedded\":%s,\"ns\":[", kind,
                embedded ? "true" : "false");
    printTimes(elapsed);
    std::printf("],\"gap\":[");
    printTimes(gap);
    std::printf("],\"rendered_ns\":[");
    printTimes(renderedNs);
    std::puts(baseline ? "],\"native\":true}" : "]}");
    std::fflush(stdout);
    if (baseline) {
      xaml::Media::CompositionTarget::Rendering(rendering);
      xaml::Media::CompositionTarget::Rendered(rendered);
      baseline.reset();
      kind = 3;
      mount();
      auto &nodes = host->handle->nodes;
      button = controls::Button();
      button.Content(winrt::box_value(L"Focus"));
      nodes.at(nodes.at(witnessId).parent).content.Children().Append(button);
      root.UpdateLayout();
      expect(
          root.DispatcherQueue().TryEnqueue(
              winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
              [this] {
                try {
                  regressionChecks();
                } catch (...) {
                  fail(winrt::to_string(winrt::to_message()).c_str());
                }
              }),
          "Could not schedule regression checks");
      return;
    }
    window.Content(nullptr);
    eidos_windows_host_dispose(std::exchange(host, nullptr));
    witness = nullptr;
    root = nullptr;
    container = nullptr;
    sibling = nullptr;
    button = nullptr;
    if (++kind == 8) {
      if (embedded) {
        baseline = std::make_unique<NativeResize>();
        kind = 2;
        embedded = false;
      } else {
        kind = 0;
        embedded = true;
      }
    }
    mount();
  }
};
} // namespace
int wmain() {
  std::thread([] {
    Sleep(240000);
    fail("240 second watchdog expired");
  }).detach();
  try {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    xaml::Application::Start([](auto const &) { winrt::make<Benchmark>(); });
  } catch (...) {
    fail(winrt::to_string(winrt::to_message()).c_str());
  }
  fail("Unexpected application exit");
}
