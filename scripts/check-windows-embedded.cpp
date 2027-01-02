#include "host.h"
#include "controls.h"
#include "environment.h"
#include "windows-fixture-watchdog.h"
#include <cstring>
#include <filesystem>
#include <string_view>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Provider.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.XamlTypeInfo.h>
#include <winrt/Microsoft.Windows.ApplicationModel.Resources.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Xaml.Interop.h>
#include <winrt/Windows.UI.h>

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace dispatch = winrt::Microsoft::UI::Dispatching;

template <typename... Args>
static void trace(const char *format, Args... args) {
  if constexpr (sizeof...(args) == 0)
    std::fputs(format, stderr);
  else
    std::fprintf(stderr, format, args...);
  std::fputc('\n', stderr);
  std::fflush(stderr);
}
[[noreturn]] static void finish(int status, const char *message) {
  std::fprintf(stderr, "%s: %s\n", status ? "FAIL" : "PASS", message);
  std::fflush(stderr);
  if (status)
    OwnedFixtureWatchdog::fail(static_cast<UINT>(status));
  ExitProcess(status);
}
static void expect(bool condition, const char *message) {
  if (!condition)
    finish(1, message);
}
static void checkOptionalEvents() {
  using eidos_environment::optionalSubscription;
  auto unavailable = []() -> winrt::event_token {
    throw winrt::hresult_error(HRESULT_FROM_WIN32(ERROR_NOT_FOUND));
  };
  expect(!optionalSubscription("missing event", unavailable),
         "unavailable event returned a revocation token");
  auto token = optionalSubscription("available event", [] {
    return winrt::event_token{17};
  });
  expect(token && token->value == 17, "lost independent event registration");
  try {
    optionalSubscription("denied event", []() -> winrt::event_token {
      throw winrt::hresult_error(E_ACCESSDENIED);
    });
    finish(1, "unexpected subscription error was swallowed");
  } catch (winrt::hresult_error const &error) {
    auto detail = winrt::to_string(error.message());
    expect(error.code() == E_ACCESSDENIED &&
               detail.find("denied event") != std::string::npos &&
               detail.find("0x80070005") != std::string::npos,
           "missing operation in subscription failure");
  }
}

static void checked(int ok) {
  if (!ok)
    finish(1, eidos_windows_host_error());
}
static void checkSearchPresentation() {
  controls::AutoSuggestBox box;
  box.Text(L"draft");
  box.UpdateTextOnSelect(false);
  auto height = box.MaxSuggestionListHeight();
  constexpr char family[] = "Segoe Fluent Icons";
  constexpr char glyph[] = "\xee\x9c\xa1";
  EidosCommand command{};
  command.op = EIDOS_SET_QUERY_ICON;
  command.index = std::bit_cast<uint32_t>(14.f);
  command.text = {reinterpret_cast<const uint8_t *>(family), sizeof family - 1};
  command.label = {reinterpret_cast<const uint8_t *>(glyph), sizeof glyph - 1};
  eidos_controls::searchPresentation(box, command);
  auto icon = box.QueryIcon().as<controls::FontIcon>();
  expect(icon.Glyph() == L"\ue721" && icon.FontFamily().Source() == L"Segoe Fluent Icons" &&
             icon.FontSize() == 14 && !icon.IsTextScaleFactorEnabled() &&
             box.MaxSuggestionListHeight() == height, "incorrect custom search icon");
  controls::FontIcon decoration;
  decoration.MirroredWhenRightToLeft(true);
  command.op = EIDOS_WINDOWS_FONT_ICON;
  command.index = 13500;
  eidos_controls::decorativeFontIcon(decoration, command);
  expect(decoration.Glyph() == L"\ue721" && decoration.FontFamily().Source() == L"Segoe Fluent Icons" &&
             decoration.FontSize() == 13.5 && !decoration.IsTextScaleFactorEnabled() &&
             !decoration.MirroredWhenRightToLeft() && !decoration.IsHitTestVisible() &&
             !decoration.IsTabStop() && xaml::Automation::AutomationProperties::GetAccessibilityView(
                 decoration) == xaml::Automation::Peers::AccessibilityView::Raw,
         "decorative font icon changed its metrics or accessibility");
  command = {};
  command.op = EIDOS_SET_MAX_SUGGESTION_LIST_HEIGHT;
  command.index = std::bit_cast<uint32_t>(320.f);
  eidos_controls::searchPresentation(box, command);
  expect(box.MaxSuggestionListHeight() == 320 && box.QueryIcon() == icon &&
             box.Text() == L"draft" && !box.UpdateTextOnSelect(), "search presentation reset editor");
}

static void checkProgress() {
  using AX = xaml::Automation::AutomationProperties;
  using View = xaml::Automation::Peers::AccessibilityView;
  for (uint8_t orientation : {0, 1}) {
    uint8_t properties[4] = {orientation};
    EidosNativeView separator{};
    expect(eidos_controls::Separator::create(nullptr, {}, {properties, 4}, {}, &separator),
           "separator factory");
    auto line = separator.view;
    auto size = separator.measure(separator.state, 100, 100);
    expect(size.width == orientation && size.height == 1 - orientation, "separator size");
    expect(!line.IsHitTestVisible() && !line.IsTabStop() && !separator.request_focus(separator.state) &&
           AX::GetAccessibilityView(line) == View::Raw, "separator takes input or exposes a peer");
    properties[0] = 2;
    expect(!separator.update(separator.state, {properties, 4}), "invalid orientation accepted");
    separator.dispose(separator.state);
  }
  uint8_t data[12] = {4};
  EidosBytes bytes{data, sizeof data};
  EidosNativeView view{};
  expect(!eidos_controls::progress(nullptr, {}, bytes, {}, &view), "legacy progress accepted mode 4");
  expect(eidos_controls::progressOptions(nullptr, {}, bytes, {}, &view), "missing progress options");
  auto bar = view.view.as<controls::ProgressBar>();
  auto check = [&](bool running, bool hidden) {
    expect(bar.IsIndeterminate() == running && (AX::GetAccessibilityView(bar) == View::Raw) == hidden,
           "incorrect progress activity or automation visibility");
  };
  auto apply = [&](uint8_t mode, double value = 0) {
    data[0] = mode;
    std::memcpy(data + 4, &value, sizeof value);
    return view.update(view.state, bytes);
  };
  check(false, true);
  view.suspend(view.state, true);
  view.suspend(view.state, false);
  check(false, true);
  expect(apply(3), "decorative activity rejected");
  check(true, true);
  view.suspend(view.state, true);
  check(false, true);
  expect(apply(4), "pause rejected");
  view.suspend(view.state, false);
  check(false, true);
  expect(!apply(4, 0.5) && !apply(5), "invalid progress accepted");
  check(false, true);
  expect(apply(2, 0.5) && bar.Value() == 0.5, "decorative fraction rejected");
  check(false, true);
  expect(apply(0, 0.25) && bar.Value() == 0.25, "fraction did not recover");
  check(false, false);
  expect(apply(1), "indeterminate did not recover");
  check(true, false);
  view.dispose(view.state);
  expect(eidos_controls::ProgressRing::create(nullptr, {}, bytes, {}, &view), "ring factory");
  auto root = view.view.as<controls::Grid>();
  auto ring = root.Children().GetAt(0).as<controls::ProgressRing>();
  expect(!root.IsHitTestVisible() && !ring.IsTabStop() && !view.request_focus(view.state),
         "ring intercepts input");
  expect(ring.IsActive() && ring.IsIndeterminate(), "unknown activity");
  expect(apply(4) && !ring.IsActive() && ring.IsIndeterminate() &&
             AX::GetAccessibilityView(ring) != View::Raw, "static unknown ring");
  view.suspend(view.state, true);
  view.suspend(view.state, false);
  expect(!ring.IsActive() && apply(5) && AX::GetAccessibilityView(ring) == View::Raw,
         "static decorative ring");
  expect(!apply(6) && !apply(4, 0.5), "invalid ring accepted");
  expect(apply(0, 0.5) && !ring.IsIndeterminate() && ring.IsActive() &&
             ring.Value() == 50 && AX::GetAccessibilityView(ring) != View::Raw, "measured ring");
  view.dispose(view.state);
}

static controls::Button findButton(xaml::DependencyObject const &root, wchar_t const *id = nullptr) {
  using Tree = xaml::Media::VisualTreeHelper;
  if (auto button = root.try_as<controls::Button>())
    if (!id || xaml::Automation::AutomationProperties::GetAutomationId(button) == id)
      return button;
  for (int i = 0; i < Tree::GetChildrenCount(root); ++i)
    if (auto button = findButton(Tree::GetChild(root, i), id))
      return button;
  return nullptr;
}

static controls::TextBlock findLabel(xaml::DependencyObject const &root, wchar_t const *id) {
  using Tree = xaml::Media::VisualTreeHelper;
  if (auto text = root.try_as<controls::TextBlock>())
    if (xaml::Automation::AutomationProperties::GetAutomationId(text) == id)
      return text;
  for (int i = 0; i < Tree::GetChildrenCount(root); ++i)
    if (auto text = findLabel(Tree::GetChild(root, i), id))
      return text;
  return nullptr;
}

static void checkHeading(xaml::FrameworkElement const &root, wchar_t const *help, bool populated) {
  using AX = xaml::Automation::AutomationProperties;
  auto text = findLabel(root, L"details.heading");
  expect(text && text.Text() == L"Overview" && !text.IsTabStop() && !text.IsTextSelectionEnabled(), "passive heading changed");
  expect(text.IsTextScaleFactorEnabled() &&
             AX::GetHeadingLevel(text) == xaml::Automation::Peers::AutomationHeadingLevel::Level2,
         "heading semantics or default scaling changed");
  expect(AX::GetName(text) == (populated ? L"Overview, message available" : L"") &&
             AX::GetHelpText(text) == help, "incorrect heading name or help");
  expect(winrt::unbox_value<winrt::hstring>(controls::ToolTipService::GetToolTip(text)) ==
             L"Summary", "heading tooltip changed");
}

static void checkAccelerator(controls::Button const &button, wchar_t const *hint) {
  expect(xaml::Automation::AutomationProperties::GetAcceleratorKey(button) == hint,
         "incorrect button accelerator hint");
  auto expected = !*hint ? L"" : std::wstring_view(hint) == L"Ctrl+R" ? L"Check for updates" : L"Check again";
  expect(xaml::Automation::AutomationProperties::GetHelpText(button) == expected,
         "incorrect retained button help");
}

static xaml::Media::SolidColorBrush checkInk(controls::Button const &button, bool enabled,
                                            uint32_t rgba) {
  expect(button.IsEnabled() == enabled, "incorrect button enabled state");
  expect(xaml::Automation::Peers::ButtonAutomationPeer(button).GetName() == L"Refresh",
         "button palette changed the spoken label");
  auto local = button.ReadLocalValue(controls::Control::ForegroundProperty())
                   .as<xaml::Media::SolidColorBrush>();
  auto color = local.Color();
  expect(color.R == (rgba >> 24) && color.G == ((rgba >> 16) & 255) &&
             color.B == ((rgba >> 8) & 255) && color.A == (rgba & 255),
         "incorrect button foreground color");
  return local;
}

static winrt::Windows::UI::Color labelInk(controls::Button const &button) {
  auto content = button.Content().as<controls::Canvas>();
  auto label = content.Children().GetAt(0).as<controls::TextBlock>();
  auto glyph = content.Children().GetAt(1).as<controls::TextBlock>();
  expect(label.IsTextScaleFactorEnabled() && !glyph.IsTextScaleFactorEnabled(),
         "fixed glyph scaling must be local to that glyph");
  return label.Foreground().as<xaml::Media::SolidColorBrush>().Color();
}

static void checkFeedback(controls::Button const &button, bool enabled) {
  auto resources = button.Resources();
  auto check = [&](wchar_t const *name, uint32_t rgba) {
    auto key = winrt::box_value(name);
    expect(resources.HasKey(key) == enabled, "unexpected feedback resource");
    if (enabled) {
      auto color = resources.Lookup(key).as<xaml::Media::SolidColorBrush>().Color();
      expect(color.R == (rgba >> 24) && color.G == ((rgba >> 16) & 255) &&
                 color.B == ((rgba >> 8) & 255) && color.A == (rgba & 255),
             "incorrect button feedback color");
    }
  };
  for (auto key : {L"ButtonBackgroundPointerOver", L"SubtleButtonBackgroundPointerOver"})
    check(key, 0x10203040);
  for (auto key : {L"ButtonBackgroundPressed", L"SubtleButtonBackgroundPressed"})
    check(key, 0x50607080);
  for (auto key : {L"ButtonBackgroundDisabled", L"SubtleButtonBackgroundDisabled"})
    check(key, 0);
  expect(winrt::unbox_value<winrt::hstring>(controls::ToolTipService::GetToolTip(button)) ==
             L"Reload", "button tooltip changed");
}

static void checkFill(xaml::FrameworkElement const &root, bool inside) {
  using Tree = xaml::Media::VisualTreeHelper;
  auto canvas = Tree::GetParent(findButton(root)).as<controls::Canvas>();
  auto grid = Tree::GetParent(canvas).as<controls::Grid>();
  auto layers = grid.Children();
  expect(layers.Size() == (inside ? 3u : 2u), "unexpected surface layers");
  auto alpha = [](auto const &panel) {
    return panel.Background().template as<xaml::Media::SolidColorBrush>().Color().A;
  };
  expect(alpha(canvas) == (inside ? 0 : 0x1a), "incorrect canvas fill");
  auto outline = layers.GetAt(layers.Size() - 1).as<controls::Border>();
  expect(outline.BorderThickness().Left == 1, "missing outline");
  if (inside) {
    auto fill = layers.GetAt(0).as<controls::Border>();
    expect(!fill.IsHitTestVisible() && alpha(fill) == 0x1a &&
               fill.BackgroundSizing() == controls::BackgroundSizing::InnerBorderEdge &&
               fill.BorderThickness().Left == 1 && fill.CornerRadius().TopLeft == 6,
           "incorrect inner border fill");
  }
}

struct Surface {
  EidosWindowsHost *host{};
  xaml::FrameworkElement root{nullptr};
  unsigned sizes{}, intents{};
  EidosUiSize last{};
  const char *name{};
  void mount(controls::StackPanel const &parent, const char *label) {
    name = label;
    trace("%s creating host", name);
    host = eidos_windows_host_create(nullptr, nullptr, nullptr);
    checked(host != nullptr);
    root = eidos_windows_root(host);
    expect(root != nullptr, "missing XAML root");
    checked(eidos_windows_host_lifecycle(host, EIDOS_LAUNCH));
    if (!std::strcmp(label, "one")) measure(180);
    parent.Children().Append(root);
    trace("%s mounted", name);
    checked(eidos_windows_host_callbacks(
        host, this,
        [](void *context, EidosUiSize size) {
          auto &self = *static_cast<Surface *>(context);
          expect(self.host != nullptr, "size after disposal");
          self.last = size;
          ++self.sizes;
          trace("%s preferred #%u %.1f x %.1f", self.name, self.sizes,
                size.width, size.height);
        },
        [](void *context, EidosBytes bytes) {
          auto &self = *static_cast<Surface *>(context);
          expect(self.host != nullptr, "intent after disposal");
          expect(bytes.len == 7 && !std::memcmp(bytes.data, "refresh", 7),
                 "incorrect intent");
          ++self.intents;
          trace("%s refresh intent #%u", self.name, self.intents);
        }));
  }
  float measure(float width) {
    EidosUiSize size{};
    checked(eidos_windows_host_measure(host, width, &size));
    expect(size.width == width && size.height > 0, "invalid intrinsic size");
    trace("%s measure %.1f x %.1f", name, width, size.height);
    return size.height;
  }
  void snapshot(std::string_view value) {
    trace("%s snapshot %zu bytes", name, value.size());
    checked(eidos_windows_host_snapshot(
        host, {reinterpret_cast<const uint8_t *>(value.data()), value.size()}));
  }
  void dispose() {
    trace("%s disposing", name);
    auto *previous = std::exchange(host, nullptr);
    eidos_windows_host_dispose(previous);
  }
};

struct Smoke : xaml::ApplicationT<Smoke, xaml::Markup::IXamlMetadataProvider> {
  xaml::XamlTypeInfo::XamlControlsXamlMetaDataProvider metadata;
  xaml::Window window{nullptr};
  controls::StackPanel panel{nullptr};
  Surface one, two;
  float empty{}, wrapped{};
  unsigned attempts{};
  static constexpr std::string_view message =
      "A paragraph with enough words to wrap at a narrow proposed width. "
      "The preferred height should grow as soon as the available width "
      "decreases.";

  Smoke() {
    trace("Application constructed");
    ResourceManagerRequested(
        [](auto const &, xaml::ResourceManagerRequestedEventArgs const &args) {
          wchar_t executable[MAX_PATH];
          auto n = GetModuleFileNameW(nullptr, executable, MAX_PATH);
          expect(n && n < MAX_PATH, "cannot resolve executable directory");
          auto pri = std::filesystem::path(executable).parent_path() /
                     L"Microsoft.UI.Xaml.Controls.pri";
          trace("Loading %ls", pri.c_str());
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

  void later(void (Smoke::*step)()) {
    expect(panel.DispatcherQueue().TryEnqueue(
               dispatch::DispatcherQueuePriority::Low,
               [this, step] {
                 try {
                   (this->*step)();
                 } catch (...) {
                   finish(1, winrt::to_string(winrt::to_message()).c_str());
                 }
               }),
           "could not schedule smoke step");
  }
  void OnLaunched(xaml::LaunchActivatedEventArgs const &) {
    try {
      trace("OnLaunched, loading XAML controls");
      UnhandledException(
          [](auto const &, xaml::UnhandledExceptionEventArgs const &error) {
            trace("Unhandled XAML exception 0x%08x",
                  static_cast<unsigned>(error.Exception().value));
            finish(1, winrt::to_string(error.Message()).c_str());
          });
      Resources().MergedDictionaries().Append(
          controls::XamlControlsResources{});
      trace("Creating XAML window");
      window = xaml::Window();
      panel = controls::StackPanel();
      window.Content(panel);
      checkSearchPresentation();
      checkProgress();
      one.mount(panel, "one");
      two.mount(panel, "two");
      window.Activate();
      trace("Window activated");
      later(&Smoke::measureBoth);
    } catch (...) {
      finish(1, winrt::to_string(winrt::to_message()).c_str());
    }
  }
  void measureBoth() {
    expect(one.root != two.root && one.root.XamlRoot() && two.root.XamlRoot(),
           "roots must be distinct and attached");
    empty = one.measure(180);
    expect(one.last.height == empty, "Loaded did not notify the attached size");
    one.sizes = 0;
    expect(two.measure(180) == empty, "different initial heights");
    checkFill(one.root, true);
    checkHeading(one.root, L"Ready", false);
    auto button = findButton(one.root);
    checkFeedback(button, true);
    checkAccelerator(button, L"Ctrl+R");
    auto initialInk = checkInk(button, false, 0x183452ff);
    auto disabledInk = labelInk(button);
    one.snapshot("Loading\xe2\x80\xa6");
    one.measure(180);
    auto selectable = findLabel(one.root, L"details.message");
    expect(selectable && selectable.IsTabStop() && selectable.IsTextSelectionEnabled(),
           "message cannot be selected");
    expect(findButton(one.root) == button && checkInk(button, false, 0x385a7ccc) == initialInk,
           "disabled palette update replaced the button or its foreground brush");
    checkInk(findButton(two.root), false, 0x183452ff);
    expect(labelInk(button) == disabledInk && labelInk(findButton(two.root)) == disabledInk,
           "disabled label inherited the enabled palette");
    one.snapshot(message);
    float wide = one.measure(480);
    EidosHorizontalOverflow overflow{-1, -1};
    checked(eidos_windows_host_horizontal_overflow(one.host, &overflow));
    expect(overflow.left == 0 && overflow.right == 0, "wide surface overflows");
    wrapped = one.measure(180);
    checkFill(one.root, false);
    checkHeading(one.root, L"Read message", true);
    expect(selectable.TextAlignment() == xaml::TextAlignment::Center,
           "message lost paragraph alignment");
    selectable.SelectAll();
    expect(findLabel(one.root, L"details.message") == selectable &&
               !selectable.Text().empty() && selectable.SelectedText() == selectable.Text(),
           "message selection failed after update");
    expect(findButton(one.root) == button, "feedback replaced native button");
    expect(checkInk(button, true, 0x385a7ccc) == initialInk && button.Foreground() == initialInk,
           "enabling did not restore the updated foreground");
    checkFeedback(button, false);
    checkAccelerator(button, L"Ctrl+Shift+R");
    checkAccelerator(findButton(two.root), L"Ctrl+R");
    checkFeedback(findButton(two.root), true);
    expect(wrapped > wide && wide > empty, "conditional text did not wrap");
    expect(two.measure(180) == empty, "snapshot leaked to sibling");
    later(&Smoke::activate);
  }
  void activate() {
    expect(one.sizes == 1 && one.last.height == wrapped,
           "preferred size did not coalesce");
    one.snapshot({});
    expect(one.measure(180) == empty, "hidden row still contributes height");
    checkFill(one.root, true);
    auto button = findButton(one.root);
    expect(button != nullptr, "missing Refresh button");
    expect(button.IsEnabled() &&
               button.ReadLocalValue(controls::Control::ForegroundProperty()) ==
                   xaml::DependencyProperty::UnsetValue(),
           "clearing the foreground did not restore the native default");
    checkFeedback(button, true);
    checkAccelerator(button, L"Ctrl+R");
    for (auto const &root : {one.root, two.root}) {
      auto refresh = findButton(root);
      expect(refresh && xaml::Automation::AutomationProperties::GetAutomationId(refresh) ==
                 L"details.refresh", "lost host-scoped button identity");
      expect(xaml::Automation::Peers::ButtonAutomationPeer(refresh).GetName() == L"Refresh",
             "automation identifier replaced the spoken label");
    }
    trace("Invoking Refresh through its automation peer");
    xaml::Automation::Peers::ButtonAutomationPeer(button).Invoke();
    expect(!one.intents, "intent delivered synchronously");
    later(&Smoke::teardown);
  }
  void teardown() {
    if (!one.intents && !two.intents && ++attempts < 16) {
      later(&Smoke::teardown);
      return;
    }
    expect(one.intents == 1 && !two.intents, "intent routed to wrong surface");
    expect(one.sizes == 2 && one.last.height == empty,
           "missing size change on hide");
    one.snapshot("clear");
    one.measure(180);
    checkHeading(one.root, L"", true);
    checkAccelerator(findButton(one.root), L"");
    checkAccelerator(findButton(two.root), L"Ctrl+R");
    one.snapshot(message);
    expect(one.measure(180) == wrapped && one.sizes == 2,
           "size was not deferred");
    one.dispose();
    panel.Children().RemoveAt(0);
    two.snapshot(message);
    later(&Smoke::verify);
  }
  void verify() {
    expect(two.root.XamlRoot() && two.measure(180) == wrapped &&
               two.last.height == wrapped && one.sizes == 2,
           "sibling or disposal failed");
    checked(eidos_windows_host_resize(two.host, 300, 100));
    two.snapshot({});
    expect(two.root.Height() == 100, "fixed viewport changed with content");
    checked(eidos_windows_host_resize(two.host, 300, 300));
    // No dispatcher turn, host drain or caller-side layout between the
    // snapshot and the visual tree walk. Exercise remount as well.
    expect(two.root.IsLoaded() && two.root.XamlRoot(), "scroll surface detached");
    for (int attempt = 0; attempt < 2; ++attempt) {
      expect(!findButton(two.root, L"details.inspect"), "stale scroll child");
      two.snapshot("More details");
      auto child = findButton(two.root, L"details.inspect");
      using AX = xaml::Automation::AutomationProperties;
      expect(child && AX::GetAutomationId(child) == L"details.inspect" &&
                 AX::GetName(child) == L"Inspect" && child.IsEnabled() &&
                 child.Visibility() == xaml::Visibility::Visible &&
                 child.ActualWidth() > 0 && child.ActualHeight() > 0,
             "new scroll child not realized on snapshot return");
      two.snapshot({});
    }
    expect(!findButton(two.root, L"details.inspect"), "removed scroll child still attached");
    panel.Children().Clear();
    two.dispose();
    finish(0, "WinUI embedded roots, wrapping, isolation, intent and deferred "
              "disposal");
  }
};

int wmain() {
  trace("Starting WinUI embedded smoke");
  OwnedFixtureWatchdog watchdog;
  try {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    checkOptionalEvents();
    trace("STA initialized, entering Application::Start");
    xaml::Application::Start([](auto const &) { winrt::make<Smoke>(); });
  } catch (...) {
    finish(1, winrt::to_string(winrt::to_message()).c_str());
  }
  finish(1, "application exited before verification");
}
