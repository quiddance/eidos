// Compile in the Chromium source build with its generated headers and flags.
// This checks type boundaries; it does not implement cross-compositor embedding.
#include <type_traits>
#include <utility>
#include "content/public/browser/web_contents.h"
#include "ui/ozone/platform/wayland/host/wayland_window.h"

struct _GtkWidget;
struct wl_surface;
using GtkWidget = _GtkWidget;
using ChromiumView = decltype(std::declval<content::WebContents&>().GetNativeView());
static_assert(!std::is_convertible_v<ChromiumView, GtkWidget*>);
static_assert(std::is_same_v<decltype(std::declval<ui::WaylandWindow&>().parent_window()),
                             ui::WaylandWindow*>);
static_assert(!std::is_convertible_v<wl_surface*, ui::WaylandWindow*>);

// The public API cannot take GTK's borrowed wl_surface as its native parent.
// A future implementation needs an explicit compositor/surface transport and
// input/lifecycle contract, not a pointer cast between these native types.
