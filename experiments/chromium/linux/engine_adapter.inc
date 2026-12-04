// Included by the isolated copy of aven_desktop/desktop.cc, before namespaces.
#include "engine_api.h"
#include <dlfcn.h>
#include "base/functional/callback.h"
#include "base/no_destructor.h"
#include "base/strings/utf_string_conversions.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents_observer.h"
#include "net/base/net_errors.h"
#include "ui/aura/window.h"
#include "ui/aura/window_tree_host.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/widget/widget.h"

extern "C" __attribute__((visibility("default")))
uint32_t EidosX11SetCreationParent(uint32_t parent);

namespace eidos_chromium {
content::BrowserContext* browser_context = nullptr;
base::RepeatingClosure& QuitCallback() {
  static base::NoDestructor<base::RepeatingClosure> callback;
  return *callback;
}
void* ui_library = nullptr;
EidosChromiumStop stop_ui = nullptr;
class CreationParent {
 public:
  explicit CreationParent(uint32_t parent)
      : previous_(EidosX11SetCreationParent(parent)) {}
  ~CreationParent() { EidosX11SetCreationParent(previous_); }
 private:
  uint32_t previous_;
};

class Page final : public content::WebContentsObserver {
 public:
  Page(uint32_t parent, const gfx::Rect& bounds, EidosChromiumNotify notify,
       void* context);
  ~Page() override;
  void Bounds(int x, int y, int width, int height) {
    widget_->GetNativeWindow()->GetHost()->SetBoundsInPixels(
        gfx::Rect(x, y, width, height));
  }
  void Visible(bool visible) {
    if (visible) widget_->ShowInactive(); else widget_->Hide();
  }
  void Focus() {
    widget_->Activate();
    view_->RequestFocus();
    web_contents()->Focus();
  }
  void Command(uint8_t opcode, const char* url) {
    auto& controller = web_contents()->GetController();
    switch (opcode) {
      case 0: break;
      case 1: {
        GURL target(url ? url : "");
        if (!target.is_valid()) { error_ = "Invalid URL"; Notify(); return; }
        content::NavigationController::LoadURLParams params(target);
        params.transition_type = ui::PAGE_TRANSITION_TYPED;
        controller.LoadURLWithParams(params);
        break;
      }
      case 2: if (controller.CanGoBack()) controller.GoBack(); break;
      case 3: if (controller.CanGoForward()) controller.GoForward(); break;
      case 4: controller.Reload(content::ReloadType::NORMAL, true); break;
      case 5: web_contents()->Stop(); break;
      default: error_ = "Unsupported browser command"; Notify(); return;
    }
    Notify();
  }
  void DidStartLoading() override;
  void DidStopLoading() override;
  void TitleWasSet(content::NavigationEntry*) override;
  void DidStartNavigation(content::NavigationHandle* navigation) override;
  void DidFinishNavigation(content::NavigationHandle* navigation) override;
  void PrimaryMainFrameRenderProcessGone(base::TerminationStatus) override;
 private:
  void Notify() {
    auto& controller = web_contents()->GetController();
    const uint8_t flags = (web_contents()->IsLoading() ? 1 : 0) |
        (controller.CanGoBack() ? 2 : 0) | (controller.CanGoForward() ? 4 : 0);
    const auto title = base::UTF16ToUTF8(web_contents()->GetTitle());
    notify_(context_, flags, web_contents()->GetVisibleURL().spec().c_str(),
            title.c_str(), error_.c_str());
  }
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<views::WebView> view_;
  EidosChromiumNotify notify_;
  raw_ptr<void> context_;
  std::string error_;
};

Page::Page(uint32_t parent, const gfx::Rect& bounds, EidosChromiumNotify notify,
       void* context) : notify_(notify), context_(context) {
    widget_ = std::make_unique<views::Widget>();
    views::Widget::InitParams params(
        views::Widget::InitParams::CLIENT_OWNS_WIDGET,
        views::Widget::InitParams::TYPE_WINDOW_FRAMELESS);
    params.bounds = gfx::Rect(0, 0, 1, 1);
    params.remove_standard_frame = true;
    {
      CreationParent parent_scope(parent);
      widget_->Init(std::move(params));
    }
    widget_->GetNativeWindow()->GetHost()->SetBoundsInPixels(bounds);
    auto view = std::make_unique<views::WebView>(browser_context);
    view_ = view.get();
    widget_->SetContentsView(std::move(view));
    Observe(view_->GetWebContents());
    widget_->ShowInactive();
  }

Page::~Page() {
    Observe(nullptr);
    widget_->CloseNow();
  }

void Page::DidStartLoading() { Notify(); }

void Page::DidStopLoading() { Notify(); }

void Page::TitleWasSet(content::NavigationEntry*) { Notify(); }

void Page::DidStartNavigation(content::NavigationHandle* navigation) {
    if (navigation->IsInPrimaryMainFrame()) { error_.clear(); Notify(); }
  }

void Page::DidFinishNavigation(content::NavigationHandle* navigation) {
    if (!navigation->IsInPrimaryMainFrame()) return;
    if (navigation->GetNetErrorCode() != net::ERR_ABORTED)
      error_ = navigation->IsErrorPage() ? "Page failed to load" : "";
    Notify();
  }

void Page::PrimaryMainFrameRenderProcessGone(base::TerminationStatus) {
    error_ = "Page process stopped. Reload to try again.";
    Notify();
  }

const EidosChromiumApi api = {
  1,
  [](uint32_t parent, int x, int y, int w, int h,
     EidosChromiumNotify notify, void* context) -> void* {
    if (!parent || w <= 0 || h <= 0 || !notify || !browser_context) return nullptr;
    return new Page(parent, gfx::Rect(x, y, w, h), notify, context);
  },
  [](void* page, int x, int y, int w, int h) {
    if (page && w > 0 && h > 0) static_cast<Page*>(page)->Bounds(x, y, w, h);
  },
  [](void* page, int visible) { if (page) static_cast<Page*>(page)->Visible(visible); },
  [](void* page) { if (page) static_cast<Page*>(page)->Focus(); },
  [](void* page, uint8_t opcode, const char* url) {
    if (page) static_cast<Page*>(page)->Command(opcode, url);
  },
  [](void* page) { delete static_cast<Page*>(page); },
  [] { if (QuitCallback()) QuitCallback().Run(); },
};

bool Start(content::BrowserContext* profile, base::RepeatingClosure quit) {
  const auto& command = *base::CommandLine::ForCurrentProcess();
  if (!command.HasSwitch("eidos-ui-library")) return false;
  CHECK_EQ(command.GetSwitchValueASCII("ozone-platform"), "x11");
  CHECK_EQ(command.GetSwitchValueASCII("gtk-version"), "4");
  browser_context = profile;
  QuitCallback() = std::move(quit);
  ui_library = dlopen(command.GetSwitchValuePath("eidos-ui-library").value().c_str(),
                      RTLD_NOW | RTLD_LOCAL);
  CHECK(ui_library) << dlerror();
  auto start = reinterpret_cast<EidosChromiumStart>(dlsym(ui_library, "eidos_chromium_start"));
  stop_ui = reinterpret_cast<EidosChromiumStop>(dlsym(ui_library, "eidos_chromium_stop"));
  CHECK(start && stop_ui);
  CHECK(start(&api));
  return true;
}
void Stop() {
  if (stop_ui) stop_ui();
  stop_ui = nullptr;
  browser_context = nullptr;
  QuitCallback().Reset();
  // Keep the library mapped until process exit: GTK retains registered GTypes.
}
}  // namespace eidos_chromium
