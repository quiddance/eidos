#define EIDOS_HOST_EXPORTS
#include "ApplicationNative.h"
#include "canvas.h"
#include "controls.h"
#include "environment.h"
#include "field_keys.h"
#include "interactions.h"
#include "hover.h"
#include "otp.h"
#include "runtime.h"
#include <algorithm>
#include <limits>
#include <optional>
#include <stdexcept>
#include <vector>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Windows.Foundation.Collections.h>

static thread_local std::string lastError;
static std::string bytes(EidosBytes value) {
  return value.len ? std::string(reinterpret_cast<const char *>(value.data),
                                 value.len)
                   : std::string();
}
static winrt::hstring wide(EidosBytes value) {
  if (!value.len)
    return {};
  return winrt::to_hstring(std::string_view(
      reinterpret_cast<const char *>(value.data), value.len));
}
static void check(EidosUi *app, int status) {
  if (!status)
    throw std::runtime_error(bytes(eidos_ui_last_error(app)));
}
#include "system_services.h"

static void recordException() noexcept {
  try {
    throw;
  } catch (winrt::hresult_error const &e) {
    lastError = winrt::to_string(e.message());
  } catch (std::exception const &e) {
    lastError = e.what();
  } catch (...) {
    lastError = "Eidos host error";
  }
  OutputDebugStringA(lastError.c_str());
}
void EidosHost::check(int32_t ok) { ::check(app, ok); }
void EidosHost::fail(const char *message) {
  lastError = message;
  OutputDebugStringA(message);
}
void EidosHost::defer(std::function<void(EidosHost &)> work) {
  queue.TryEnqueue([weak = weak_from_this(), work = std::move(work)]() mutable {
    auto host = weak.lock();
    if (!host || host->stopped)
      return;
    try {
      if (host->applying || host->pumping)
        host->defer(std::move(work));
      else
        work(*host);
    } catch (...) {
      recordException();
    }
  });
}
void EidosHost::service() {
  if (servicePending)
    return;
  servicePending = true;
  defer([](EidosHost &h) {
    h.servicePending = false;
    h.services->drain(h.app);
    if (!h.stopped) h.flush();
  });
}
void EidosHost::start(EidosUi *application, const EidosNativeRegistry *custom) {
  app = application;
  if (!app || !queue || !queue.HasThreadAccess())
    throw std::runtime_error("A WinUI UI thread and application are required");
  if (custom)
    registry = *custom;
  else
    eidos_register_application_extensions(&registry);
  images = std::make_shared<eidos_images::Pool>();
  registerBuiltins(registry, images.get());
  input = std::make_shared<EidosInput>(this);
  environment = std::make_shared<Environment>(*this);
  services = std::make_shared<EidosServices>(app, owner);
  services->root = root;
  services->selectCopy = [weak = weak_from_this()](EidosServices::Request const &r) {
    auto h = weak.lock();
    if (!h || h->stopped || !h->queue.HasThreadAccess())
      return false;
    auto target = [&]() -> controls::TextBlock {
      if (r.cancelled || h->stopped)
        return nullptr;
      auto it = h->nodes.find(r.target);
      if (it == h->nodes.end())
        return nullptr;
      auto const &n = it->second;
      if (n.kind != EIDOS_UI_TEXT || !n.selectableText || n.disabled ||
          !eidos_focus::enabled(h.get(), n) || !eidos_focus::active(h.get(), n.view))
        return nullptr;
      auto label = n.view.try_as<controls::TextBlock>();
      if (!label || !label.IsLoaded() || !label.IsTextSelectionEnabled())
        return nullptr;
      return label;
    };
    auto label = target();
    return label && eidos_select_copy::run(label, [&] { return target() == label; });
  };
  services->schedule = [weak = weak_from_this()](std::function<void()> fn) {
    if (auto h = weak.lock())
      h->defer([fn = std::move(fn)](EidosHost &) { fn(); });
  };
  services->notify = [weak = weak_from_this(), dispatcher = queue] {
    dispatcher.TryEnqueue([weak] {
      if (auto h = weak.lock(); h && !h->stopped)
        h->service();
    });
  };
  check(eidos_ui_set_waker(
      app,
      [](void *ptr) {
        try {
          static_cast<EidosHost *>(ptr)->defer([](EidosHost &h) {
            h.check(eidos_ui_dispatch(h.app));
            h.flush();
          });
        } catch (...) {
          recordException();
        }
      },
      this));
  uint32_t caps[] = {1, 1u | (bar ? 2u : 0u) | (window ? 4u : 0u)};
  check(eidos_ui_host_capabilities(
      app, {reinterpret_cast<uint8_t *>(caps), sizeof caps}));
  environment->report(*this);
  flush();
}
void EidosHost::close() {
  if (std::exchange(stopped, true))
    return;
  if (hover) {
    try {
      hover->detach();
    } catch (...) {
      recordException();
    }
  }
  preferred = nullptr;
  intent = nullptr;
  if (app) {
    if (!eidos_ui_lifecycle(app, EIDOS_CLOSING))
      lastError = bytes(eidos_ui_last_error(app));
    eidos_ui_clear_waker(app);
  }
  if (services) {
    try {
      services->close();
    } catch (...) {
      recordException();
    }
  }
  environment.reset();
  if (input) {
    try {
      input->close();
    } catch (...) {
      recordException();
    }
  }
  if (images)
    images->close();
  for (auto &[id, n] : nodes) {
    n.cancelScrim();
  if (n.suggestions) n.view.as<controls::AutoSuggestBox>().IsSuggestionListOpen(false);
    if (n.timer) n.timer.Stop();
    if (n.flyout) n.flyout.Hide();
    if (n.dialog) n.dialog.Hide();
    if (n.native.dispose) {
      try {
        n.native.dispose(n.native.state);
      } catch (...) {
        recordException();
      }
    }
    n.token.reset();
  }
  nodes.clear();
  if (app)
    eidos_ui_destroy(std::exchange(app, nullptr));
  root.Children().Clear();
}

static uint8_t submitModifiers(uint8_t unavailable = 0) {
  BYTE keys[256]{};
  if (!GetKeyboardState(keys)) return unavailable;
  return ((keys[VK_SHIFT] & 128) ? 1 : 0) | ((keys[VK_CONTROL] & 128) ? 2 : 0) |
         ((keys[VK_MENU] & 128) ? 4 : 0) | (((keys[VK_LWIN] | keys[VK_RWIN]) & 128) ? 8 : 0);
}

static void sendControl(std::weak_ptr<EidosHost> weak, uint32_t id,
                        uint32_t kind, std::string text = {},
                        uint8_t checked = 0) {
  auto h = weak.lock();
  if (!h || h->stopped || h->applying || !h->nodes.contains(id))
    return;
  try {
    if ((kind == EIDOS_TEXT_EDIT || kind == EIDOS_COMPOSITION) &&
        h->nodes.at(id).observeComposition &&
        (h->nodes.at(id).disabled || !eidos_focus::active(h.get(), h->nodes.at(id).view)))
      return;
    if (kind == EIDOS_TEXT_EDIT && h->input->shortcuts->composition.isPreedit(id))
      checked = 1;
    h->check(eidos_ui_event(
        h->app, id, kind,
        {reinterpret_cast<const uint8_t *>(text.data()), text.size()},
        checked));
    h->flush();
  } catch (...) {
    recordException();
  }
}
void EidosHost::cancelComposition(uint32_t id) {
  input->shortcuts->composition.remove(id);
}
void eidos_shortcuts::Coordinator::compositionStarted(uint32_t id) {
  sendControl(host->weak_from_this(), id, EIDOS_COMPOSITION, {}, 1);
}
#include "suggestions.h"
static void extensionEvent(void *context, EidosBytes value, bool invalidate) {
  auto &token = *static_cast<EidosHost::Token *>(context);
  if (auto h = token.host.lock(); h && !h->stopped) {
    h->defer(
        [id = token.id, payload = bytes(value), invalidate](EidosHost &host) {
          if (!host.nodes.contains(id))
            return;
          if (invalidate)
            host.check(eidos_ui_invalidate_node(host.app, id));
          else
            host.check(eidos_ui_extension_event(
                host.app, id,
                {reinterpret_cast<const uint8_t *>(payload.data()),
                 payload.size()}));
          host.flush();
        });
  }
}
// Use the Fluent glyphs from WinUI's default symbol font. Only navigation
// arrows are directional. Other symbols should read the same in RTL.
static controls::FontIcon nativeIcon(std::string const &key) {
  static constexpr std::pair<std::string_view, wchar_t const *> glyphs[] = {
      {"add", L"\uE710"}, {"remove", L"\uE738"}, {"close", L"\uE711"},
      {"search", L"\uE721"}, {"settings", L"\uE713"}, {"back", L"\uE72B"},
      {"forward", L"\uE72A"}, {"check", L"\uE8FB"}, {"delete", L"\uE74D"},
      {"disclosure-end", L"\uE76C"}, {"disclosure-down", L"\uE70D"},
      {"note", L"\uE70B"}, {"checklist", L"\uE9D5"}, {"link", L"\uE71B"},
      {"more", L"\uE712"}};
  controls::FontIcon icon;
  for (auto [name, glyph] : glyphs)
    if (name == key) {
      icon.Glyph(glyph);
      break;
    }
  icon.MirroredWhenRightToLeft(key == "back" || key == "forward" || key == "disclosure-end");
  return icon;
}

static void enableMiddleClick(EidosHost &host, EidosHost::Node &node) {
  if ((node.kind != EIDOS_UI_BUTTON && node.kind != EIDOS_UI_CONTENT_BUTTON) ||
      std::exchange(node.middleClickEnabled, true))
    return;
  using Args = xaml::Input::PointerRoutedEventArgs;
  using Device = winrt::Microsoft::UI::Input::PointerDeviceType;
  auto button = node.view.as<controls::Primitives::ButtonBase>();
  auto pressed = std::make_shared<std::optional<uint32_t>>();
  auto cancel = [pressed](auto const &, Args const &args) {
    if (*pressed == args.Pointer().PointerId())
      pressed->reset();
  };
  // Do not capture or request focus. Leaving the row cancels this gesture.
  button.PointerCanceled(cancel);
  button.PointerCaptureLost(cancel);
  button.PointerExited(cancel);
  button.Unloaded([pressed](auto const &, auto const &) { pressed->reset(); });
  button.IsEnabledChanged([pressed](auto const &, auto const &) { pressed->reset(); });
  auto route = [weak = host.weak_from_this(), id = node.id, pressed](
                   auto const &sender, Args const &args, bool down) {
    auto pointer = args.Pointer();
    if (pointer.PointerDeviceType() != Device::Mouse)
      return;
    bool armed = *pressed == pointer.PointerId();
    pressed->reset();
    auto h = weak.lock();
    if (!h || h->stopped || h->applying || (!down && !armed))
      return;
    auto it = h->nodes.find(id);
    if (it == h->nodes.end() || it->second.view != sender || it->second.disabled ||
        !eidos_focus::active(h.get(), it->second.view))
      return;
    auto const &view = it->second.view;
    auto point = args.GetCurrentPoint(view);
    auto properties = point.Properties();
    auto kind = properties.PointerUpdateKind();
    using Update = decltype(kind);
    if (kind != (down ? Update::MiddleButtonPressed : Update::MiddleButtonReleased) ||
        properties.IsLeftButtonPressed() || properties.IsRightButtonPressed())
      return;
    auto pos = point.Position();
    if (pos.X < 0 || pos.Y < 0 || pos.X >= view.ActualWidth() ||
        pos.Y >= view.ActualHeight())
      return;
    args.Handled(true);
    if (down)
      *pressed = pointer.PointerId();
    else
      sendControl(weak, id, EIDOS_MIDDLE_CLICK);
  };
  button.PointerPressed([route](auto const &s, Args const &a) { route(s, a, true); });
  button.PointerReleased([route](auto const &s, Args const &a) { route(s, a, false); });
}

static void observeButton(EidosHost &host, EidosHost::Node &node) {
  if (std::exchange(node.buttonObserved, true))
    return;
  auto notify = [weak = host.weak_from_this(), id = node.id]() {
    auto h = weak.lock();
    if (!h || h->stopped || !h->nodes.contains(id) ||
        std::exchange(h->nodes.at(id).buttonPending, true))
      return;
    h->defer([id](EidosHost &owner) {
      auto it = owner.nodes.find(id);
      if (it == owner.nodes.end())
        return;
      auto &n = it->second;
      n.buttonPending = false;
      auto button = n.view.as<controls::Primitives::ButtonBase>();
      uint8_t state = button.IsEnabled() ? (button.IsPointerOver() ? 1 : 0) |
                                               (button.IsPressed() ? 2 : 0)
                                         : 4;
      if (std::exchange(n.buttonState, state) != state) {
        owner.check(eidos_ui_event(owner.app, id, EIDOS_BUTTON_STATE, {}, state));
        owner.flush();
      }
    });
  };
  using Base = controls::Primitives::ButtonBase;
  for (auto property : {Base::IsPointerOverProperty(), Base::IsPressedProperty(),
                        controls::Control::IsEnabledProperty()})
    node.view.RegisterPropertyChangedCallback(
        property, [notify](auto const &, auto const &) { notify(); });
  notify();
}

void EidosHost::create(EidosCommand const &c) {
  auto [it, inserted] = nodes.try_emplace(c.id);
  if (!inserted)
    throw std::runtime_error("Duplicate node");
  auto &n = it->second;
  n.kind = c.kind;
  n.id = c.id;
  n.parent = c.parent;
  auto weak = weak_from_this();
  auto id = c.id;
  switch (c.kind) {
  case EIDOS_UI_COLUMN:
  case EIDOS_UI_ROW:
  case EIDOS_UI_STACK:
  case EIDOS_UI_CANVAS: {
    n.content = controls::Canvas();
    n.view = n.content;
    if (n.kind == EIDOS_UI_CANVAS) {
      n.content.Background(
          xaml::Media::SolidColorBrush(winrt::Windows::UI::Color{}));
      n.drawing = std::make_shared<NativeDrawing>();
    }
    break;
  }
  case EIDOS_UI_SCRIM: {
    controls::Canvas shield;
    shield.Background(xaml::Media::SolidColorBrush(winrt::Windows::UI::Color{}));
    shield.IsTabStop(false);
    shield.AllowFocusOnInteraction(false);
    auto press = n.scrim = std::make_shared<ScrimPress>();
    auto admitted = [weak, id](auto const &sender) {
      auto host = weak.lock();
      if (!host || host->stopped || host->applying)
        return false;
      auto it = host->nodes.find(id);
      return it != host->nodes.end() && it->second.view == sender &&
             it->second.view.IsLoaded() &&
             eidos_focus::enabled(host.get(), it->second) &&
             eidos_focus::active(host.get(), it->second.view);
    };
    shield.PointerPressed([admitted, press](auto const &sender, auto const &args) {
      args.Handled(true);
      auto pointer = args.Pointer();
      if (!admitted(sender) || !press->begin(pointer.PointerId()))
        return;
      if (!sender.template as<xaml::UIElement>().CapturePointer(pointer))
        press->cancel(pointer.PointerId());
    });
    shield.PointerReleased([weak, id, admitted, press](auto const &sender, auto const &args) {
      args.Handled(true);
      auto pointer = args.Pointer();
      if (!press->finish(pointer.PointerId()))
        return;
      // Releasing capture can synchronously deliver PointerCaptureLost.
      auto view = sender.template as<xaml::UIElement>();
      bool canceled = args.GetCurrentPoint(view).Properties().IsCanceled();
      view.ReleasePointerCapture(pointer);
      if (!canceled && admitted(sender))
        sendControl(weak, id, EIDOS_CLICK);
    });
    auto cancel = [press](auto const &, auto const &args) {
      args.Handled(true);
      press->cancel(args.Pointer().PointerId());
    };
    shield.PointerCanceled(cancel);
    shield.PointerCaptureLost(cancel);
    shield.Unloaded([press](auto const &, auto const &) { press->reset(); });
    auto consume = [](auto const &, auto const &args) { args.Handled(true); };
    shield.PointerWheelChanged(consume);
    shield.Tapped(consume);
    shield.RightTapped(consume);
    n.view = shield;
    break;
  }
  case EIDOS_UI_TEXT: {
    controls::TextBlock v;
    if (c.text.len)
      v.Text(wide(c.text));
    v.TextWrapping(xaml::TextWrapping::Wrap);
    if (c.checked) {
      n.selectableText = true;
      v.IsTextSelectionEnabled(true);
      v.IsTabStop(true);
      // Leave handled keys and the native Copy command to TextBlock.
      v.KeyDown([](auto const &sender, xaml::Input::KeyRoutedEventArgs const &args) {
        BYTE keys[256];
        if (args.Handled() || uint32_t(args.Key()) != 'A' || !GetKeyboardState(keys) ||
            !(keys[VK_CONTROL] & 128) ||
            ((keys[VK_SHIFT] | keys[VK_MENU] | keys[VK_LWIN] | keys[VK_RWIN]) & 128))
          return;
        auto label = sender.template as<controls::TextBlock>();
        if (label.IsTextSelectionEnabled()) {
          label.SelectAll();
          args.Handled(true);
        }
      });
    }
    n.view = v;
    break;
  }
  case EIDOS_UI_BADGE: {
    controls::ContentControl v;
    v.Content(winrt::box_value(wide(c.text)));
    v.IsTabStop(false);
    v.Padding({7, 2, 7, 2});
    v.HorizontalContentAlignment(xaml::HorizontalAlignment::Center);
    v.VerticalContentAlignment(xaml::VerticalAlignment::Center);
    n.view = v;
    eidos_appearance::badgeDefaults(v, 0);
    break;
  }
  case EIDOS_UI_SEARCH_FIELD: {
    controls::AutoSuggestBox v;
    v.PlaceholderText(wide(c.label));
    v.QueryIcon(controls::SymbolIcon(controls::Symbol::Find));
    v.Text(wide(c.text));
    v.TextChanged([weak, id](controls::AutoSuggestBox const &box,
                             controls::AutoSuggestBoxTextChangedEventArgs const &args) {
      if (args.Reason() == controls::AutoSuggestionBoxTextChangeReason::UserInput &&
          args.CheckCurrent())
        sendControl(weak, id, EIDOS_TEXT_EDIT, winrt::to_string(box.Text()));
    });
    v.QuerySubmitted([weak, id](auto const &, auto const &args) {
      auto h = weak.lock();
      if (!h || h->stopped || h->applying || !h->nodes.contains(id)) return;
      if (h->nodes.at(id).suggestions && args.ChosenSuggestion()) {
        eidos_suggestions::selection(*h, id, args.ChosenSuggestion(), EIDOS_SUGGESTION_SUBMITTED);
        return;
      }
      if (h->nodes.at(id).submitEnabled && !h->input->shortcuts->composition.blockCommand(id))
        sendControl(weak, id, EIDOS_SUBMIT, {}, submitModifiers());
    });
    n.view = v;
    break;
  }
  case EIDOS_UI_NUMBER_FIELD:
  case EIDOS_UI_INPUT: {
    controls::TextBox v;
    if (c.kind == EIDOS_UI_NUMBER_FIELD) {
      xaml::Input::InputScope scope;
      xaml::Input::InputScopeName name;
      name.NameValue(c.index ? xaml::Input::InputScopeNameValue::Number
                             : xaml::Input::InputScopeNameValue::Digits);
      scope.Names().Append(name);
      v.InputScope(scope);
    }
    v.Text(wide(c.text));
    v.PlaceholderText(wide(c.label));
    // Publish the new text before a subsequent command reads the signal.
    v.TextChanging([weak, id](auto const &sender, auto const &) {
      sendControl(
          weak, id, EIDOS_TEXT_EDIT,
          winrt::to_string(sender.template as<controls::TextBox>().Text()));
    });
    n.view = v;
    break;
  }
  case EIDOS_UI_OTP_DISPLAY: {
    auto display = std::make_shared<eidos_otp::Display>(c.index, wide(c.label));
    display->set(wide(c.text));
    display->attach();
    n.view = display->surface;
    n.otp = std::move(display);
    break;
  }
  case EIDOS_UI_OTP_INPUT: {
    auto editor = std::make_shared<eidos_otp::Editor>(c.index, c.checked);
    editor->changed = [weak, id](std::string value) {
      sendControl(weak, id, EIDOS_TEXT_EDIT, std::move(value));
    };
    editor->set(wide(c.text));
    editor->attach();
    n.view = editor->box;
    n.decoration = controls::Grid();
    n.decoration.Children().Append(n.view);
    n.decoration.Children().Append(editor->surface);
    n.otp = std::move(editor);
    break;
  }
  case EIDOS_UI_SECURE_INPUT: {
    controls::PasswordBox v;
    v.PasswordRevealMode(c.checked ? controls::PasswordRevealMode::Visible : controls::PasswordRevealMode::Hidden);
    v.PlaceholderText(wide(c.label));
    v.Password(wide(c.text));
    v.PasswordChanging(
        [weak, id](controls::PasswordBox const &sender, auto const &) {
          auto h = weak.lock();
          if (!h || h->stopped || h->applying || !h->nodes.contains(id))
            return;
          sendControl(weak, id, EIDOS_TEXT_EDIT,
                      winrt::to_string(sender.Password()));
        });
    n.view = v;
    break;
  }
  case EIDOS_UI_ICON:
    n.view = nativeIcon(bytes(c.text));
    break;
  case EIDOS_UI_CONTENT_BUTTON:
  case EIDOS_UI_BUTTON: {
    controls::Primitives::ButtonBase v{nullptr};
    auto role = c.kind == EIDOS_UI_BUTTON ? c.index : 0;
    bool tile = c.kind == EIDOS_UI_CONTENT_BUTTON && c.index == 9;
    if (role == 1 || tile)
      v = controls::Primitives::ToggleButton();
    else if (role == 2)
      v = controls::HyperlinkButton();
    else if (role == 3 || role == 4 || role == 7)
      v = controls::DropDownButton();
    else
      v = controls::Button();
    if (role == 4 || role == 5) {
      v.CornerRadius(role == 4 ? xaml::CornerRadius{0, 4, 4, 0}
                               : xaml::CornerRadius{4, 0, 0, 4});
    }
    if (role == 6) {
      controls::StackPanel panel;
      panel.Orientation(controls::Orientation::Horizontal);
      panel.Spacing(6);
      n.disclosure = controls::FontIcon();
      n.disclosure.FontSize(12);
      n.disclosure.Glyph(L"\uE76C");
      n.caption = controls::TextBlock();
      n.caption.Text(wide(c.text));
      panel.Children().Append(n.disclosure);
      panel.Children().Append(n.caption);
      v.Content(panel);
    } else if (c.kind == EIDOS_UI_CONTENT_BUTTON) {
      n.content = controls::Canvas();
      n.content.IsHitTestVisible(false);
      v.Padding(xaml::Thickness{});
      v.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
      v.VerticalContentAlignment(xaml::VerticalAlignment::Stretch);
      v.Content(n.content);
    } else
      v.Content(winrt::box_value(wide(c.text)));
    v.Click([weak, id, tile](auto const &sender, auto const &) {
      if (tile) {
        // WinUI toggles before Click. Only the owner's selection may persist,
        // including when the click is ignored or reselects the same tile.
        auto h = weak.lock();
        if (!h || h->stopped || h->applying)
          return;
        auto it = h->nodes.find(id);
        if (it == h->nodes.end() || it->second.view != sender)
          return;
        auto toggle = sender.template as<controls::Primitives::ToggleButton>();
        toggle.IsChecked(it->second.listSelected);
        if (!toggle.IsEnabled())
          return;
      }
      sendControl(weak, id, EIDOS_CLICK);
    });
    n.view = v;
    break;
  }
  case EIDOS_UI_RADIO:
  case EIDOS_UI_CHECKBOX: {
    controls::Primitives::ToggleButton v{nullptr};
    if (c.kind == EIDOS_UI_RADIO)
      v = controls::RadioButton();
    else
      v = controls::CheckBox();
    if (c.kind == EIDOS_UI_CHECKBOX && !c.text.len && c.label.len) {
      // Leave Content null so the template has no caption presenter width.
      v.MinWidth(0);
      v.Padding(xaml::Thickness{});
    } else {
      v.Content(winrt::box_value(wide(c.text)));
    }
    v.Click([weak, id](auto const &, auto const &) {
      sendControl(weak, id, EIDOS_CLICK, {}, false);
    });
    n.view = v;
    break;
  }
  case EIDOS_UI_TOGGLE: {
    controls::CheckBox v;
    v.Content(winrt::box_value(wide(c.text)));
    v.IsChecked(bool(c.checked));
    v.Click([weak, id](auto const &sender, auto const &) {
      sendControl(weak, id, EIDOS_TOGGLE_EDIT, {},
                  sender.template as<controls::CheckBox>().IsChecked().Value());
    });
    n.view = v;
    break;
  }
  case EIDOS_UI_SWITCH: {
    controls::ToggleSwitch v;
    // The default style reserves room for localized state labels.
    v.OnContent(nullptr);
    v.OffContent(nullptr);
    v.MinWidth(0);
    v.Padding(xaml::Thickness{});
    v.IsOn(bool(c.checked));
    v.Toggled([weak, id](auto const &sender, auto const &) {
      sendControl(weak, id, EIDOS_TOGGLE_EDIT, {},
                  sender.template as<controls::ToggleSwitch>().IsOn());
    });
    n.view = v;
    break;
  }
  case EIDOS_UI_SCROLL:
  case EIDOS_UI_VIRTUAL_LIST: {
    controls::ScrollViewer v;
    n.content = controls::Canvas();
    // With Stretch, WinUI centers explicitly sized content shorter than the viewport.
    n.content.VerticalAlignment(xaml::VerticalAlignment::Top);
    v.Content(n.content);
    n.view = v;
    v.HorizontalScrollMode(controls::ScrollMode::Disabled);
    v.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
    if (c.kind == EIDOS_UI_SCROLL) {
      v.Loaded([weak](auto const &, auto const &) {
        if (auto h = weak.lock(); h && !h->stopped)
          h->scheduleReveals();
      });
    } else {
      v.ViewChanged([weak, id](auto const &, auto const &) {
        auto h = weak.lock();
        if (!h || h->stopped || !h->nodes.contains(id))
          return;
        auto &node = h->nodes.at(id);
        if (std::exchange(node.scrolling, true))
          return;
        h->defer([id](EidosHost &host) {
          if (!host.nodes.contains(id))
            return;
          auto &node = host.nodes.at(id);
          node.scrolling = false;
          auto v = node.view.as<controls::ScrollViewer>();
          double y = v.VerticalOffset();
          if (std::abs(y - node.physical) < 0.5)
            return;
          auto range = std::max(0., node.metrics.extent - node.frame.height);
          double physical =
              std::max(1., node.content.Height() - node.frame.height);
          node.physical = y;
          host.check(eidos_ui_scroll(host.app, id,
                                     std::clamp(y / physical, 0., 1.) * range,
                                     node.frame.width, node.frame.height));
          host.flush();
        });
      });
    }
    break;
  }
  case EIDOS_UI_EXTENSION: {
    auto &ext = c.native_extension;
    auto factory = registry.factories.at({bytes(ext.name), ext.version});
    n.token = std::make_unique<Token>(Token{weak, id});
    EidosNativeCallbacks callbacks{
        n.token.get(),
        [](void *ctx, EidosBytes b) { extensionEvent(ctx, b, false); },
        [](void *ctx) { extensionEvent(ctx, {}, true); }};
    if (!factory.create(factory.context, c.label, ext.properties, callbacks,
                        &n.native) ||
        !n.native.view || !n.native.update || !n.native.measure ||
        !n.native.dispose)
      throw std::runtime_error("Invalid native extension");
    n.view = n.native.view;
    n.separator = factory.create == eidos_controls::Separator::create;
    if (factory.create == eidos_controls::ProgressRing::create) {
      n.progressPeer = static_cast<eidos_controls::ProgressRing *>(n.native.state)->peer;
      if (backgrounded)
        n.native.suspend(n.native.state, true);
    }
    break;
  }
  default:
    throw std::runtime_error("Unsupported control");
  }
  auto peer = c.kind == EIDOS_UI_OTP_DISPLAY
                  ? n.otp->cells.front().glyph.as<xaml::FrameworkElement>()
                  : n.view;
  if (n.progressPeer)
    peer = n.progressPeer;
  xaml::Automation::AutomationProperties::SetAutomationId(
      peer, L"eidos-" + winrt::to_hstring(id));
  if (c.label.len && c.kind != EIDOS_UI_OTP_DISPLAY)
    xaml::Automation::AutomationProperties::SetName(peer, wide(c.label));
  if (n.parent >= 0) {
    auto &owner = nodes.at(n.parent);
    n.buttonContent = owner.buttonContent || owner.kind == EIDOS_UI_CONTENT_BUTTON;
  }
  if (n.buttonContent || c.kind == EIDOS_UI_SCRIM || (c.kind == EIDOS_UI_ICON && !c.label.len))
    xaml::Automation::AutomationProperties::SetAccessibilityView(
        n.view, xaml::Automation::Peers::AccessibilityView::Raw);
  auto parent = n.parent < 0 ? root : nodes.at(n.parent).content;
  parent.Children().Append(n.mounted());
  input->attach(n);
}
#include "overlays.h"
void EidosHost::cancelReveals(uint32_t id) {
  std::erase_if(reveals, [&](auto const &entry) {
    for (auto it = nodes.find(entry.second.target); it != nodes.end();
         it = nodes.find(it->second.parent))
      if (it->first == id)
        return true;
    return false;
  });
}

void EidosHost::scheduleReveals() {
  if (reveals.empty() || revealPosted || size.width <= 0 || size.height <= 0)
    return;
  revealPosted = true;
  defer([](EidosHost &h) {
    h.revealPosted = false;
    if (h.reveals.empty())
      return;
    h.root.UpdateLayout();
    auto pending = std::exchange(h.reveals, {});
    for (auto [scope, reveal] : pending) {
      auto target = reveal.target;
      auto it = h.nodes.find(target);
      if (it == h.nodes.end())
        continue;
      auto frame = it->second.frame;
      Node *nearest = nullptr;
      for (; it != h.nodes.end(); it = h.nodes.find(it->second.parent)) {
        auto &n = it->second;
        if (n.mounted().Visibility() != xaml::Visibility::Visible) {
          nearest = nullptr;
          break;
        }
        if (!nearest && n.id != target &&
            (n.kind == EIDOS_UI_SCROLL || n.kind == EIDOS_UI_VIRTUAL_LIST))
          nearest = &n;
      }
      if (!nearest || nearest->kind != EIDOS_UI_SCROLL || nearest->id != scope)
        continue;
      auto viewer = nearest->view.as<controls::ScrollViewer>();
      if (!viewer.IsLoaded()) {
        h.reveals.try_emplace(scope, reveal); // Retry on Loaded.
        continue;
      }
      double height = viewer.ViewportHeight();
      if (height <= 0 || frame.height <= 0)
        continue;
      double top = frame.y - nearest->frame.y;
      double end = top + frame.height - height;
      double y = reveal.centered
                     ? (top + end) / 2
                     : std::clamp(viewer.VerticalOffset(), std::min(top, end),
                                  std::max(top, end));
      y = std::clamp(y, 0., viewer.ScrollableHeight());
      if (y != viewer.VerticalOffset())
        viewer.ChangeView(nullptr, winrt::box_value(y).as<
            winrt::Windows::Foundation::IReference<double>>(), nullptr, true);
    }
  });
}

void EidosHost::remove(uint32_t id) {
  if (hover && hover->observed.erase(id) && hover->observed.empty())
    hover->detach();
  iconGrids.erase(id);
  cancelReveals(id);
  auto &n = nodes.at(id);
  n.cancelScrim();
  if (n.suggestions) n.view.as<controls::AutoSuggestBox>().IsSuggestionListOpen(false);
  eidos_overlays::remove(*this, n);
  input->remove(id);
  auto parent = n.parent < 0 ? root : nodes.at(n.parent).content;
  uint32_t index;
  auto children = parent.Children();
  if (children.IndexOf(n.mounted(), index))
    children.RemoveAt(index);
  if (n.native.dispose)
    n.native.dispose(n.native.state);
  nodes.erase(id);
}

#include "appearance.h"
#include "reorder.h"
#include "key_scope.h"
void EidosHost::apply(EidosCommand const &c) {
  switch (c.op) {
  case EIDOS_ICON_GRID_NAVIGATION:
  case EIDOS_DIALOG_KEYS:
    eidos_keys::bind(*this, c);
    break;
  case EIDOS_SET_COLOR_SCHEME: {
    auto theme = c.kind == 2 ? xaml::ElementTheme::Dark
               : c.kind == 1 ? xaml::ElementTheme::Light
                             : xaml::ElementTheme::Default;
    if (window)
      window.Content().as<xaml::FrameworkElement>().RequestedTheme(theme);
    else
      root.RequestedTheme(theme);
    if (services->active_prompt)
      services->active_prompt.RequestedTheme(root.ActualTheme());
    for (auto &entry : nodes)
      if (entry.second.dialog)
        entry.second.dialog.RequestedTheme(root.ActualTheme());
    break;
  }
  case EIDOS_CREATE:
    create(c);
    break;
  case EIDOS_REMOVE:
    remove(c.id);
    break;
  case EIDOS_SET_ACCESSIBLE_DETAILS:
  case EIDOS_SET_BUTTON_HINT: {
    using AX = xaml::Automation::AutomationProperties;
    auto &node = nodes.at(c.id);
    auto &view = node.view;
    if (!node.selectableText && node.kind != EIDOS_UI_BUTTON && node.kind != EIDOS_UI_CONTENT_BUTTON)
      view.IsTabStop(false);
    // UI Automation exposes one help string. Prefer explicit help to the value.
    auto help = c.op == EIDOS_SET_ACCESSIBLE_DETAILS && c.label.len ? c.label : c.text;
    if (help.len)
      AX::SetHelpText(view, wide(help));
    else
      view.ClearValue(AX::HelpTextProperty());
    break;
  }
  case EIDOS_SET_ACCELERATOR_KEY: {
    using AX = xaml::Automation::AutomationProperties;
    auto &view = nodes.at(c.id).view;
    if (c.text.len)
      AX::SetAcceleratorKey(view, wide(c.text));
    else
      view.ClearValue(AX::AcceleratorKeyProperty());
    break;
  }
  case EIDOS_SET_BUTTON_FEEDBACK:
    eidos_appearance::buttonFeedback(nodes.at(c.id), c.checked != 0, c.kind, c.index);
    break;
  case EIDOS_SET_PLACEHOLDER_COLOR:
    eidos_appearance::placeholderColor(nodes.at(c.id), c.checked != 0, c.index);
    break;
  case EIDOS_INPUT_MAX_LENGTH: {
    auto &node = nodes.at(c.id);
    if (node.kind != EIDOS_UI_INPUT || c.index > INT32_MAX)
      throw std::invalid_argument("Invalid input length limit");
    node.view.as<controls::TextBox>().MaxLength(static_cast<int32_t>(c.index));
    break;
  }
  case EIDOS_PLAIN_INPUT:
    eidos_appearance::plainInput(nodes.at(c.id), c.index);
    break;
  case EIDOS_CENTER_TEXT:
    nodes.at(c.id).view.as<controls::TextBlock>().TextAlignment(xaml::TextAlignment::Center);
    break;
  case EIDOS_LIVE_POLITE:
    xaml::Automation::AutomationProperties::SetLiveSetting(
        nodes.at(c.id).view.as<controls::TextBlock>(),
        xaml::Automation::Peers::AutomationLiveSetting::Polite);
    break;
  case EIDOS_SET_HEADING:
    xaml::Automation::AutomationProperties::SetHeadingLevel(
        nodes.at(c.id).view, static_cast<xaml::Automation::Peers::AutomationHeadingLevel>(c.index));
    break;
  case EIDOS_DISABLE_TEXT_SCALING: {
    auto &node = nodes.at(c.id);
    node.view.as<controls::TextBlock>().IsTextScaleFactorEnabled(false);
    node.measuredEpoch = 0;
    break;
  }
  case EIDOS_WINDOWS_FONT_ICON: {
    auto &node = nodes.at(c.id);
    eidos_controls::decorativeFontIcon(node.view.as<controls::FontIcon>(), c);
    node.decorativeInk = true;
    node.fixedIconSize = true;
    node.measuredEpoch = 0;
    break;
  }
  case EIDOS_DECORATIVE_TEXT: {
    auto &node = nodes.at(c.id);
    node.decorativeInk = true;
    node.view.IsHitTestVisible(false);
    node.view.IsTabStop(false);
    xaml::Automation::AutomationProperties::SetAccessibilityView(
        node.view, xaml::Automation::Peers::AccessibilityView::Raw);
    break;
  }
  case EIDOS_OBSERVE_COMPOSITION:
    nodes.at(c.id).observeComposition = true;
    break;
  case EIDOS_INPUT_PLACEHOLDER: {
    auto &node = nodes.at(c.id);
    node.view.as<controls::TextBox>().PlaceholderText(wide(c.text));
    node.measuredEpoch = 0;
    break;
  }
  case EIDOS_CONTENT_TOGGLE: {
    auto &node = nodes.at(c.id);
    node.listSelected = c.checked;
    node.view.as<controls::Primitives::ToggleButton>().IsChecked(node.listSelected);
    break;
  }
  case EIDOS_CONTENT_EXPANDED:
    xaml::Automation::AutomationProperties::SetItemStatus(
        nodes.at(c.id).view, c.checked ? L"Expanded" : L"Collapsed");
    break;
  case EIDOS_BUTTON_AX_HIDDEN: {
    auto &node = nodes.at(c.id);
    using AX = xaml::Automation::AutomationProperties;
    node.buttonAxHidden = c.checked;
    if (node.buttonAxHidden || node.buttonContent || (node.overlayBlocked && !node.decoration))
      AX::SetAccessibilityView(node.view, xaml::Automation::Peers::AccessibilityView::Raw);
    else
      node.view.ClearValue(AX::AccessibilityViewProperty());
    break;
  }
  case EIDOS_INPUT_OPTIONS: {
    auto &node = nodes.at(c.id);
    auto box = node.view.as<controls::TextBox>();
    if (c.index & 1)
      box.TextAlignment(xaml::TextAlignment::Center);
    else
      box.ClearValue(controls::TextBox::TextAlignmentProperty());
    if (node.selectOnFocus.value) {
      box.GotFocus(node.selectOnFocus);
      node.selectOnFocus = {};
    }
    if (c.index & 2) {
      node.selectOnFocus = box.GotFocus(
          [weak = weak_from_this(), id = c.id](auto const &sender, auto const &) {
            auto h = weak.lock();
            if (!h || h->stopped || eidos_focus::focused(h.get()) != sender)
              return;
            auto it = h->nodes.find(id);
            if (it != h->nodes.end() && it->second.view == sender &&
                eidos_focus::enabled(h.get(), it->second) &&
                !h->input->focus->composing(id))
              sender.template as<controls::TextBox>().SelectAll();
          });
    }
    break;
  }
  case EIDOS_CHARACTER_PICKER:
  case EIDOS_MACOS_ACCENT_FILL:
    break; // AppKit only
  case EIDOS_SCROLL_NAME:
  case EIDOS_SET_TEXT_LABEL: {
    using AX = xaml::Automation::AutomationProperties;
    auto &view = nodes.at(c.id).view;
    if (c.text.len)
      AX::SetName(view, wide(c.text));
    else
      view.ClearValue(AX::NameProperty());
    break;
  }
  case EIDOS_SET_AUTOMATION_ID: {
    auto &node = nodes.at(c.id);
    auto peer = node.kind == EIDOS_UI_OTP_DISPLAY
                    ? node.otp->cells.front().glyph.as<xaml::FrameworkElement>()
                    : node.view;
    if (node.progressPeer)
      peer = node.progressPeer;
    xaml::Automation::AutomationProperties::SetAutomationId(peer, wide(c.text));
    break;
  }
  case EIDOS_SET_TEXT: {
    if (input->shortcuts->composition.protectDraft(c.id)) break;
    auto &node = nodes.at(c.id);
    node.measuredEpoch = 0;
    auto &v = node.view;
    auto value = wide(c.text);
    if (node.caption)
      node.caption.Text(value);
    else if (node.otp)
      node.otp->set(value);
    else if (auto block = v.try_as<controls::TextBlock>()) {
      if (!node.selectableText || block.Text() != value)
        block.Text(value);
    } else if (auto search = v.try_as<controls::AutoSuggestBox>()) {
      if (search.Text() != value) search.Text(value);
    } else if (auto box = v.try_as<controls::TextBox>()) {
      if (box.Text() != value) {
        bool preserve = node.kind == EIDOS_UI_INPUT && eidos_focus::focused(this) == box;
        auto start = preserve ? box.SelectionStart() : 0;
        auto length = preserve ? box.SelectionLength() : 0;
        box.Text(value);
        if (preserve && eidos_focus::focused(this) == box &&
            !input->shortcuts->composition.protectDraft(c.id)) {
          // Selection offsets are UTF-16. Never restore inside a surrogate pair.
          auto actual = box.Text();
          auto boundary = [&](int32_t offset) {
            auto end = int32_t(actual.size());
            offset = std::clamp(offset, 0, end);
            if (offset && offset < end && IS_LOW_SURROGATE(actual.c_str()[offset]) &&
                IS_HIGH_SURROGATE(actual.c_str()[offset - 1]))
              --offset;
            return offset;
          };
          auto first = boundary(start);
          box.Select(first, boundary(start + length) - first);
        }
      }
    } else if (auto password = v.try_as<controls::PasswordBox>()) {
      if (password.Password() != value)
        password.Password(value);
    } else
      v.as<controls::ContentControl>().Content(winrt::box_value(value));
    break;
  }
  case EIDOS_PRESENT_OVERLAY:
    eidos_overlays::present(*this, nodes.at(c.id), c);
    break;
  case EIDOS_BIND_CONTEXT_MENU:
    eidos_overlays::bind(*this, nodes.at(c.id));
    break;
  case EIDOS_SCROLL_INTO_VIEW:
    reveals[c.index] = {c.id, bool(c.checked)};
    break;
  case EIDOS_SET_VISIBLE:
    if (!c.checked) {
      cancelReveals(c.id);
      input->focus->cancelWithin(c.id);
      for (auto &[target, node] : nodes) {
        if (!node.scrim) continue;
        for (auto it = nodes.find(target); it != nodes.end();
             it = nodes.find(it->second.parent)) {
          if (it->first == c.id) {
            node.cancelScrim();
            break;
          }
        }
      }
    }
    nodes.at(c.id).mounted().Visibility(c.checked ? xaml::Visibility::Visible
                                                : xaml::Visibility::Collapsed);
    break;
  case EIDOS_NAVIGATION_BACK:
    nodes.at(c.id).navigationBack = true;
    break;
  case EIDOS_SET_ACTION_STATE: {
    using AX = xaml::Automation::AutomationProperties;
    auto &view = nodes.at(c.id).view;
    if (c.index == 2) {
      auto &node = nodes.at(c.id);
      if (node.disclosure)
        node.disclosure.Glyph(c.checked ? L"\uE70D" : L"\uE76C");
      AX::SetItemStatus(view, c.checked ? L"Expanded" : L"Collapsed");
      break;
    }
    if (auto toggle = view.try_as<controls::Primitives::ToggleButton>())
      toggle.IsChecked(bool(c.checked));
    AX::SetItemType(view, c.index ? L"Link" : L"Toggle button");
    AX::SetItemStatus(view, c.index ? (c.checked ? L"Visited" : L"") : (c.checked ? L"On" : L"Off"));
    break;
  }
  case EIDOS_SET_MARK: {
    auto v = nodes.at(c.id).view.as<controls::Primitives::ToggleButton>();
    if (c.index == 2)
      v.IsChecked(nullptr);
    else
      v.IsChecked(c.index == 1);
    break;
  }
  case EIDOS_BIND_NAVIGATION_KEYS:
    nodes.at(c.id).navigationKeys = c.index;
    break;
  case EIDOS_SET_ITEM_INFO: {
    using AX = xaml::Automation::AutomationProperties;
    auto &view = nodes.at(c.id).view;
    AX::SetName(view, wide(c.label));
    AX::SetItemType(view, c.index == 3 ? L"Row" : c.index == 1 || c.index == 2 ? L"Tree item" : L"");
    if (c.index != 3) // Content button labels have independent help text.
      AX::SetHelpText(view, c.index == 2 ? (c.checked ? L"Expanded" : L"Collapsed") : L"");
    break;
  }
  case EIDOS_SET_LIST_ITEM: {
    auto &node = nodes.at(c.id);
    auto button = node.view.as<controls::Button>();
    auto resources = xaml::Application::Current().Resources();
    auto style = winrt::box_value(L"SubtleButtonStyle");
    if (!(node.appearance.mask & eidos_appearance::Prominent) && resources.HasKey(style))
      button.Style(resources.Lookup(style).as<xaml::Style>());
    node.listSelected = c.checked;
    if (!(node.appearance.mask & eidos_appearance::Background))
      eidos_appearance::listBackground(button, node.listSelected);
    xaml::Automation::AutomationProperties::SetItemStatus(button, c.checked ? L"Selected" : L"");
    break;
  }
  case EIDOS_SET_TOOLTIP:
    controls::ToolTipService::SetToolTip(nodes.at(c.id).view,
        c.text.len ? winrt::box_value(wide(c.text)) : nullptr);
    break;
  case EIDOS_SET_FIELD_INFO: {
    using AX = xaml::Automation::AutomationProperties;
    auto &v = nodes.at(c.id).view;
    AX::SetName(v, wide(c.label));
    AX::SetHelpText(v, wide(c.text));
    AX::SetIsRequiredForForm(v, c.index != 0);
    AX::SetIsDataValidForForm(v, !c.checked);
    break;
  }
  case EIDOS_ENABLE_MIDDLE_CLICK:
    enableMiddleClick(*this, nodes.at(c.id));
    break;
  case EIDOS_OBSERVE_BUTTON:
    observeButton(*this, nodes.at(c.id));
    break;
  case EIDOS_SET_QUERY_ICON:
  case EIDOS_SET_MAX_SUGGESTION_LIST_HEIGHT:
    eidos_controls::searchPresentation(nodes.at(c.id).view.as<controls::AutoSuggestBox>(), c);
    break;
  case EIDOS_ENABLE_PLAIN_TAB: {
    auto &node = nodes.at(c.id);
    if (node.kind != EIDOS_UI_INPUT || node.plainTabEnabled)
      break;
    node.view.PreviewKeyDown(
        [weak = weak_from_this(), id = c.id](
            auto const &sender, xaml::Input::KeyRoutedEventArgs const &args) {
          if (args.Handled() || uint32_t(args.Key()) != VK_TAB)
            return;
          auto h = weak.lock();
          if (!h || h->stopped || h->applying || h->pumping)
            return;
          try {
            auto it = h->nodes.find(id);
            if (it == h->nodes.end() || it->second.view != sender ||
                !eidos_focus::enabled(h.get(), it->second) ||
                eidos_focus::focused(h.get()) != it->second.view ||
                !eidos_focus::active(h.get(), it->second.view))
              return;
            // Unknown modifier state must preserve native focus navigation.
            eidos_field_keys::plainTab(
                h->dispatchingTab, submitModifiers(0xff),
                h->input->shortcuts->composition.blockCommand(id),
                [&](uint8_t *handled) {
                  return eidos_ui_plain_tab(h->app, id, handled);
                },
                [&] { args.Handled(true); },
                [&] { h->flush(); });
          } catch (...) {
            recordException();
          }
        });
    node.plainTabEnabled = true;
    break;
  }
  case EIDOS_ENABLE_SUBMIT: {
    auto &node = nodes.at(c.id);
    if (node.kind == EIDOS_UI_SEARCH_FIELD) {
      node.submitEnabled = true;
      break;
    }
    if (node.submitEnabled ||
        (node.kind != EIDOS_UI_OTP_INPUT && node.kind != EIDOS_UI_INPUT &&
         node.kind != EIDOS_UI_NUMBER_FIELD && node.kind != EIDOS_UI_SECURE_INPUT))
      break;
    node.view.PreviewKeyDown(
        [weak = weak_from_this(), id = c.id](
            auto const &sender, xaml::Input::KeyRoutedEventArgs const &args) {
          if (args.Handled() || uint32_t(args.Key()) != VK_RETURN)
            return;
          auto h = weak.lock();
          if (!h || h->stopped || h->applying ||
              h->input->shortcuts->composition.blockCommand(id))
            return;
          auto it = h->nodes.find(id);
          if (it == h->nodes.end() || it->second.view != sender)
            return;
          args.Handled(true);
          if (!args.KeyStatus().WasKeyDown)
            sendControl(weak, id, EIDOS_SUBMIT, {}, submitModifiers());
        });
    node.submitEnabled = true;
    break;
  }
  case EIDOS_SET_BOOL: {
    auto &node = nodes.at(c.id);
    if (node.kind == EIDOS_UI_SWITCH)
      node.view.as<controls::ToggleSwitch>().IsOn(bool(c.checked));
    else
      node.view.as<controls::CheckBox>().IsChecked(bool(c.checked));
    break;
  }
  case EIDOS_MOVE: {
    auto &n = nodes.at(c.id);
    auto siblings = nodes.at(n.parent).content.Children();
    uint32_t index;
    if (siblings.IndexOf(n.mounted(), index) && index != c.index) {
      siblings.RemoveAt(index);
      siblings.InsertAt(std::min(c.index, siblings.Size()), n.mounted());
    }
    break;
  }
  case EIDOS_SET_APPEARANCE:
    appearance(*this, nodes.at(c.id), c.appearance);
    break;
  case EIDOS_SET_VIRTUAL: {
    auto &n = nodes.at(c.id);
    n.metrics = c.virtual_info;
    scroll(n);
    break;
  }
  case EIDOS_SET_DRAWING: {
    auto &n = nodes.at(c.id);
    n.drawingWidth = c.drawing.width;
    n.drawingHeight = c.drawing.height;
    n.drawing->replace(n.content, c.drawing);
    break;
  }
  case EIDOS_SET_EXTENSION: {
    auto &ext = nodes.at(c.id).native;
    if (!ext.update(ext.state, c.native_extension.properties))
      throw std::runtime_error("Invalid extension properties");
    break;
  }
  case EIDOS_SERVICE_REQUEST:
  case EIDOS_SERVICE_CANCEL:
    services->capture(c);
    service();
    break;
  case EIDOS_IMAGE_REGISTER:
  case EIDOS_IMAGE_RELEASE:
    images->capture(c);
    break;
  case EIDOS_WINDOW_OPEN:
  case EIDOS_WINDOW_CLOSE:
  case EIDOS_WINDOW_ACTIVATE:
    windowCommand(c);
    break;
  case EIDOS_OBSERVE_HOVER: {
    auto kind = nodes.at(c.id).kind;
    if (kind != EIDOS_UI_COLUMN && kind != EIDOS_UI_ROW && kind != EIDOS_UI_STACK)
      throw std::runtime_error("Expected a layout container for hover observation");
    EidosHover::observe(*this, c.id);
    break;
  }
  case EIDOS_ANNOUNCE_POLITE:
    defer([id = c.id, message = wide(c.text)](EidosHost &h) {
      namespace Peers = xaml::Automation::Peers;
      auto it = h.nodes.find(id);
      if (it == h.nodes.end() || !eidos_focus::active(&h, it->second.view) ||
          !eidos_focus::enabled(&h, it->second))
        return;
      auto peer = Peers::FrameworkElementAutomationPeer::CreatePeerForElement(it->second.view);
      if (peer)
        peer.RaiseNotificationEvent(Peers::AutomationNotificationKind::Other,
                                    Peers::AutomationNotificationProcessing::CurrentThenMostRecent,
                                    message, L"eidos-status-" + winrt::to_hstring(id));
    });
    break;
  case EIDOS_HOST_INTENT:
    defer([payload = bytes(c.text)](EidosHost &h) {
      if (h.intent)
        h.intent(h.context, {reinterpret_cast<const uint8_t *>(payload.data()),
                             payload.size()});
    });
    break;
  default:
    input->command(c);
  }
}
void EidosHost::place(Node &n) {
  Node *parent = n.parent < 0 ? nullptr : &nodes.at(n.parent);
  auto f = n.frame;
  if (parent) {
    f.x -= parent->frame.x;
    f.y -= parent->frame.y;
    if (parent->kind == EIDOS_UI_VIRTUAL_LIST)
      f.y += float(parent->physical);
    if (parent->kind == EIDOS_UI_SCROLL) {
      parent->content.Width(f.x + f.width);
      parent->content.Height(f.y + f.height);
    }
  }
  // A moving parent can change every absolute frame without moving its children.
  if (n.placed.x != f.x)
    controls::Canvas::SetLeft(n.mounted(), f.x);
  if (n.placed.y != f.y)
    controls::Canvas::SetTop(n.mounted(), f.y);
  if (n.placed.width != f.width) {
    if (n.decoration)
      n.decoration.Width(f.width);
    n.view.Width(f.width);
  }
  if (n.placed.height != f.height) {
    if (n.decoration)
      n.decoration.Height(f.height);
    n.view.Height(f.height);
  }
  if (n.kind == EIDOS_UI_ICON && !n.fixedIconSize &&
      (n.placed.width != f.width || n.placed.height != f.height))
    n.view.as<controls::FontIcon>().FontSize(std::max(1.f, std::min(f.width, f.height)));
  if (n.otp && (n.placed.width != f.width || n.placed.height != f.height))
    n.otp->layout(f.width, f.height);
  n.placed = f;
  if (n.kind == EIDOS_UI_VIRTUAL_LIST)
    scroll(n);
}
void EidosHost::scroll(Node &n) {
  if (n.frame.height <= 0)
    return;
  auto v = n.view.as<controls::ScrollViewer>();
  auto range = std::max(0., n.metrics.extent - n.frame.height);
  double physical = std::min(8'000'000., range);
  n.content.Width(n.frame.width);
  n.content.Height(n.frame.height + physical);
  double target = range > 0 ? n.metrics.offset / range * physical : 0;
  if (std::abs(n.physical - target) < 0.01)
    return;
  n.physical = target;
  v.ChangeView(nullptr,
               winrt::box_value(target)
                   .as<winrt::Windows::Foundation::IReference<double>>(),
               nullptr, true);
  for (auto &[id, child] : nodes)
    if (child.parent == int32_t(n.id))
      place(child);
}
static EidosUiSize measure(void *context, uint32_t id, float width,
                           float height) noexcept {
  try {
    auto &host = *static_cast<EidosHost *>(context);
    auto &n = host.nodes.at(id);
    if (n.otp)
      return {width < 0 ? 360.f : std::min(360.f, width),
              height < 0 ? 52.f : std::min(52.f, height)};
    // Plain wrapping text uses an unbounded-height probe. A shorter, nonzero
    // height can change clipping, so leave that case to WinUI.
    bool label = n.kind == EIDOS_UI_TEXT;
    if (label && width == 0 && height == 0)
      return {};
    if (label && n.measuredEpoch == host.textEpoch &&
        (n.measuredWidth == width ||
         (n.measuredWidth < 0 && width > n.natural.width))) {
      if (height < 0 || height >= n.natural.height)
        return n.natural;
      if (height == 0)
        return {n.natural.width, 0};
    }
    auto &view = n.view;
    // Explicit dimensions from a previous arrange must not constrain a new
    // proposal.
    struct Restore {
      xaml::FrameworkElement const &view;
      double w, h;
      ~Restore() {
        if (!std::isnan(w))
          view.Width(w);
        if (!std::isnan(h))
          view.Height(h);
      }
    } restore{view, view.Width(), view.Height()};
    if (!std::isnan(restore.w))
      view.Width(NAN);
    if (!std::isnan(restore.h))
      view.Height(NAN);
    if (n.native.measure)
      return n.native.measure(n.native.state, width, height);
    bool natural = height < 0 || (label && height == 0);
    view.Measure({width < 0 ? INFINITY : width, natural ? INFINITY : height});
    auto desired = view.DesiredSize();
    if (label && natural) {
      n.measuredEpoch = host.textEpoch;
      n.measuredWidth = width;
      n.natural = {desired.Width, desired.Height};
      if (height == 0)
        return {desired.Width, 0};
    }
    return {desired.Width, desired.Height};
  } catch (...) {
    recordException();
    return {-1, -1};
  }
}
void EidosHost::layout() {
  if (size.width <= 0)
    return;
  EidosFrames frames{};
  if (intrinsic) {
    EidosUiSize next{};
    check(eidos_ui_layout_intrinsic(app, size.width, measure, this, &frames,
                                    &next));
    if (next.height < 0)
      return;
    size = next;
    if (root.Height() != size.height)
      root.Height(size.height);
    if (!sizePending &&
        (notified.width != size.width || notified.height != size.height)) {
      sizePending = true;
      defer([](EidosHost &h) {
        h.sizePending = false;
        if (!h.intrinsic || (h.notified.width == h.size.width &&
                             h.notified.height == h.size.height))
          return;
        h.notified = h.size;
        if (h.preferred)
          h.preferred(h.context, h.size);
      });
    }
  } else
    check(
        eidos_ui_layout(app, size.width, size.height, measure, this, &frames));
  for (size_t i = 0; i < frames.len; ++i)
    nodes.at(frames.data[i].id).frame = frames.data[i];
  for (size_t i = 0; i < frames.len; ++i)
    place(nodes.at(frames.data[i].id));
  eidos_overlays::layout(*this);
}
void EidosHost::flush() {
  if (stopped || pumping)
    return;
  struct Reset {
    EidosHost &h;
    ~Reset() { h.pumping = h.applying = false; }
  } reset{*this};
  pumping = true;
  for (int pass = 0; pass < 64; ++pass) {
    EidosCommands batch{};
    check(eidos_ui_updates(app, &batch));
    if (pass && !batch.len) {
      input->resume();
      return;
    }
    applying = true;
    // Retain the last natural size of untouched labels only while applying
    // text edits. Layout-only, style, structural and environment updates
    // start a fresh measurement epoch.
    bool textOnly = batch.len != 0;
    bool dirty = false;
    bool presenting = false;
    std::vector<uint32_t> newScrolls;
    // A field or its parent can become enabled in this same batch. Keep
    // suggestion commands in order until WinUI has the final enabled state.
    eidos_suggestions::Pending<EidosCommand> suggestions;
    for (size_t i = 0; i < batch.len; ++i) {
      auto &c = batch.data[i];
      textOnly &= c.op == EIDOS_SET_TEXT;
      if (c.op == EIDOS_SET_SUGGESTIONS) {
        suggestions.add(c);
        continue;
      }
      if (c.op == EIDOS_MOVE) {
        if (auto used = reorder(*this, &c, batch.len - i)) {
          i += used - 1;
          continue;
        }
      }
      if (c.op == EIDOS_CREATE || c.op == EIDOS_PRESENT_OVERLAY ||
          (c.op == EIDOS_REMOVE && nodes.at(c.id).overlayKind))
        dirty = true;
      if (c.op == EIDOS_SET_APPEARANCE) {
        auto old = nodes.at(c.id).appearance;
        dirty |= ((old.mask ^ c.appearance.mask) & 128) != 0 ||
                 old.enabled != c.appearance.enabled;
      }
      presenting |= c.op == EIDOS_PRESENT_OVERLAY;
      if (c.op == EIDOS_CREATE && c.kind == EIDOS_UI_SCROLL)
        newScrolls.push_back(c.id);
      apply(c);
    }
    if (!textOnly)
      ++textEpoch;
    // Finish before layout or another Rust call invalidates the borrowed batch.
    suggestions.finish(dirty, [this] { syncEnabled(*this); },
                       [this](EidosCommand const &command) {
                         if (nodes.contains(command.id))
                           eidos_suggestions::apply(*this, command);
                       });
    if (!textOnly)
      for (auto [id, columns] : iconGrids)
        eidos_keys::sync(*this, nodes.at(id));
    images->drain();
    // Newly mounted overlay controls need their WinUI templates before
    // Taffy caches the first intrinsic size.
    if (presenting)
      root.UpdateLayout();
    layout();
    // A new ScrollViewer attaches its content through its template. Realize
    // it once with final frames while the batch still guards nested flushes.
    if (!newScrolls.empty() && !stopped && size.width > 0 && size.height > 0 &&
        root.IsLoaded() && root.XamlRoot() &&
        std::any_of(newScrolls.begin(), newScrolls.end(), [this](uint32_t id) {
          auto it = nodes.find(id);
          return it != nodes.end() && it->second.kind == EIDOS_UI_SCROLL;
        })) {
      root.UpdateLayout();
      if (stopped)
        return;
    }
    scheduleReveals();
    if (hover && hover->inside) hover->schedule(*this);
    applying = false;
  }
  defer([](EidosHost &h) { h.flush(); });
}
void EidosHost::resize(float width, float height, bool fit) {
  if (!std::isfinite(width) || !std::isfinite(height) || width < 0 ||
      height < 0 || (fit && !width))
    throw std::invalid_argument("Invalid surface size");
  intrinsic = fit;
  size = {width, height};
  if (!window) {
    root.Width(width);
    if (!fit)
      root.Height(height);
  }
  if (!fit)
    notified = {};
  flush();
}
void EidosHost::lifecycle(uint32_t event) {
  if (stopped)
    return;
  if (event == EIDOS_CLOSING) {
    close();
    return;
  }
  if ((event == EIDOS_BACKGROUND || event == EIDOS_DEACTIVATE) &&
      input->focus->selectAll)
    input->focus->request = 0;
  if (event == EIDOS_BACKGROUND)
    input->background();
  if (event == EIDOS_BACKGROUND || event == EIDOS_FOREGROUND) {
    backgrounded = event == EIDOS_BACKGROUND;
    for (auto &[id, n] : nodes)
      if (n.native.suspend)
        n.native.suspend(n.native.state,
                         (!n.progressPeer && n.disabled) || backgrounded);
  }
  check(eidos_ui_lifecycle(app, event));
  environment->report(*this);
  flush();
}

struct EidosWindowsHost {
  std::shared_ptr<EidosHost> handle;
};
template <class F>
static int withHost(EidosWindowsHost *host, F work) noexcept {
  try {
    if (!host || host->handle->stopped ||
        !host->handle->queue.HasThreadAccess() || host->handle->pumping)
      throw std::runtime_error("Expected a live, idle host on its UI thread");
    work(*host->handle);
    return 1;
  } catch (...) {
    recordException();
    return 0;
  }
}
EidosWindowsHost *
eidos_windows_host_create(HWND owner, EidosUi *app,
                          const EidosNativeRegistry *registry) {
  std::shared_ptr<EidosHost> host;
  try {
    host = std::make_shared<EidosHost>();
    host->owner = owner;
    host->start(app ? app : eidos_app_create(), registry);
    return new EidosWindowsHost{host};
  } catch (...) {
    recordException();
    if (host) {
      try {
        host->close();
      } catch (...) {
        recordException();
      }
    } else if (app)
      eidos_ui_destroy(app);
    return nullptr;
  }
}
void *eidos_windows_host_root(EidosWindowsHost *host) {
  void *result = nullptr;
  withHost(host, [&](EidosHost &h) {
    result = winrt::detach_abi(h.root.as<xaml::FrameworkElement>());
  });
  return result;
}
int eidos_windows_host_measure(EidosWindowsHost *host, float width,
                               EidosUiSize *out) {
  if (!out)
    return 0;
  return withHost(host, [&](EidosHost &h) {
    h.resize(width, 0, true);
    *out = h.size;
  });
}
int eidos_windows_host_horizontal_overflow(EidosWindowsHost *host,
                                            EidosHorizontalOverflow *out) {
  if (!out)
    return 0;
  return withHost(host, [&](EidosHost &h) {
    h.check(eidos_ui_horizontal_overflow(h.app, out));
  });
}
int eidos_windows_host_resize(EidosWindowsHost *host, float width,
                              float height) {
  return withHost(host, [&](EidosHost &h) { h.resize(width, height, false); });
}
int eidos_windows_host_callbacks(EidosWindowsHost *host, void *context,
                                 EidosPreferredSizeChanged changed,
                                 EidosIntent intent) {
  return withHost(host, [&](EidosHost &h) {
    h.context = context;
    h.preferred = changed;
    h.intent = intent;
  });
}
int eidos_windows_host_snapshot(EidosWindowsHost *host, EidosBytes snapshot) {
  return withHost(host, [&](EidosHost &h) {
    h.check(eidos_ui_snapshot(h.app, snapshot));
    h.flush();
  });
}
int eidos_windows_host_drain(EidosWindowsHost *host) {
  return withHost(host, [](EidosHost &h) {
    h.check(eidos_ui_dispatch(h.app));
    h.flush();
  });
}
int eidos_windows_host_lifecycle(EidosWindowsHost *host, uint32_t event) {
  return withHost(host, [&](EidosHost &h) { h.lifecycle(event); });
}
void eidos_windows_host_dispose(EidosWindowsHost *host) {
  if (!host)
    return;
  try {
    host->handle->close();
  } catch (...) {
    recordException();
  }
  delete host;
}
const char *eidos_windows_host_error() { return lastError.c_str(); }
#include "application_windows.h"
