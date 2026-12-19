# Designing native Eidos components

An action called **Add task** has the same meaning on every platform. On a Mac it might sit in a window toolbar. On a phone it needs room for a thumb. Share the action, its enabled state, its label and its position in the task flow. Let the host choose the control, glyph, material and feedback.

For code examples, see [navigation and application structure](navigation.md), [native controls](controls.md), [layout](layout.md) and [native integration](native-integration.md).

For the differences between a system prompt, a custom dialog and an anchored menu, see [overlays and popup menus](overlays.md#platform-guidance).

For keyboard traversal in search results and hierarchical data, see the [advanced controls checklist](advanced-controls.md#appearance-and-platform-behavior).

For date ranges, cell editing and responsive collections, see [specialized controls](specialized-controls.md#appearance-and-platform-behavior).

See [platform checks for forms, actions and feedback](forms-actions-feedback.md#platform-checks) for mixed selections, password entry and recovery actions.

## Choose the smallest native control that fits

1. Use `ui.button("Add task", add)` for a text action. It gets a native title, intrinsic measurement, focus handling and activation.
2. Use [button content](controls.md#buttons-and-icons) for a glyph, multiple lines or a status next to the title. Give the whole action a name. Keep independent actions in separate controls.
3. For a compound component, decide who owns each interaction. A selectable row can contain a separate trailing action. A row that acts as one button has one accessibility stop. A list owns selection and keyboard traversal. Its buttons own activation.
4. Use the system presentation for commands, pickers and dialogs where available. If the toolkit has a control Eidos doesn't expose, use a [native extension](native-integration.md#add-a-native-control) to keep its platform behavior.

### Keep the design system portable

Give tokens a purpose such as `text/secondary`, `space/section` or `action/destructive`. Start with system fonts and theme colors. Leave a property unset when the system should choose it. In particular, a fixed background, border or radius can replace native button chrome. Clearing a style should restore the original control appearance.

Choose a variant before assigning colors. **Prominent** draws attention to the main action. **Plain** works for a secondary action in a group. **Destructive** marks an operation such as deleting a draft. Use a specific verb and provide undo or confirmation when appropriate. Keep selection in the model, press and hover on the control, and focus indication with the host. An accent color alone never communicates state.

For a custom brand treatment, check the normal, pressed, disabled, focused and selected states against the actual background. Test a long translation, larger text and both color schemes. Keep custom hover styles optional. Touch, keyboard and assistive technology users need access to every action without hovering.

## Choose the right control for a small space

Keep the label visible when a validation message appears. A search field should offer an obvious way to clear the query. Use a short segmented control when each option changes the same view. Switch to a menu when translations or large type make the segments hard to read. Use a badge to draw attention to a count or status, and keep the action on the item it describes.

| Platform | Native presentation and guidance |
| --- | --- |
| macOS | Use a search field in the toolbar or beside the list it filters. Keep segment titles short. Eidos uses AppKit’s [search field](https://developer.apple.com/design/human-interface-guidelines/search-fields) and [segmented control](https://developer.apple.com/design/human-interface-guidelines/segmented-controls). |
| iOS and iPadOS | UIKit supplies the search keyboard, clear action and selected segment. Account for the software keyboard and provide a way to finish numeric entry. Use [text field guidance](https://developer.apple.com/design/human-interface-guidelines/text-fields) for labels and feedback. |
| Android | The host groups radio buttons for single selection and uses a native editable field with a separate clear action for search. Follow the [segmented button pattern](https://developer.android.com/develop/ui/compose/components/segmented-button) and keep [long-press tooltips](https://developer.android.com/develop/ui/views/components/tooltips) supplementary. |
| Windows | Use the [SelectorBar](https://learn.microsoft.com/en-us/windows/apps/develop/ui/controls/selector-bar) pattern for peer views. Reserve [tooltips](https://learn.microsoft.com/en-us/windows/apps/design/controls/tooltips) for information that adds to the visible label. |
| Linux | Use the GTK search entry and linked toggle buttons. Follow GNOME guidance on [search](https://developer.gnome.org/hig/patterns/nav/search.html), [text fields](https://developer.gnome.org/hig/patterns/controls/text-fields.html) and [tooltips](https://developer.gnome.org/hig/patterns/feedback/tooltips.html). |

## Apple platforms

### Materials and effects

Build with a current SDK and inspect standard controls before styling them. Apple places Liquid Glass on the layer that controls and navigates content. Keep documents, rows, cards and reading surfaces quiet. Leave room around a floating toolbar and let the system handle changes in contrast, scroll edges and motion. Stacking translucent backgrounds can make the controls and the content underneath harder to read. See [Adopting Liquid Glass](https://developer.apple.com/documentation/technologyoverviews/adopting-liquid-glass) and [Materials](https://developer.apple.com/design/human-interface-guidelines/materials).

Use `apple::glass: true` selectively on a button. With the 26 SDK and a supported OS, the Apple host can apply the native glass bezel or button configuration. On older systems it uses standard button styling. Other platforms ignore the hint. A plain button or a custom background can suppress the effect. Avoid drawing a blur, shine or fixed translucent fill to imitate the material. Check Reduce Transparency, Increase Contrast and Reduce Motion using the system settings. See [Apple accessibility guidance](https://developer.apple.com/design/human-interface-guidelines/accessibility).

Use [SF Symbols](https://developer.apple.com/design/human-interface-guidelines/sf-symbols/) for familiar actions and match their visual weight to the title. `Icon::Back` conveys navigation direction even when the interface reads right to left. Keep the accessible label in the language of the app.

### macOS

Use AppKit's control sizes, system type, window toolbar and menu conventions. Keep common commands discoverable through the menu bar and give them familiar keyboard shortcuts. Use native focus rings, text selection and contextual menus. A highlighted button doesn't automatically become the Return key action. Set up the command separately.

For a project browser, keep the sidebar, list and detail visible while space permits. Let the user resize panes and hide the sidebar. Move secondary toolbar actions to overflow before truncating important content. A popover suits a short task tied to a control. A document-specific decision belongs in a sheet attached to the window. See [Designing for macOS](https://developer.apple.com/design/human-interface-guidelines/designing-for-macos) and [Sidebars](https://developer.apple.com/design/human-interface-guidelines/sidebars).

### iOS

Use UIKit controls, Dynamic Type and the usable area inside the screen edges and keyboard. Aim for a 44 × 44 pt hit region for a button, even when its symbol is smaller. Keep the whole actionable row tappable. Allow labels to grow or wrap before reducing the font. Check the screen at the largest accessibility text size.

On compact widths, let the person move from the list to one detail screen and back to the same row and scroll position. Preserve the system Back gesture. Put a short, interruptible task in a sheet and keep the main action easy to reach. See [Designing for iOS](https://developer.apple.com/design/human-interface-guidelines/designing-for-ios) and [Buttons](https://developer.apple.com/design/human-interface-guidelines/buttons).

### iPadOS

Design for the current window width. A wide window can show a sidebar, list and detail. Collapse those destinations into a navigation path when the window narrows. Preserve selection, unsaved edits and the active destination when the layout changes.

Support touch even with a keyboard or pointer connected. Add keyboard commands and pointer feedback to frequently used controls. Anchor a popover to the action that opened it and adapt its presentation in a compact window. Check rotation, live window resizing and a hardware keyboard. See [Designing for iPadOS](https://developer.apple.com/design/human-interface-guidelines/designing-for-ipados) and [Split views](https://developer.apple.com/design/human-interface-guidelines/split-views).

## Android

Use Android Views with the activity's theme, system text scaling, pressed feedback and accessibility semantics. Aim for at least 48 × 48 dp for each interactive target. Use a text label or a localized content description. Exclude decorative descendants from TalkBack traversal. Keep system bars, keyboard insets and Back behavior in mind when positioning actions. See [Material Design for Android Views](https://developer.android.com/develop/ui/views/theming/look-and-feel) and [accessible Views](https://developer.android.com/guide/topics/ui/accessibility/views/apps-views).

A compact window can show one destination and bottom navigation. A larger window can use a navigation rail or drawer and show list and detail together. Keep the same selected item across a resize or configuration change. Use a menu for a few contextual commands and a bottom sheet when choices need room. Eidos uses framework Views, so check the actual app theme before relying on a particular Material component style. See [navigation patterns](https://developer.android.com/design/ui/mobile/guides/layout-and-content/layout-and-nav-patterns) and [list-detail layouts](https://developer.android.com/develop/adaptive-apps/guides/list-detail).

## Windows

Start with WinUI 3 control templates and theme resources. Use the accent button style for the primary action, a subtle style for low emphasis, and a clear label for destructive actions. Use Fluent icons, native keyboard focus, access keys and a predictable Tab order. Check contrast themes, display scaling and touch. See [Buttons](https://learn.microsoft.com/en-us/windows/apps/design/controls/buttons) and [Segoe Fluent Icons](https://learn.microsoft.com/en-us/windows/apps/design/iconography/segoe-fluent-icons-font).

Follow the [NavigationView](https://learn.microsoft.com/en-us/windows/apps/design/controls/navigationview) pattern for top-level destinations. Collapse the pane as the window narrows. Use a command bar for frequent actions and a flyout for contextual choices. Where supported by the host, reserve Mica for a long-lived window backdrop and Acrylic for transient surfaces. Use the system fallback when transparency is unavailable. See [Windows materials](https://learn.microsoft.com/en-us/windows/apps/design/signature-experiences/materials).

## Linux

Eidos uses GTK 4. Follow the active GTK theme for spacing, focus, typography and color. GNOME's HIG is the design reference for this backend. Other Linux desktops can supply different themes and icon sets. Use symbolic icons and give a missing or ambiguous icon a visible text alternative. Use GTK's suggested and destructive action classes for the corresponding roles. See [GtkButton](https://docs.gtk.org/gtk4/class.Button.html) and [GNOME buttons](https://developer.gnome.org/hig/patterns/controls/buttons.html).

Keep the header bar focused on the current view. Put less common commands in a menu. Use a view switcher for a few peer destinations, a sidebar for a longer list and a back path for a hierarchy. Let narrow windows collapse panes while preserving context. Check keyboard navigation and Orca with the target theme. See [Header bars](https://developer.gnome.org/hig/patterns/containers/header-bars.html), [Navigation](https://developer.gnome.org/hig/guidelines/navigation.html) and [Scaling and adaptiveness](https://developer.gnome.org/hig/guidelines/adaptive.html).

## Check a component in Gallery

Open **Foundations** in [Gallery](../examples/rust-gallery/). Compare **Automatic**, **Prominent**, **Plain** and **Destructive** on each target. Turn off **Enabled**, switch color schemes and try the control by keyboard and touch. **Icons** shows the glyphs each host draws. **Anchored layout** demonstrates positioning at both edges of a container.

For a larger component, include empty, loading, populated, disabled and error examples where they make sense. Try a narrow window, large text, long labels, right-to-left content and reduced motion. Verify that focus returns to the opener after dismissal and that resizing preserves selection and drafts. Confirm the accessible name, role, value and reading order using the platform's accessibility inspector.

Use a standalone build for platform-specific Rust, system services and performance checks. A [live device preview](design-systems.md#preview-live-edits-on-a-device) runs Rust on the development machine. Network latency and compilation time are separate from the device's frame presentation time.
