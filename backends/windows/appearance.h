#pragma once
#include "focus.h"
#include "runtime.h"
#include <stdexcept>
#include <string_view>
#include <winrt/Windows.UI.Text.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.h>

namespace eidos_appearance {
enum Property : uint32_t {
  Background = 1,
  Foreground = 2,
  Border = 4,
  FontSize = 8,
  BorderWidth = 16,
  Radius = 32,
  Opacity = 64,
  Family = 1024,
  Weight = 2048,
  Italic = 4096,
  HoverBackground = 8192,
  ButtonLeading = 16384,
  Prominent = 1u << 15,
  Plain = 1u << 16,
  Destructive = 1u << 17,
  ButtonTrailing = 1u << 19,
  ErrorText = 1u << 20,
  TabularDigits = 1u << 21,
  SecondaryText = 1u << 22,
  FocusBorder = 1u << 23,
  CharacterEllipsis = 1u << 24,
  SecondaryPlaceholder = 1u << 25,
  InsetFreeText = 1u << 26,
  InnerBorderBackground = 1u << 27
};
inline winrt::Windows::UI::Color unpackColor(uint32_t rgba) {
  return {uint8_t(rgba), uint8_t(rgba >> 24), uint8_t(rgba >> 16),
          uint8_t(rgba >> 8)};
}
inline xaml::Media::SolidColorBrush brush(uint32_t rgba) {
  return xaml::Media::SolidColorBrush(unpackColor(rgba));
}
constexpr uint32_t Text = Foreground | FontSize | Family | Weight | Italic;
constexpr uint32_t Stroke = Border | BorderWidth | Radius | FocusBorder;

// ThemeResource expressions follow the actual XAML subtree, including contrast
// themes. Parse each fixed style on first use and keep it on its UI-thread host.
inline void semanticStyle(xaml::FrameworkElement const &view, xaml::Style &style,
                          bool enabled, wchar_t const *markup) {
  if (!enabled) {
    view.ClearValue(xaml::FrameworkElement::StyleProperty());
    return;
  }
  if (!style)
    style = xaml::Markup::XamlReader::Load(markup).as<xaml::Style>();
  view.Style(style);
}

// Keep the native template and override only its placeholder resources.
// WinUI uses a sentinel color for TextFillColorSecondary in contrast themes.
// Match the secondary text brush there with the system window text color.
inline void secondaryPlaceholder(EidosHost::Node &node, bool enabled) {
  auto dictionaries = node.view.Resources().MergedDictionaries();
  if (!enabled) {
    uint32_t index;
    if (node.placeholderResources &&
        dictionaries.IndexOf(node.placeholderResources, index))
      dictionaries.RemoveAt(index);
    node.placeholderResources = nullptr;
    return;
  }
  if (node.placeholderResources)
    return;
  node.placeholderResources = xaml::Markup::XamlReader::Load(
      LR"(<ResourceDictionary xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
                               xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
            <ResourceDictionary.ThemeDictionaries>
              <ResourceDictionary x:Key="Default">
                <SolidColorBrush x:Key="TextControlPlaceholderForeground" Color="{ThemeResource TextFillColorSecondary}"/>
                <SolidColorBrush x:Key="TextControlPlaceholderForegroundPointerOver" Color="{ThemeResource TextFillColorSecondary}"/>
                <SolidColorBrush x:Key="TextControlPlaceholderForegroundFocused" Color="{ThemeResource TextFillColorSecondary}"/>
              </ResourceDictionary>
              <ResourceDictionary x:Key="HighContrast">
                <SolidColorBrush x:Key="TextControlPlaceholderForeground" Color="{ThemeResource SystemColorWindowTextColor}"/>
                <SolidColorBrush x:Key="TextControlPlaceholderForegroundPointerOver" Color="{ThemeResource SystemColorWindowTextColor}"/>
                <SolidColorBrush x:Key="TextControlPlaceholderForegroundFocused" Color="{ThemeResource SystemColorWindowTextColor}"/>
              </ResourceDictionary>
            </ResourceDictionary.ThemeDictionaries>
          </ResourceDictionary>)")
                                  .as<xaml::ResourceDictionary>();
  dictionaries.Append(node.placeholderResources);
}

inline void placeholderColor(EidosHost::Node &node, bool enabled, uint32_t rgba) {
  if (!enabled) {
    if (!node.placeholderOverride)
      return;
    node.placeholderOverride = false;
    // Restore the theme expressions replaced by the explicit local colors.
    secondaryPlaceholder(node, false);
    if (node.appearance.mask & SecondaryPlaceholder)
      secondaryPlaceholder(node, true);
    return;
  }
  secondaryPlaceholder(node, true);
  node.placeholderOverride = true;
  // Mutate the brushes already held by the live template, including hover and
  // focus. Leave the separate high-contrast brushes bound to system colors.
  auto normal = node.placeholderResources.ThemeDictionaries()
                    .Lookup(winrt::box_value(L"Default"))
                    .as<xaml::ResourceDictionary>();
  auto color = unpackColor(rgba);
  for (auto key : {L"TextControlPlaceholderForeground",
                   L"TextControlPlaceholderForegroundPointerOver",
                   L"TextControlPlaceholderForegroundFocused"})
    normal.Lookup(winrt::box_value(key))
        .as<xaml::Media::SolidColorBrush>().Color(color);
}

// Keep WinUI in charge of capture, drag-out, reentry and keyboard activation.
// Change live brushes in place so an active visual state sees palette updates.
inline void buttonBrush(xaml::ResourceDictionary const &resources,
                        wchar_t const *name, bool enabled, uint32_t rgba) {
  auto key = winrt::box_value(name);
  if (resources.HasKey(key)) {
    if (enabled)
      resources.Lookup(key).as<xaml::Media::SolidColorBrush>().Color(unpackColor(rgba));
    else
      resources.Remove(key);
  } else if (enabled)
    resources.Insert(key, brush(rgba));
}

inline void buttonFeedback(EidosHost::Node &node, bool enabled,
                           uint32_t hover, uint32_t pressed) {
  if (!enabled && !node.buttonFeedback)
    return;
  node.buttonFeedback = enabled;
  auto resources = node.view.Resources();
  // The regular and SubtleButtonStyle templates use separate resource keys.
  buttonBrush(resources, L"ButtonBackgroundPointerOver",
              enabled || (node.appearance.mask & HoverBackground),
              enabled ? hover : node.appearance.hover_background_rgba);
  buttonBrush(resources, L"SubtleButtonBackgroundPointerOver", enabled, hover);
  for (auto key : {L"ButtonBackgroundPressed", L"SubtleButtonBackgroundPressed"})
    buttonBrush(resources, key, enabled, pressed);
  for (auto key : {L"ButtonBackgroundDisabled", L"SubtleButtonBackgroundDisabled"})
    buttonBrush(resources, key, enabled, 0);
}

inline uint32_t changes(EidosAppearance const &before,
                        EidosAppearance const &value) {
  uint32_t changed = before.mask ^ value.mask;
  if (before.foreground_rgba != value.foreground_rgba)
    changed |= Foreground;
  if (before.background_rgba != value.background_rgba)
    changed |= Background;
  if (before.hover_background_rgba != value.hover_background_rgba)
    changed |= HoverBackground;
  if (before.border_rgba != value.border_rgba)
    changed |= Border;
  if (before.font_size != value.font_size)
    changed |= FontSize;
  if (before.font_weight != value.font_weight)
    changed |= Weight;
  if (before.font_italic != value.font_italic)
    changed |= Italic;
  if (before.border_width != value.border_width)
    changed |= BorderWidth;
  if (before.corner_radius != value.corner_radius)
    changed |= Radius;
  if (before.opacity != value.opacity)
    changed |= Opacity;
  return changed & (before.mask | value.mask);
}
template <class T>
void text(T const &view, uint32_t changed, EidosAppearance const &value) {
  if (changed & Foreground) {
    if (value.mask & Foreground)
      view.Foreground(brush(value.foreground_rgba));
    else
      view.ClearValue(T::ForegroundProperty());
  }
  if (changed & Family) {
    if (value.mask & Family)
      view.FontFamily(xaml::Media::FontFamily(winrt::to_hstring(std::string_view(
          reinterpret_cast<const char *>(value.font_family.data), value.font_family.len))));
    else
      view.ClearValue(T::FontFamilyProperty());
  }
  if (changed & Weight) {
    if (value.mask & Weight)
      view.FontWeight({static_cast<uint16_t>(value.font_weight)});
    else
      view.ClearValue(T::FontWeightProperty());
  }
  if (changed & Italic) {
    using winrt::Windows::UI::Text::FontStyle;
    if (value.mask & Italic)
      view.FontStyle(value.font_italic ? FontStyle::Italic : FontStyle::Normal);
    else
      view.ClearValue(T::FontStyleProperty());
  }
  if (changed & FontSize) {
    if (value.mask & FontSize)
      view.FontSize(value.font_size);
    else
      view.ClearValue(T::FontSizeProperty());
  }
}
template <class T>
void stroke(T const &view, uint32_t changed, EidosAppearance const &value) {
  if (changed & Border) {
    if (value.mask & Border)
      view.BorderBrush(brush(value.border_rgba));
    else
      view.ClearValue(T::BorderBrushProperty());
  }
  if (changed & BorderWidth) {
    if (value.mask & BorderWidth) {
      double w = value.border_width;
      view.BorderThickness({w, w, w, w});
    } else
      view.ClearValue(T::BorderThicknessProperty());
  }
  if (changed & Radius) {
    if (value.mask & Radius) {
      double r = value.corner_radius;
      view.CornerRadius({r, r, r, r});
    } else
      view.ClearValue(T::CornerRadiusProperty());
  }
}
template <class T>
void background(T const &view, EidosAppearance const &value) {
  if (value.mask & Background)
    view.Background(brush(value.background_rgba));
  else
    view.ClearValue(T::BackgroundProperty());
}

// Keep the original TextBox and template for editing, selection, IME and UIA.
// Local resources keep template state changes from restoring a second outline.
inline void plainInput(EidosHost::Node &node, uint32_t insets) {
  auto box = node.view.as<controls::TextBox>();
  node.plainInput = true;
  double x = insets & 0xffff, y = insets >> 16;
  box.Padding({x, y, x, y});
  // Taffy owns the minimum size. WinUI's theme minima can exceed it.
  box.MinWidth(0);
  box.MinHeight(0);
  box.UseSystemFocusVisuals(false);
  auto clear = brush(0);
  if (!(node.appearance.mask & Background))
    box.Background(clear);
  if (!(node.appearance.mask & BorderWidth))
    box.BorderThickness(xaml::Thickness{});
  auto resources = box.Resources();
  for (auto key : {L"TextControlBackgroundPointerOver",
                   L"TextControlBackgroundFocused", L"TextControlBackgroundDisabled",
                   L"TextControlBorderBrush", L"TextControlBorderBrushPointerOver",
                   L"TextControlBorderBrushFocused", L"TextControlBorderBrushDisabled",
                   L"TextControlElevationBorderBrush", L"TextControlElevationBorderFocusedBrush"})
    resources.Insert(winrt::box_value(key), clear);
}

// Keep the border outside the Taffy layout and out of the input tree. The
// original element remains the target for measurement, focus and events.
inline void decorate(EidosHost &host, EidosHost::Node &n) {
  auto parent = n.parent < 0 ? host.root : host.nodes.at(n.parent).content;
  auto children = parent.Children();
  uint32_t index;
  if (!children.IndexOf(n.view, index))
    throw std::runtime_error("Detached Eidos element");
  controls::Grid grid;
  controls::Border outline;
  outline.IsHitTestVisible(false);
  if (n.progressPeer || n.separator) {
    grid.IsHitTestVisible(false);
  } else if ((n.disabled && n.kind != EIDOS_UI_SCRIM) || n.decorativeText ||
             n.kind == EIDOS_UI_OTP_DISPLAY) {
    grid.IsHitTestVisible(false);
    n.view.ClearValue(xaml::UIElement::IsHitTestVisibleProperty());
  }
  if (n.decorativeText || n.kind == EIDOS_UI_SCRIM)
    xaml::Automation::AutomationProperties::SetAccessibilityView(
        grid, xaml::Automation::Peers::AccessibilityView::Raw);
  grid.Width(n.view.Width());
  grid.Height(n.view.Height());
  controls::Canvas::SetLeft(grid, controls::Canvas::GetLeft(n.view));
  controls::Canvas::SetTop(grid, controls::Canvas::GetTop(n.view));
  if (n.appearance.mask & Opacity)
    n.view.ClearValue(xaml::UIElement::OpacityProperty());
  // Adding the first border to a live layout can temporarily detach an
  // editor below it. Restore focus only when it belonged to this subtree.
  xaml::UIElement restore{nullptr};
  if (n.view.IsLoaded()) {
    auto focused = eidos_focus::focused(&host);
    for (auto cursor = focused; cursor; cursor = eidos_focus::parent(cursor)) {
      if (cursor == n.view) {
        restore = focused.try_as<xaml::UIElement>();
        break;
      }
    }
  }
  auto state = restore ? restore.FocusState() : xaml::FocusState::Unfocused;
  children.RemoveAt(index);
  // The mounted wrapper now owns visibility, including a prior hide.
  if (n.view.Visibility() == xaml::Visibility::Collapsed) {
    grid.Visibility(xaml::Visibility::Collapsed);
    n.view.ClearValue(xaml::UIElement::VisibilityProperty());
  }
  grid.Children().Append(n.view);
  grid.Children().Append(outline);
  children.InsertAt(index, grid);
  n.decoration = grid;
  if (restore && state != xaml::FocusState::Unfocused &&
      restore.FocusState() == xaml::FocusState::Unfocused)
    restore.Focus(state);
}
inline void listBackground(controls::Control const &button, bool selected) {
  auto resources = xaml::Application::Current().Resources();
  auto key = winrt::box_value(L"SubtleFillColorSecondaryBrush");
  if (selected && resources.HasKey(key))
    button.Background(resources.Lookup(key).as<xaml::Media::Brush>());
  else
    button.ClearValue(controls::Control::BackgroundProperty());
}
// The rounded Grid owns the surface, including translucent overrides. A
// second fill on its inner Canvas would double the alpha or hide the corners.
inline void overlayAppearance(EidosHost::Node &node,
                              EidosAppearance const &value, uint32_t changed) {
  if (changed & Radius) {
    double radius = value.mask & Radius ? value.corner_radius : 10.;
    node.decoration.CornerRadius({radius, radius, radius, radius});
  }
  if (!(changed & Background))
    return;
  if (value.mask & Background) {
    node.decoration.Background(brush(value.background_rgba));
    return;
  }
  auto resources = xaml::Application::Current().Resources();
  auto fill = winrt::box_value(L"SolidBackgroundFillColorBaseBrush");
  if (resources.HasKey(fill))
    node.decoration.Background(resources.Lookup(fill).as<xaml::Media::Brush>());
  else
    node.decoration.ClearValue(controls::Panel::BackgroundProperty());
}
// Keep the Canvas and its live controls in place. The optional fill stretches
// behind it, leaving the existing outline above content and out of layout.
inline void innerBackground(EidosHost::Node &node, EidosAppearance const &value,
                            uint32_t changed) {
  auto children = node.decoration.Children();
  const bool hasFill = children.Size() == 3;
  if (!(value.mask & InnerBorderBackground) || !(value.mask & Background)) {
    if (hasFill)
      children.RemoveAt(0);
    background(node.content.as<controls::Panel>(), value);
    return;
  }
  auto fill = hasFill ? children.GetAt(0).as<controls::Border>() : controls::Border();
  if (!hasFill) {
    fill.IsHitTestVisible(false);
    fill.BackgroundSizing(controls::BackgroundSizing::InnerBorderEdge);
    fill.BorderBrush(brush(0));
    // Keep the panel's hit area without painting its color twice.
    node.content.Background(brush(0));
    children.InsertAt(0, fill);
    changed |= Background | BorderWidth | Radius;
  }
  if (changed & Background)
    background(fill, value);
  stroke(fill, changed & (BorderWidth | Radius), value);
}
inline void badgeDefaults(controls::ContentControl const &badge, uint32_t mask) {
  if (!(mask & Radius)) badge.CornerRadius({64, 64, 64, 64});
  if (!(mask & FontSize)) badge.FontSize(12);
  if (!(mask & Weight)) badge.FontWeight({600});
  if (!(mask & Background)) {
    auto resources = xaml::Application::Current().Resources();
    auto key = winrt::box_value(L"SubtleFillColorSecondaryBrush");
    if (resources.HasKey(key))
      badge.Background(resources.Lookup(key).as<xaml::Media::Brush>());
  }
}
} // namespace eidos_appearance

inline void appearance(EidosHost &host, EidosHost::Node &node,
                       EidosAppearance value) {
  using namespace eidos_appearance;
  auto changed = changes(node.appearance, value);
  bool buttonNode = node.kind == EIDOS_UI_BUTTON ||
                    node.kind == EIDOS_UI_CONTENT_BUTTON;
  if (buttonNode && (changed & (Prominent | Plain)) && node.view.try_as<controls::Button>()) {
    auto button = node.view.as<controls::Primitives::ButtonBase>();
    auto resources = xaml::Application::Current().Resources();
    auto key = winrt::box_value(value.mask & Prominent ? L"AccentButtonStyle"
                                                      : L"SubtleButtonStyle");
    if ((value.mask & (Prominent | Plain)) && resources.HasKey(key))
      button.Style(resources.Lookup(key).as<xaml::Style>());
    else
      button.ClearValue(xaml::FrameworkElement::StyleProperty());
  }
  if (buttonNode && (changed & (HoverBackground | ButtonLeading | ButtonTrailing))) {
    auto button = node.view.as<controls::Primitives::ButtonBase>();
    if ((changed & HoverBackground) && !node.buttonFeedback)
      buttonBrush(button.Resources(), L"ButtonBackgroundPointerOver",
                  value.mask & HoverBackground, value.hover_background_rgba);
    if (node.kind == EIDOS_UI_BUTTON && (changed & (ButtonLeading | ButtonTrailing))) {
      if (value.mask & (ButtonLeading | ButtonTrailing)) {
        button.HorizontalContentAlignment(value.mask & ButtonTrailing
            ? xaml::HorizontalAlignment::Right : xaml::HorizontalAlignment::Left);
        auto padding = button.Padding();
        padding.Left = padding.Right = 12;
        button.Padding(padding);
      } else {
        button.ClearValue(controls::Control::HorizontalContentAlignmentProperty());
        button.ClearValue(controls::Control::PaddingProperty());
      }
    }
  }
  if (value.mask & Family) {
    std::string_view family(reinterpret_cast<const char *>(value.font_family.data),
                            value.font_family.len);
    if (node.fontFamily != family) {
      node.fontFamily.assign(family);
      changed |= Family;
    }
  } else
    node.fontFamily.clear();
  // Independent opacity animation needs only the mounted element.
  if (changed & (Text | Stroke | Background | InnerBorderBackground)) {
    if (auto control = node.view.try_as<controls::Control>()) {
      auto textChanges = changed;
      if (node.kind == EIDOS_UI_CONTENT_BUTTON && (changed & Foreground)) {
        // Keep the template's disabled foreground in effect during palette
        // changes. Only mutate a brush we created for this button.
        if (value.mask & Foreground) {
          if (node.buttonForeground &&
              control.ReadLocalValue(controls::Control::ForegroundProperty()) == node.buttonForeground)
            node.buttonForeground.Color(unpackColor(value.foreground_rgba));
          else {
            node.buttonForeground = brush(value.foreground_rgba);
            control.Foreground(node.buttonForeground);
          }
          textChanges &= ~Foreground;
        } else
          node.buttonForeground = nullptr;
      }
      text(control, textChanges, value);
      if (changed & Background) {
        if (node.listSelected && !(value.mask & Background))
          listBackground(control, true);
        else
          background(control, value);
      }
      stroke(control, changed, value);
      if (node.plainInput) {
        // Removing an explicit override restores the plain field baseline.
        const auto removed = changed & ~value.mask;
        if (removed & Background)
          control.Background(brush(0));
        if (removed & BorderWidth)
          control.BorderThickness(xaml::Thickness{});
      }
    } else {
      if (changed & Text)
        if (auto label = node.view.try_as<controls::TextBlock>())
          text(label, changed, value);
      auto panel = (changed & Background) ? node.view.try_as<controls::Panel>()
                                          : nullptr;
      if (!node.decoration &&
          (changed & value.mask & (Stroke | (panel ? 0u : Background)))) {
        decorate(host, node);
        // The old opacity was cleared when the wrapper took ownership.
        changed |= value.mask & Opacity;
      }
      if (node.overlayKind)
        overlayAppearance(node, value, changed);
      else if (node.decoration &&
               (node.kind == EIDOS_UI_COLUMN || node.kind == EIDOS_UI_ROW ||
                node.kind == EIDOS_UI_STACK) &&
               ((node.appearance.mask | value.mask) & InnerBorderBackground) &&
               (changed & (Background | BorderWidth | Radius | InnerBorderBackground)))
        innerBackground(node, value, changed);
      else if (changed & Background) {
        if (!panel)
          background(node.decoration.as<controls::Panel>(), value);
        else if ((node.kind == EIDOS_UI_CANVAS || node.kind == EIDOS_UI_SCRIM) &&
                 !(value.mask & Background))
          panel.Background(brush(0)); // Keep transparent pixels hit-testable.
        else
          background(panel, value);
      }
      if (node.decoration && (changed & Stroke)) {
        auto children = node.decoration.Children();
        auto outline = children.GetAt(children.Size() - 1).as<controls::Border>();
        stroke(outline, changed, value);
        if ((changed & FocusBorder) &&
            (node.kind == EIDOS_UI_COLUMN || node.kind == EIDOS_UI_ROW ||
             node.kind == EIDOS_UI_STACK))
          semanticStyle(outline, host.focusBorderStyle, value.mask & FocusBorder,
              LR"(<Style xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" TargetType="Border">
                    <Setter Property="BorderBrush" Value="{ThemeResource FocusStrokeColorOuterBrush}"/>
                  </Style>)");
        if (!node.overlayKind && (changed & Radius)) {
          if (value.mask & Radius) {
            double r = value.corner_radius;
            node.decoration.CornerRadius({r, r, r, r});
          } else
            node.decoration.ClearValue(controls::Grid::CornerRadiusProperty());
        }
      }
    }
  }
  if (changed & Opacity) {
    if (!(value.mask & Opacity))
      node.mounted().ClearValue(xaml::UIElement::OpacityProperty());
    else if (node.decoration)
      node.decoration.Opacity(value.opacity);
    else
      node.view.Opacity(value.opacity);
  }
  if (buttonNode && (changed & (Destructive | Foreground)) &&
      !(value.mask & Foreground)) {
    auto button = node.view.as<controls::Primitives::ButtonBase>();
    auto resources = xaml::Application::Current().Resources();
    auto key = winrt::box_value(L"SystemFillColorCriticalBrush");
    if ((value.mask & Destructive) && resources.HasKey(key))
      button.Foreground(resources.Lookup(key).as<xaml::Media::Brush>());
    else
      button.ClearValue(controls::Control::ForegroundProperty());
  }
  if (node.kind == EIDOS_UI_INPUT && !node.placeholderOverride &&
      (changed & SecondaryPlaceholder))
    secondaryPlaceholder(node, value.mask & SecondaryPlaceholder);
  if (node.kind == EIDOS_UI_TEXT && (changed & (CharacterEllipsis | InsetFreeText))) {
    auto label = node.view.as<controls::TextBlock>();
    if (changed & InsetFreeText) {
      if (value.mask & InsetFreeText)
        label.Padding(xaml::Thickness{});
      else
        label.ClearValue(controls::TextBlock::PaddingProperty());
    }
    if (value.mask & (CharacterEllipsis | InsetFreeText)) {
      label.TextWrapping(xaml::TextWrapping::NoWrap);
      label.TextTrimming(value.mask & CharacterEllipsis
                             ? xaml::TextTrimming::CharacterEllipsis
                             : xaml::TextTrimming::Clip);
      label.MaxLines(1);
    } else {
      label.TextWrapping(xaml::TextWrapping::Wrap);
      label.ClearValue(controls::TextBlock::TextTrimmingProperty());
      label.ClearValue(controls::TextBlock::MaxLinesProperty());
    }
    // The original string stays on the peer for accessibility and reflow.
    node.measuredEpoch = 0;
  }
  if (node.kind == EIDOS_UI_TEXT && (changed & SecondaryText))
    semanticStyle(node.view, host.secondaryTextStyle, value.mask & SecondaryText,
        LR"(<Style xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" TargetType="TextBlock">
              <Setter Property="Foreground" Value="{ThemeResource TextFillColorSecondaryBrush}"/>
            </Style>)");
  if (node.kind == EIDOS_UI_TEXT && (changed & TabularDigits)) {
    using xaml::Documents::Typography;
    if (value.mask & TabularDigits)
      Typography::SetNumeralAlignment(node.view, xaml::FontNumeralAlignment::Tabular);
    else
      node.view.ClearValue(Typography::NumeralAlignmentProperty());
  }
  if (node.kind == EIDOS_UI_TEXT && (changed & (ErrorText | Foreground)) &&
      !(value.mask & Foreground)) {
    auto label = node.view.as<controls::TextBlock>();
    auto resources = xaml::Application::Current().Resources();
    auto key = winrt::box_value(L"SystemFillColorCriticalBrush");
    if ((value.mask & ErrorText) && resources.HasKey(key))
      label.Foreground(resources.Lookup(key).as<xaml::Media::Brush>());
    else
      label.ClearValue(controls::TextBlock::ForegroundProperty());
  }
  if (node.kind == EIDOS_UI_ICON && (changed & Foreground)) {
    auto icon = node.view.as<controls::FontIcon>();
    if (value.mask & Foreground)
      icon.Foreground(brush(value.foreground_rgba));
    else
      icon.ClearValue(controls::IconElement::ForegroundProperty());
  }
  if (node.kind == EIDOS_UI_BADGE) badgeDefaults(node.view.as<controls::ContentControl>(), value.mask);
  value.font_family = {}; // Borrowed batch storage.
  node.appearance = value;
}

inline void syncEnabled(EidosHost &host) {
  for (auto &[id, node] : host.nodes) {
    bool enabled = eidos_focus::enabled(&host, node);
    bool blocked = host.modal && node.parent == 0 && host.modal != id && node.overlayKind != 4;
    if (node.overlayBlocked != blocked) {
      node.overlayBlocked = blocked;
      if (blocked || node.decorativeText || node.kind == EIDOS_UI_SCRIM ||
          (node.buttonAxHidden && !node.decoration))
        xaml::Automation::AutomationProperties::SetAccessibilityView(
            node.mounted(), xaml::Automation::Peers::AccessibilityView::Raw);
      else
        node.mounted().ClearValue(xaml::Automation::AutomationProperties::AccessibilityViewProperty());
    }
    if (node.disabled == !enabled)
      continue;
    node.disabled = !enabled;
    if (!enabled) node.cancelScrim();
    if (!enabled && node.observeComposition) host.cancelComposition(id);
    if (node.selectableText) {
      node.view.IsTabStop(enabled);
      node.view.as<controls::TextBlock>().IsTextSelectionEnabled(enabled);
    }
    // A disabled scrim still blocks input while suppressing dismissal.
    if (node.separator || node.decorativeText || node.kind == EIDOS_UI_OTP_DISPLAY ||
        node.kind == EIDOS_UI_SCRIM)
      continue;
    if (node.progressPeer) {
      node.progressPeer.IsEnabled(enabled);
      continue;
    }
    if (auto control = node.view.try_as<controls::Control>()) {
      if (enabled)
        control.ClearValue(controls::Control::IsEnabledProperty());
      else
        control.IsEnabled(false);
    } else {
      if (enabled)
        node.mounted().ClearValue(xaml::UIElement::IsHitTestVisibleProperty());
      else
        node.mounted().IsHitTestVisible(false);
    }
    if (node.native.suspend)
      node.native.suspend(node.native.state, !enabled);
  }
}
