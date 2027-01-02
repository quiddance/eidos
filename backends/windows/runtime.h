#pragma once
#include "host.h"
#include "scrim.h"
#include <cmath>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.Foundation.h>
namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
struct EidosInput;
struct EidosServices;
struct NativeDrawing;
struct Environment;
namespace eidos_suggestions { struct Binding; }
namespace eidos_otp {
struct Code;
}
namespace eidos_images {
struct Pool;
}
struct EidosHost : std::enable_shared_from_this<EidosHost> {
  struct Token {
    std::weak_ptr<EidosHost> host;
    uint32_t id;
  };
  struct Node {
    uint32_t id{}, kind{};
    int32_t parent = -1;
    xaml::FrameworkElement view{nullptr};
    controls::Grid decoration{nullptr};
    bool separator = false;
    controls::ProgressRing progressPeer{nullptr};
    xaml::ResourceDictionary placeholderResources{nullptr};
    bool disabled = false, navigationBack = false, listSelected = false;
    bool selectableText = false;
    bool fixedIconSize = false;
    bool plainInput = false, decorativeInk = false, placeholderOverride = false;
    bool observeComposition = false;
    winrt::event_token selectOnFocus{};
    bool plainTabEnabled = false;
    bool submitEnabled = false, contextMenu = false, overlayBlocked = false;
    uint32_t navigationKeys{};
    uint32_t defaultButton{}, cancelButton{};
    bool keyScope = false;
    uint32_t overlayKind{};
    int32_t opener = -1;
    controls::Border shield{nullptr};
    controls::Flyout flyout{nullptr};
    controls::ContentDialog dialog{nullptr};
    xaml::UIElement previousFocus{nullptr};
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer timer{nullptr};
    controls::FontIcon disclosure{nullptr};
    controls::TextBlock caption{nullptr};
    bool buttonObserved = false, buttonPending = false, buttonContent = false;
    bool buttonFeedback = false, middleClickEnabled = false, buttonAxHidden = false;
    xaml::Media::SolidColorBrush buttonForeground{nullptr};
    uint8_t buttonState = UINT8_MAX;
    std::shared_ptr<ScrimPress> scrim;
    void cancelScrim() {
      if (!scrim) return;
      scrim->reset();
      view.ReleasePointerCaptures();
    }
    std::shared_ptr<eidos_otp::Code> otp;
    std::shared_ptr<eidos_suggestions::Binding> suggestions;
    xaml::FrameworkElement mounted() const {
      if (decoration)
        return decoration;
      return view;
    }
    controls::Canvas content{nullptr};
    EidosNativeView native{};
    std::unique_ptr<Token> token;
    EidosFrame frame{};
    // XAML positions are relative to the parent, unlike Taffy's absolute frames.
    EidosFrame placed{0, NAN, NAN, NAN, NAN};
    uint64_t measuredEpoch{};
    float measuredWidth{};
    EidosUiSize natural{};
    EidosAppearance appearance{};
    std::string fontFamily;
    EidosVirtual metrics{};
    float drawingWidth = 0, drawingHeight = 0;
    std::shared_ptr<NativeDrawing> drawing;
    double physical = 0;
    bool scrolling = false;
  };
  EidosUi *app = nullptr;
  HWND owner = nullptr;
  std::vector<uint32_t> overlays;
  uint32_t modal{};
  void overlayEvent(uint32_t, uint32_t);
  bool dispatchingTab = false;
  bool stopped = false, applying = false, pumping = false;
  bool backgrounded = false;
  bool intrinsic = false, sizePending = false, servicePending = false;
  std::shared_ptr<struct EidosHover> hover;
  controls::Canvas root;
  xaml::Style secondaryTextStyle{nullptr}, focusBorderStyle{nullptr};
  controls::MenuBar bar{nullptr};
  xaml::Window window{nullptr};
  winrt::Microsoft::UI::Dispatching::DispatcherQueue queue =
      root.DispatcherQueue();
  std::unordered_map<uint32_t, Node> nodes;
  struct Reveal {
    uint32_t target;
    bool centered;
  };
  std::unordered_map<uint32_t, Reveal> reveals;
  std::unordered_map<uint32_t, uint32_t> iconGrids;
  bool revealPosted = false;
  void cancelReveals(uint32_t);
  void scheduleReveals();
  EidosNativeRegistry registry;
  std::shared_ptr<EidosInput> input;
  std::shared_ptr<Environment> environment;
  std::shared_ptr<EidosServices> services;
  std::shared_ptr<eidos_images::Pool> images;
  uint64_t textEpoch = 1;
  EidosUiSize size{}, notified{};
  EidosPreferredSizeChanged preferred = nullptr;
  EidosIntent intent = nullptr;
  void *context = nullptr;
  void start(EidosUi *, const EidosNativeRegistry *);
  void close();
  void lifecycle(uint32_t);
  void check(int32_t);
  void fail(const char *);
  void defer(std::function<void(EidosHost &)>);
  void flush();
  void create(const EidosCommand &);
  void cancelComposition(uint32_t);
  void remove(uint32_t);
  void apply(const EidosCommand &);
  void place(Node &);
  void resize(float, float, bool);
  void layout();
  void scroll(Node &);
  void service();
  void windowCommand(const EidosCommand &);
};
