#pragma once
#include <stdexcept>

#ifndef EIDOS_EXTERNAL_HOST
#include <filesystem>
#ifdef EIDOS_STORY_WATCH
#include <algorithm>
#include <chrono>
#endif
#include <microsoft.ui.xaml.window.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.XamlTypeInfo.h>
#include <winrt/Microsoft.Windows.ApplicationModel.Resources.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.UI.Xaml.Interop.h>

namespace eidos_windows {
static std::map<uint64_t, std::shared_ptr<EidosHost>> windows;
static unsigned pendingOpens;
static int result;

static void exitIfIdle() {
  if (windows.empty() && !pendingOpens) {
    eidos_windows_shutdown();
    xaml::Application::Current().Exit();
  }
}

using ApplicationPtr = std::unique_ptr<EidosUi, decltype(&eidos_ui_destroy)>;
static void mount(std::shared_ptr<EidosHost> const &host, ApplicationPtr &app) {
  auto grid = xaml::Markup::XamlReader::Load(
      LR"(<Grid xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
                Background="{ThemeResource ApplicationPageBackgroundThemeBrush}"/>)")
                  .as<controls::Grid>();
  controls::RowDefinition menu, content;
  menu.Height(xaml::GridLengthHelper::Auto());
  content.Height({1, xaml::GridUnitType::Star});
  grid.RowDefinitions().Append(menu);
  grid.RowDefinitions().Append(content);
  host->bar = controls::MenuBar();
  host->bar.Visibility(xaml::Visibility::Collapsed);
  grid.Children().Append(host->bar);
  controls::Grid::SetRow(host->root, 1);
  grid.Children().Append(host->root);
  host->window.Content(grid);

  host->start(app.release(), nullptr);
  std::weak_ptr<EidosHost> weak = host;
  host->root.SizeChanged([weak](auto const &, auto const &args) {
    if (auto h = weak.lock(); h && !h->stopped) {
      auto size = args.NewSize();
      try {
        h->resize(size.Width, size.Height, false);
      } catch (...) {
        recordException();
      }
    }
  });
}

#ifdef EIDOS_STORY_WATCH
static auto storyScrolls(EidosHost const &host) {
  std::map<uint32_t, controls::ScrollViewer> views;
  for (auto const &[id, node] : host.nodes)
    if (node.kind == EIDOS_UI_SCROLL)
      views.emplace(id, node.view.as<controls::ScrollViewer>());
  return views;
}

static void watchStories(std::shared_ptr<EidosHost> const &host,
                         std::shared_ptr<std::weak_ptr<EidosHost>> slot) {
  auto timer = host->queue.CreateTimer();
  timer.Interval(std::chrono::milliseconds(200));
  timer.Tick([slot](auto const &sender, auto const &) {
    auto old = slot->lock();
    if (!old || old->stopped) {
      sender.Stop();
      return;
    }
    if (windows.size() != 1 || pendingOpens || old->applying || old->pumping)
      return;
    std::shared_ptr<EidosHost> next;
    try {
      ApplicationPtr app(eidos_story_poll(), eidos_ui_destroy);
      if (!app)
        return;
      double offsets[2]{};
      unsigned index = 0;
      for (auto const &[id, view] : storyScrolls(*old)) {
        offsets[index++] = view.VerticalOffset();
        if (index == 2)
          break;
      }
      next = std::make_shared<EidosHost>();
      next->owner = old->owner;
      next->window = old->window;
      auto previous = old->window.Content();
      try {
        mount(next, app);
        next->lifecycle(EIDOS_LAUNCH);
        next->resize(old->size.width, old->size.height, false);
        next->root.UpdateLayout();
        index = 0;
        for (auto const &[id, view] : storyScrolls(*next)) {
          auto y = std::clamp(offsets[index++], 0., view.ScrollableHeight());
          view.ChangeView(nullptr, winrt::box_value(y).as<
              winrt::Windows::Foundation::IReference<double>>(), nullptr, true);
          if (index == 2)
            break;
        }
      } catch (...) {
        old->window.Content(previous);
        throw;
      }
      windows.at(0) = next;
      *slot = next;
      old->close();
      if (GetForegroundWindow() == next->owner)
        next->lifecycle(EIDOS_ACTIVATE);
    } catch (...) {
      recordException();
      if (next && slot->lock() != next) {
        try {
          next->close();
        } catch (...) {
          recordException();
        }
      }
    }
  });
  host->window.Closed([timer](auto const &, auto const &) { timer.Stop(); });
  timer.Start();
}
#endif

static void open(EidosUi *application, uint64_t token) {
  std::unique_ptr<EidosUi, decltype(&eidos_ui_destroy)> app(application,
                                                            eidos_ui_destroy);
  std::shared_ptr<EidosHost> host;
  try {
    if (!app)
      throw std::runtime_error("Could not create Eidos application");
    host = std::make_shared<EidosHost>();
    auto window = host->window = xaml::Window();
    winrt::com_ptr<IWindowNative> native;
    winrt::check_hresult(window.as(__uuidof(IWindowNative), native.put_void()));
    winrt::check_hresult(native->get_WindowHandle(&host->owner));
    window.Title(wide(eidos_ui_title(app.get())));
    auto size = eidos_ui_initial_size(app.get());
    auto scale = GetDpiForWindow(host->owner) / 96.0;
    window.AppWindow().ResizeClient({int(std::lround(size.width * scale)),
                                     int(std::lround(size.height * scale))});

    mount(host, app);
    windows.emplace(token, host);
#ifdef EIDOS_STORY_WATCH
    auto slot = std::make_shared<std::weak_ptr<EidosHost>>(host);
    auto current = [slot] { return slot->lock(); };
    if (!token)
      watchStories(host, slot);
#else
    auto current = [weak = std::weak_ptr<EidosHost>(host)] { return weak.lock(); };
#endif
    window.Activated([current](auto const &, auto const &args) {
      if (auto h = current(); h && !h->stopped) {
        try {
          h->lifecycle(args.WindowActivationState() ==
                               xaml::WindowActivationState::Deactivated
                           ? EIDOS_DEACTIVATE
                           : EIDOS_ACTIVATE);
        } catch (...) {
          recordException();
        }
      }
    });
    window.VisibilityChanged([current](auto const &, auto const &args) {
      if (auto h = current(); h && !h->stopped) {
        try {
          h->lifecycle(args.Visible() ? EIDOS_FOREGROUND : EIDOS_BACKGROUND);
        } catch (...) {
          recordException();
        }
      }
    });
    window.Closed([current, token](auto const &, auto const &) {
      if (auto h = current(); h && windows.erase(token)) {
        try {
          if (token)
            eidos_window_event(token, 2);
          h->close();
        } catch (...) {
          recordException();
        }
        exitIfIdle();
      }
    });
    host->lifecycle(EIDOS_LAUNCH);
    window.Activate();
    if (token)
      host->check(eidos_window_event(token, 1));
  } catch (...) {
    recordException();
    if (token)
      eidos_window_event(token, 5);
    else
      result = 1;
    windows.erase(token);
    if (host) {
      try {
        host->close();
      } catch (...) {
        recordException();
      }
      try {
        if (host->window)
          host->window.Close();
      } catch (...) {
        recordException();
      }
    }
  }
}

struct Application
    : xaml::ApplicationT<Application, xaml::Markup::IXamlMetadataProvider> {
  xaml::XamlTypeInfo::XamlControlsXamlMetaDataProvider metadata;
  Application() {
    wchar_t executable[MAX_PATH];
    auto n = GetModuleFileNameW(nullptr, executable, MAX_PATH);
    if (!n || n == MAX_PATH)
      return;
    auto pri = std::filesystem::path(executable).parent_path() /
               L"Microsoft.UI.Xaml.Controls.pri";
    if (GetFileAttributesW(pri.c_str()) != INVALID_FILE_ATTRIBUTES) {
      ResourceManagerRequested([pri](auto const &, auto const &args) {
        args.CustomResourceManager(winrt::Microsoft::Windows::ApplicationModel::
                                       Resources::ResourceManager(pri.c_str()));
      });
    }
  }
  auto GetXamlType(winrt::Windows::UI::Xaml::Interop::TypeName const &type) {
    return metadata.GetXamlType(type);
  }
  auto GetXamlType(winrt::hstring const &name) {
    return metadata.GetXamlType(name);
  }
  auto GetXmlnsDefinitions() { return metadata.GetXmlnsDefinitions(); }
  void OnLaunched(xaml::LaunchActivatedEventArgs const &) {
    DispatcherShutdownMode(xaml::DispatcherShutdownMode::OnExplicitShutdown);
    Resources().MergedDictionaries().Append(controls::XamlControlsResources{});
    open(eidos_app_create(), 0);
    exitIfIdle();
  }
};
} // namespace eidos_windows

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
  try {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    xaml::Application::Start(
        [](auto const &) { winrt::make<eidos_windows::Application>(); });
    return eidos_windows::result;
  } catch (...) {
    recordException();
    return 1;
  }
}
#endif

void EidosHost::windowCommand(EidosCommand const &c) {
  if (c.id || c.index != 1 || c.text.len != 8 || !c.text.data)
    throw std::runtime_error("Invalid window command");
  uint64_t token = 0;
  for (unsigned i = 0; i < 8; ++i)
    token |= uint64_t(c.text.data[i]) << (8 * i);
  if (c.op == EIDOS_WINDOW_OPEN) {
    if (!token)
      throw std::runtime_error("Invalid window token");
    // Ownership of an already dispatched request survives closure of its
    // opener.
#ifdef EIDOS_EXTERNAL_HOST
    if (!queue.TryEnqueue([token] { eidos_window_event(token, 3); }))
      throw std::runtime_error("Cannot dispatch window request");
#else
    ++eidos_windows::pendingOpens;
    if (!queue.TryEnqueue([token] {
          if (auto app = eidos_window_claim(token))
            eidos_windows::open(app, token);
          --eidos_windows::pendingOpens;
          eidos_windows::exitIfIdle();
        })) {
      --eidos_windows::pendingOpens;
      throw std::runtime_error("Cannot dispatch window request");
    }
#endif
    return;
  }
#ifndef EIDOS_EXTERNAL_HOST
  defer([token, op = c.op](EidosHost &host) {
    if (token != eidos_ui_window_token(host.app))
      throw std::runtime_error("Window token owner mismatch");
    if (op == EIDOS_WINDOW_CLOSE)
      host.window.Close();
    else if (op == EIDOS_WINDOW_ACTIVATE)
      host.window.Activate();
  });
#endif
}
