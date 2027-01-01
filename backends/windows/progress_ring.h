#pragma once
#include <winrt/Microsoft.UI.Xaml.Markup.h>

namespace eidos_controls {
struct ProgressRing {
  ui::Grid root;
  ui::ProgressRing peer;
  xaml::FrameworkElement arc{nullptr};
  bool stationary = false, suspended = false;

  void present() {
    // Keep one native range peer. A stationary illustration must never set
    // the value of an unknown task or expose a second accessibility stop.
    if (stationary && !arc) {
      arc = xaml::Markup::XamlReader::Load(
          LR"(<Viewbox xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
                       IsHitTestVisible="False">
                 <Canvas Width="24" Height="24">
                   <Path Data="M12,2 A10,10 0 0 1 22,12"
                         Stroke="{ThemeResource AccentFillColorDefaultBrush}"
                         StrokeThickness="3" StrokeStartLineCap="Round"
                         StrokeEndLineCap="Round"/>
                 </Canvas>
               </Viewbox>)").as<xaml::FrameworkElement>();
      xaml::Automation::AutomationProperties::SetAccessibilityView(
          arc, xaml::Automation::Peers::AccessibilityView::Raw);
      root.Children().Append(arc);
    }
    if (arc)
      arc.Visibility(stationary ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
    peer.IsActive(!stationary && (!suspended || !peer.IsIndeterminate()));
  }

  static bool apply(void *data, EidosBytes bytes) {
    Reader reader(bytes);
    auto mode = reader.integer(4);
    double value = reader.number();
    bool unknown = mode != 0 && mode != 2;
    if (!reader.done() || mode > 5 || !std::isfinite(value) || value < 0 ||
        value > 1 || (unknown && value != 0))
      return false;

    auto &ring = *static_cast<ProgressRing *>(data);
    using AX = xaml::Automation::AutomationProperties;
    bool decorative = mode == 2 || mode == 3 || mode == 5;
    if (decorative)
      AX::SetAccessibilityView(ring.peer, xaml::Automation::Peers::AccessibilityView::Raw);
    if (!unknown)
      ring.peer.Value(value * 100);
    ring.peer.IsIndeterminate(unknown);
    ring.stationary = mode >= 4;
    ring.present();
    if (!decorative)
      ring.peer.ClearValue(AX::AccessibilityViewProperty());
    return true;
  }

  static bool create(void *, EidosBytes name, EidosBytes properties,
                     EidosNativeCallbacks, EidosNativeView *out) {
    auto ring = std::make_unique<ProgressRing>();
    ring->root.IsHitTestVisible(false);
    ring->root.IsTabStop(false);
    ring->peer.IsHitTestVisible(false);
    ring->peer.IsTabStop(false);
    ring->peer.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
    ring->peer.VerticalAlignment(xaml::VerticalAlignment::Stretch);
    ring->peer.MinWidth(0);
    ring->peer.MinHeight(0);
    if (!label(ring->peer, name) || !apply(ring.get(), properties))
      return false;
    ring->root.Children().InsertAt(0, ring->peer);
    *out = {ring->root, ring.get(), apply,
            [](void *, float width, float height) -> EidosUiSize {
              float side = std::min({24.f, width < 0 ? 24.f : width,
                                     height < 0 ? 24.f : height});
              return {side, side};
            },
            [](void *data) { delete static_cast<ProgressRing *>(data); },
            [](void *) { return false; }, nullptr,
            [](void *data, bool suspended) {
              auto &ring = *static_cast<ProgressRing *>(data);
              ring.suspended = suspended;
              ring.present();
            }};
    ring.release();
    return true;
  }
};
} // namespace eidos_controls
