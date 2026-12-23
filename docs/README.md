# Eidos developer guides

[Build a counter](getting-started.md) to start a standalone app. If you already have a window or screen, [mount a Rust view](native-integration.md) in [Swift](native-integration.md#mount-a-swift-surface), [WinUI](native-integration.md#mount-a-winui-surface), [GTK or Android](native-integration.md#gtk-and-android).

## Build and run

- Install the tools for [macOS](platforms.md#macos), [iOS and iPadOS](platforms.md#iphone-and-ipad), [Windows](platforms.md#windows), [Linux](platforms.md#linux) or [Android](platforms.md#android).
- Set the [Cargo package options](../crates/eidos-compiler/README.md), choose an [application identifier](platforms.md#application-identity) and configure [Apple signing](native-integration.md#apple-signing-and-extensions).
- [Draw on a native GPU surface](native-canvas.md) and connect a color editor.
- Browse [example apps by feature](../examples/README.md). Each guide links to the Rust source.

## Build a view

The host calls your app factory once per instance. It creates controls and binds their properties to Rust values. A signal write reruns the closures that read it. For example, editing a filter can change the set of visible tasks while each remaining row keeps its native controls.

| Task | Guide | Working example |
| --- | --- | --- |
| Choose native controls, materials and adaptive layouts | [Platform design](platform-design.md) and [buttons and icons](controls.md#buttons-and-icons) | [Gallery foundations](../crates/eidos-catalog/src/foundations.rs) |
| Share a theme, import Figma variables and preview component states | [Design tokens and Eidos Gallery](design-systems.md) | [Gallery](../examples/rust-gallery/) |
| Label and validate an editor, search or enter a number | [Fields](controls.md#fields-and-validation), [search](controls.md#search-fields) and [numbers](controls.md#number-fields) | [Everyday controls](../crates/eidos-catalog/src/everyday.rs) |
| Validate forms, group actions and handle loading or errors | [Forms, actions and feedback](forms-actions-feedback.md) | [Built-in catalog](../crates/eidos-catalog/src/) |
| Search options, choose multiple items, browse a tree, sort a table or run a command | [Advanced controls](advanced-controls.md) | [Gallery advanced controls](../crates/eidos-catalog/src/advanced.rs) |
| Edit a grid, choose dates, browse a collection or show events | [Specialized controls](specialized-controls.md) | [Gallery specialized controls](../crates/eidos-catalog/src/specialized.rs) |
| Build a sidebar, toolbar, tabs or a responsive navigation flow | [Navigation and application structure](navigation.md) | [Gallery navigation examples](../crates/eidos-catalog/src/navigation.rs) |
| Present options and compact actions | [Segments](controls.md#segmented-controls), [icon buttons and tooltips](controls.md#icon-buttons-and-tooltips) and [badges](controls.md#badges) | [Everyday controls](../crates/eidos-catalog/src/everyday.rs) |
| Bind an input to a label | [Basic controls and builders](../crates/eidos/README.md#native-primitives) | [Profile form](../examples/rust-form/) |
| Add a switch or handle Return in a masked field | [Switches](controls.md#switches) and [secure fields](controls.md#secure-fields-and-keyboard-submission) | [Controls Lab](../examples/rust-controls-lab/) |
| Derive totals or change several fields together | [Signals, memos and effects](../crates/eidos-state/README.md) | [State Lab](../examples/rust-state-lab/) |
| Show or remove a section, sort a list | [Conditional sections and keys](../crates/eidos/README.md#conditional-sections-and-keyed-collections) | [Tasks](../examples/rust-task-manager/) |
| Scroll through a large dataset | [Variable-height lists](../crates/eidos/README.md#variable-height-virtual-lists) | [Virtual Records](../examples/rust-virtual-records/) |
| Arrange controls at different widths | [Rows, grids and overlays](layout.md) | [Layout Lab](../examples/rust-layout-lab/) |
| Style a control or react to system preferences | [Styles](../crates/eidos/README.md#shared-styles) and [environment](environment.md) | [Appearance](../examples/rust-appearance/) |
| Pick a value or report progress | [Sliders, choices and progress](controls.md) | [Controls Lab](../examples/rust-controls-lab/) |
| Edit rich text, pick dates or resize panes | [Editors, pickers and splits](editing.md) | [Editor Lab](../examples/rust-editor-lab/) |
| Decode and fit an image | [Images](images.md) | [Image Gallery](../examples/rust-image-gallery/) |
| Draw a chart and handle pointer input | [Drawing](../crates/eidos/README.md#retained-drawing) and [gestures](interactions.md) | [Drawing Studio](../examples/rust-drawing-studio/) |

## Connect the view to the system

| Task | Guide | Working example |
| --- | --- | --- |
| Focus an input or handle a key combination | [Focus](focus.md) and [shortcuts](shortcuts.md) | [Keyboard Lab](../examples/rust-keyboard-lab/) |
| Show a popover, dropdown, context menu, custom dialog, sheet or toast | [Overlays and popup menus](overlays.md) | [Gallery overlays](../crates/eidos-catalog/src/overlays.rs) |
| Ask for confirmation or offer actions | [Dialogs](dialogs.md) and [menus](menus.md) | [Dialog Lab](../examples/rust-dialog-lab/) |
| Share state across windows | [Window ownership](windows.md) | [Window Lab](../examples/rust-window-lab/) |
| Copy text, open a URL or save preferences | [System services](system-services.md) | [System Services](../examples/rust-system-services/) |
| Import or export data | [File pickers](system-services.md#selected-files) and [drag and drop](interactions.md#copying-text-and-files) | [File Workbench](../examples/rust-file-workbench/) |
| Receive results from a worker | [Channels and cancellation](native-integration.md#deliver-background-results) | [Async Catalog](../examples/rust-async-catalog/) |

## Rust API reference

Run this command from the checkout to generate searchable documentation for the version you're building.

```sh
cargo doc -p eidos -p eidos-state -p eidos-compiler --no-deps --open
```

Start with `eidos::Ui` for builder methods. Most builders return an `eidos::Element` handle. Use `eidos::Signal` to share a value between controls. The [UI guide](../crates/eidos/README.md) shows how those types work together. To check what your app built, use [`Ui::inspect()`](bridge.md#inspection). To measure a change in a native window, choose a [benchmark](../benchmarks/README.md).

## Extend a native host

Use a [native extension](native-integration.md#add-a-native-control) to add a platform view to Eidos. [Native Studio](../examples/rust-native-studio/) implements one slider contract on all targets. For the opposite direction, [Embedded](../examples/rust-embedded/) puts independent Rust views in an existing application.

If you're implementing a host, start with the [bridge ownership rules](bridge.md#ownership-and-failures) and the [C header](../include/eidos_ui.h). The following references specify the data formats and event order for individual features.

- [Sliders, choices and progress](native-controls-contract.md)
- [Editing, pickers and split dividers](native-editing-contract.md)
- [Image resources](native-images-contract.md)
- [Pointer input, gestures and transfers](native-interactions-contract.md)
- [Dialogs, menus and windows](native-presentations-contract.md)
