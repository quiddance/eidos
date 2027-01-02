# Native extensions and host integration

If you already have an app, [build a host library](#own-the-application-startup) and mount its root in [Swift](#mount-a-swift-surface), [WinUI](#mount-a-winui-surface), [GTK or Android](#gtk-and-android). For a standalone app, follow [platform setup](platforms.md).

To put a platform control inside a Rust view, [register a native extension](#add-a-native-control). If you're writing a host, see the [C bridge](bridge.md) for batch lifetimes and event formats.

## Own the application startup

Set `entry = "external"` in a native target table when another application owns the process and event loop. The output depends on the target.

| Target | Output |
|---|---|
| Apple | `libEidosHost.a` and `EidosHost.swiftmodule` |
| Linux | `libEidosHost.so` |
| Windows | `EidosHost.dll` and its import library |
| Android | `EidosHost-sources.zip`, including Java sources, `classes.jar`, and the ARM64 native library |

The Android source package leaves the consumer in charge of the manifest, permissions, activities, and application startup. Windows consumers own executable packaging, capabilities, and process startup. Compile the Apple module for the consumer's SDK and architecture. Keep the generated ABI header with the library.

For example, the [Embedded manifest](../examples/rust-embedded/Cargo.toml) selects library builds for Apple platforms and Windows.

```toml
[package.metadata.eidos.native.apple]
entry = "external"

[package.metadata.eidos.native.windows]
entry = "external"
```

Run the [platform build commands](platforms.md) with your package in place of Tasks. Look for the library in the generated directory's `build` subdirectory.

1. Create one host per surface on the UI thread. Retain it for as long as the parent needs its root.
2. Send `Launch` (0) once and attach the root to your view hierarchy. Forward foreground, background, activation and deactivation changes using the [lifecycle constants](../include/eidos_ui.h).
3. Resize the host when the available space changes. Choose a fixed viewport for a window or measure the height at the parent's available width for a section. The host schedules worker results on your native event loop.
4. Close each host on the UI thread before destroying its owner. Closing one host leaves the others running. Apple and Android return an optional error from `close` after cleanup. GTK returns a success status from `eidos_host_destroy`. Check these results for failures in closing callbacks.

## Embed a section with a variable height

[Embedded](../examples/rust-embedded) exports two Rust factories in one library. Keep one `eidos::app!(app)` for the default surface. Export other factories under distinct C names. This example uses Rust 2021. In Rust 2024, write `#[unsafe(no_mangle)]`.

```rust
#[no_mangle]
pub extern "C" fn details_create() -> *mut eidos::Ui {
    eidos::create_app(|| details("Details"))
}
```

Check for a null result before passing a custom handle to a host. Each successful call creates a separate root scope, update queue and lifecycle. Give each returned pointer to exactly one host.

### Exchange snapshots and intents

Register one `ui.on_snapshot` receiver per surface. Decode and validate the complete message before setting signals. Return `Err` to reject a snapshot. The runtime batches signal writes during the callback.

```rust
let message = eidos::signal(String::new());
let incoming = message.clone();
ui.on_snapshot(move |bytes| {
    let text = std::str::from_utf8(bytes).map_err(|e| e.to_string())?;
    if text.contains('\0') {
        return Err("A label cannot contain NUL".into());
    }
    incoming.set(text.to_owned());
    Ok(())
});
ui.text(move || message.get());
let intents = ui.host_intents();
ui.button("Refresh", move || {
    intents.send(b"refresh");
});
```

Snapshots and intents carry up to 1 MiB each. The application defines their binary format. A host delivers intents on its UI loop after releasing the update batch. Closing the host drops queued callbacks. Use a [channel](#deliver-background-results) for results that originate on worker threads.

### Choose the measurement width

Measure at the width available inside the surrounding container. This selects intrinsic height until you switch back to a fixed viewport.

The measurement commits child frames, so repeat it at the final width if the parent probes several widths. During intrinsic layout, `ui.viewport()` reports the proposed width and a height of zero. Give scrollable content a bounded height.

A preferred-size callback reports the latest changed size on the UI loop, including changes from updated text, conditional rows and font metrics. Each host coalesces changes independently.

### Check whether a row fits

A row of fixed-width controls can extend past the proposed width. After layout, read the extra space required at the left and right edges. The host reports logical units and includes the space needed to preserve container padding.

```swift
let size = host.sizeThatFits(width: proposedWidth)
let overflow = host.horizontalOverflow
let expandedWidth = size.width + overflow.left + overflow.right
```

If the parent can expand, measure again at the chosen width before setting the root frame. A responsive view may change its layout at that width. The result describes the current layout and cannot predict a minimum width across breakpoints.

You can also read `horizontalOverflow` after `resize(_:)`. Reading it does not resize the surface, measure native controls or deliver pending snapshots. Read it after applying a content change even when the preferred height stays the same. Hidden rows, floating overlays and the contents of scrolling views do not enlarge the result. The measurement uses layout boxes and excludes ink, shadows and native drawing outside those boxes.

On WinUI, call `eidos_windows_host_horizontal_overflow(host, &overflow)` with an `EidosHorizontalOverflow`. GTK returns the same structure from `eidos_host_horizontal_overflow(host)`. Android exposes `host.horizontalOverflow()` with `left` and `right` in dp.

### Mount a Swift surface

The Apple host is written in Swift. It keeps an AppKit view on macOS or a UIKit view on iOS and iPadOS for each mounted control. Rust signals determine which properties change. Taffy uses the host's measurements to place each view. For example, changing a label can resize its row while a text field in that row keeps its selection.

When embedding Eidos in SwiftUI, give SwiftUI ownership of the space around the surface and let Eidos lay out its contents. Use [AppKit integration](https://developer.apple.com/documentation/swiftui/appkit-integration) or [UIKit integration](https://developer.apple.com/documentation/swiftui/uikit-integration) to wrap the root view.

Build the example and run the [macOS consumer](../scripts/EmbeddedCheck.swift) from the repository root. It checks that updating one surface changes its height without resizing the other.

```sh
cargo run -p eidos-cli -- build examples/rust-embedded --target macos --out build/details
python3 scripts/build.py macos build/details
xcrun swiftc -target "$(uname -m)-apple-macosx13.0" -I build/details/build \
  scripts/EmbeddedCheck.swift build/details/build/libEidosHost.a -o build/details/check
build/details/check
```

Keep `EidosHost.swiftmodule`, `module.modulemap` and `eidos_ui.h` together on the Swift import path. Link `libEidosHost.a` once. You can declare additional Rust factories in the consumer's C header as functions returning `EidosUi *`. Wrap the returned handle with `EidosHost(application:registry:)`. By default the host destroys the handle on close.

In your controller, retain the host and supply the parent view, its height constraint and a reload handler.

```swift
import AppKit
import EidosHost

let host = EidosHost()
host.onIntent = { data in
    if data == Data("refresh".utf8) { reload() }
}
host.onPreferredSizeChanged = { size in heightConstraint.constant = size.height }
container.addSubview(host.root)
host.lifecycle(0)
if !host.updateSnapshot(Data("Last updated today".utf8)) {
    print("The surface rejected the snapshot")
}
heightConstraint.constant = host.sizeThatFits(width: container.bounds.width).height
```

The parent owns the root frame. In SwiftUI, keep the host in a coordinator, return `host.root` from the representable and pass the proposed width to `sizeThatFits(width:)`. The root invalidates its intrinsic height on change. Use weak captures for callbacks that refer back to the owner. Call `close()` during dismantling. Use `resize(_:)` for a fixed viewport.

### Compose a macOS field beside the embedded root

For a flat SwiftUI panel with a shared shadow, you can draw one plain input and decorative template images in their own SwiftUI layers. Rust still lays out the whole panel. The input keeps its original AppKit cell, delegate and binding. Labels and buttons stay in the root. Use `label.macos_swiftui_text()` when creating a standalone count that needs SwiftUI text rendering.

Use the regular macOS host build. If you list files explicitly, include `ProjectedInput.swift`, `TemplateLayers.swift` and `TemplateOverlay.swift`. See [PanelLayers](../scripts/CompositionConsumer.swift) for a Swift consumer.

1. Give the plain `ui.input` and leading template unique automation IDs. Apply the initial snapshot, measure the surface and size the root before attaching it to a window. Use a nonzero initial field width. For AppKit control ink, omit an explicit field foreground. Use `macos_inherit_selection_foreground: true` to preserve that ink in selected text.
2. On the main thread, create `EidosProjectedInput(host:automationID:usesControlTextColor:)` once. If it returns nil, keep the ordinary embedded tree. Prepare it in the same turn as any initial Rust focus request. The host waits until both siblings share the active key window. It never activates the window or retries a refused request. A replacement request, dismissal, detach or conflicting editor can cancel the wait.
3. Retain the field and one `EidosTemplateLayers(host:tintOpacityFor:)` with the host. The optional ID applies that image’s opacity to its native tint. Keep the root transparent over the field. In a common-sized ZStack, place `EidosTemplateOverlay(layers:partition:)` with `.only(leadingID)` first, the field at z-index 1, the embedded root at 2 and the complementary `.excluding(leadingID)` overlay at 3. Apply the shared background and shadow outside the stack.
4. Keep the same field, window and SwiftUI identities through updates. After externally resizing the root, call `field.refresh()` and `images.refresh()` outside SwiftUI updates. Placement settles on the main queue. Check `field.isAligned` after layout. A retained field may shrink to zero width. Close the host when retiring the stack.

Use this arrangement for a fully visible panel with opaque, untransformed ancestors outside scroll views. Secure inputs, search fields, overlapping controls, independent windows and reparenting during editing are outside this contract. The field is a sibling of the root, so start accessibility and hit-testing checks at the shared window. Decorative mirrors ignore input and accessibility. Native buttons remain responsible for their actions and spoken labels.

### Mount a WinUI surface

Include the generated [`host.h`](../backends/windows/host.h), link `EidosHost.lib` and put `EidosHost.dll` beside the executable. Initialize WinUI and its control resources in the application. Create the host on the XAML dispatcher thread. The first argument to `eidos_windows_host_create` can be a top-level HWND for file pickers. The returned root is a XAML `FrameworkElement`. The app owns the dispatcher and parent panel. Include Common Controls v6 in the executable manifest as in the [cross-linker settings](../scripts/winui.py).

```cpp
#include "host.h"
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <memory>
#include <stdexcept>

using Host = std::unique_ptr<EidosWindowsHost, decltype(&eidos_windows_host_dispose)>;

Host mount(winrt::Microsoft::UI::Xaml::Controls::Panel const& panel, float width) {
    Host host{eidos_windows_host_create(nullptr, nullptr, nullptr),
              &eidos_windows_host_dispose};
    if (!host || !eidos_windows_host_lifecycle(host.get(), EIDOS_LAUNCH))
        throw std::runtime_error(eidos_windows_host_error());
    auto root = eidos_windows_root(host.get());
    if (!root) throw std::runtime_error(eidos_windows_host_error());
    EidosUiSize preferred{};
    if (!eidos_windows_host_measure(host.get(), width, &preferred))
        throw std::runtime_error(eidos_windows_host_error());
    panel.Children().Append(root);
    return host;
}
```

Keep the returned `Host` alive in the panel owner. Use `eidos_windows_host_callbacks` to register a context, a size callback and an intent callback. Send data through `eidos_windows_host_snapshot`. Check the status of these calls and read `eidos_windows_host_error()` on failure.

Width and height use DIPs. Detached controls can report a provisional size. When the root loads, the host measures again with the applied control templates. The root sets its own preferred height. Use `eidos_windows_host_resize` for fixed dimensions. Remove the root from its parent before resetting the smart pointer on the UI thread. Its deleter calls `eidos_windows_host_dispose`.

For multiple named factories in one executable, compile the generated host with `EIDOS_EXTERNAL_HOST` and define `EIDOS_HOST_STATIC` when including `host.h` in the consumer. Link the host object, any native extension objects and the Rust static library into the same binary. Pass each factory result as the second argument to `eidos_windows_host_create`. The call consumes the handle even on failure. A null argument selects the default factory, so check custom factory results first. The [WinUI consumer](../scripts/check-windows-embedded.cpp) demonstrates two independent mounts using the default factory.

### GTK and Android

On GTK, call `eidos_host_create_application` for the linked factory or `eidos_host_create` for a custom app. The host takes ownership of the app and registry. Add `eidos_host_root(host)` to the parent widget. See the [GTK header](../backends/linux/host.h) for the callback signatures.

On Android, construct [`EidosViewHost`](../backends/android/EidosViewHost.java) with a context and registry. Add `host.root()` to the parent's view group. Call these methods on the main thread.

| Task | GTK | Android |
|---|---|---|
| Forward launch | `eidos_host_lifecycle(host, EIDOS_LAUNCH)` | `host.lifecycle(0)` |
| Observe changes | `eidos_host_set_callbacks(host, intent, preferred, context)` | `setIntentHandler` and `setPreferredSizeHandler` |
| Send data | `eidos_host_update_snapshot` | `updateSnapshot` |
| Measure | `eidos_host_size_that_fits(host, width)` returns a size | `sizeThatFits(width)` returns height in dp |
| Return to fixed sizing | `eidos_host_use_fixed_viewport` | `useFixedViewport` |
| Close | `eidos_host_destroy` | `close` |

## Deliver background results

Signals and UI handles remain on the UI thread. `ui.channel(capacity, handler)` returns a thread-safe sender for owned `Send` messages. The native host wakes its UI loop and dispatches messages to the handler. `try_send` reports `Full` or `Closed`. Choose an explicit policy for each. Closing the owning scope discards pending messages and closes its senders.

[Async Catalog](../examples/rust-async-catalog) creates a channel inside a keyed request scope. Replacing or removing that request cancels delivery. Its worker checks cancellation between chunks, may drop intermediate progress when the queue is full, and retries the final result. Application lifecycle handlers can cancel work when entering the background. Cancellation is cooperative. An external blocking operation still needs its own cancellation mechanism.

## Minimal host and worker usage

### Mount a fixed macOS viewport

Link the generated static archive and import its Swift module in your macOS app.

```swift
import AppKit
import EidosHost

let host = EidosHost()
window.contentView = host.root
host.lifecycle(0) // Launch
host.resize(window.contentView!.bounds.size)
host.drain()
// Before destroying the surrounding application:
host.close()
```

The window and AppKit event loop belong to the consumer. A custom registry can be passed to `EidosHost(application:registry:)`. The [GTK host header](../backends/linux/host.h) declares the corresponding public C interface.

### Send a worker result

Send owned values from a Rust worker. Keep the signal in the UI handler.

```rust
use eidos::{signal, Lifecycle, Ui};

let mut ui = Ui::new("Worker", "dev.example.worker", 400., 300.);
let status = signal(String::from("Waiting"));
let result = status.clone();
let sender = ui.channel(1, move |message: String| result.set(message));
std::thread::spawn(move || {
    // One terminal message fits this otherwise empty queue.
    let _ = sender.try_send(String::from("Finished"));
});
let observed = status.clone();
ui.on_lifecycle(move |event| {
    if event == Lifecycle::Background {
        observed.set(String::from("Background"));
    }
});
ui.text(move || status.get());
```

## Add a native control

Use `Ui::native::<Contract>` to mount a platform view beside Eidos controls. Implement `NativeExtension` with a stable name, a version, a Rust properties type, an event type, and binary encoding and decoding. Properties are reactive. Removing the element disposes its native component and its Rust subscriptions.

[Native Studio](../examples/rust-native-studio) implements a slider on all six targets. Its properties are three little-endian `f64` values (minimum, maximum, value). Events contain one `f64`. Both sides validate the payload. The native factory receives an accessible label, initial properties, an event callback, and an intrinsic-size invalidation callback. It returns a view with update, measure, and dispose operations.

Register factories in each host's registry before creating its views. Registries belong to hosts, so embedded applications can use different implementations of the same contract. The host defers native callbacks until it finishes applying the current [update batch](bridge.md#update-batches). Disposal must disconnect native callbacks and release resources owned by the component.

Use `ui.style(|| style! {grow: 1})` inside a conditional branch, keyed row, or composition function to style its current container. This lets an embedded native view fill that container without exposing node identifiers. Style the outer conditional element with `grow: 1` as well when it should take the remaining parent space. Conditional containers otherwise keep their content-based size.

### Cancel a pending focus request

A native view can stay mounted while its contents change. If the view starts showing a different document, cancel any queued focus request for the previous document in the same update.

```rust
fn replace(slot: &eidos::Element, key: &eidos::Signal<u64>, next: u64, focus: bool) {
    if key.get() != next {
        slot.cancel_pending_focus();
        key.set(next);
    }
    if focus {
        slot.request_focus();
    }
}
```

Cancellation also clears a pending select-all request for this element. It leaves current focus, marked text and requests for other elements alone. If your native focus callback schedules more work, check the document generation again when that work runs. Eidos can only cancel requests it still holds.

Build the Rust crate and native host from the same revision so both understand the cancellation command.

## Package native source

Declare package-relative directories and a registration function in `Cargo.toml`.

```toml
[package.metadata.eidos.native.apple]
sources = ["native/apple"]
init = "registerRangeControl"

[package.metadata.eidos.native.linux]
sources = ["native/linux"]
init = "register_range_control"

[package.metadata.eidos.native.windows]
sources = ["native/windows"]
init = "register_range_control"

[package.metadata.eidos.native.android]
sources = ["native/android"]
init = "dev.eidos.RangeControl.register"
```

Apple accepts Swift, C, C++, Objective-C and Objective-C++. Linux and Windows accept C and C++. Android accepts Java, C and C++. Header and module-map files can accompany sources. Source paths must remain inside the package. Nested symlinks and duplicate source directories are rejected. Generate into a fresh output directory after changing metadata or native sources.

`native.apple` applies to macOS, iOS and iPadOS. A target-specific table adds sources and can override its registration function and entry mode. See [Native Studio](../examples/rust-native-studio/Cargo.toml) for the registration functions used by each target.

## Forward scoped keyboard commands

Generated applications route keyboard commands to their host. An embedding application must preserve that routing without changing the native first responder.

On macOS, call `EidosHost.handleKeyEvent(_ event: NSEvent) -> Bool` from the owning window's `performKeyEquivalent` for Command chords and from `sendEvent` for Escape. Stop forwarding when it returns true. Otherwise continue native handling. This explicit window route lets Escape reach the host without a global event monitor.

On iOS and iPadOS, the owning view controller exposes `host.shortcutKeyCommands` from `keyCommands`, forwards command eligibility to `host.canPerformShortcut(_:)` from `canPerformAction`, and forwards its command selector to `host.performShortcut(_:)`. The generated view controller shows the complete forwarding pattern. UIKit chooses commands through its responder chain. Changing eligibility after native acceptance can discard an action but cannot replay its original key.

On Windows the root receives `PreviewKeyDown` from its focused descendants. WinUI routes the event through the XAML tree automatically.

Implement the keyboard state hook to report what the focused editor is doing.

| Platform | Hook | Values |
|---|---|---|
| Swift | `EidosNativeComponent` initializer argument `keyboardState: () -> EidosKeyboardState` | `.unknown`, `.navigation`, `.textInput`, `.composing` |
| Android | `Component.keyboardState(): EidosNativeRegistry.KeyboardState` | `UNKNOWN`, `NAVIGATION`, `TEXT_INPUT`, `COMPOSING` |
| Windows | `EidosNativeView.keyboard_state`, a `uint32_t (*)(void *)` callback | `EIDOS_KEYBOARD_UNKNOWN`, `EIDOS_KEYBOARD_NAVIGATION`, `EIDOS_KEYBOARD_TEXT_INPUT`, `EIDOS_KEYBOARD_COMPOSING` |
| GTK | `EidosNativeComponent.keyboard_state`, a `uint32_t (*)(void *)` callback | The same `EIDOS_KEYBOARD_*` constants |

The host queries this hook on the UI thread. Report the editor's actual current state. The default is unknown, which blocks shortcuts. Leave focus and input handling to the native editor. See [keyboard shortcuts](shortcuts.md) for scope and editing-policy rules.

## Block pointer input behind a panel

Place a scrim between the page and panel in the same stack. Keep the panel sized to its visible bounds and give it a background so WinUI hit tests the gaps between controls. Bind visibility on both siblings to keep the editor mounted.

```rust
let open = signal(true);
let query = signal(String::new());
ui.stack(style! { grow: 1 }, |ui| {
    ui.text(|| "Page".into());
    let dismiss = open.clone();
    let shield = ui.scrim(move || dismiss.set(false));
    let shown = open.clone();
    shield.visible(move || shown.get());

    let panel = ui.column(style! {
        align_self: Align::Start, padding: 12, background: 0xffffffffu32
    }, |ui| {
        ui.input("Search", query.clone());
        let close_panel = open.clone();
        ui.button("Close", move || close_panel.set(false));
    });
    panel.visible(move || open.get());
});
```

The scrim starts transparent. Set its background to dim the page. WinUI consumes the press and asks for dismissal when the same captured pointer is released. Cancellation, lost capture or hiding the scrim ends the gesture without dismissal. AppKit waits for a primary click that ends on the scrim and cancels on drag. The scrim takes no keyboard focus and adds no accessible action. Keep an accessible close button in the panel and handle focus restoration in the owner.

This shield covers siblings in the same native view tree. The host still controls separate windows and child HWNDs. It also owns keyboard routing, animation and any modal restrictions on the rest of the accessibility tree.

## Presentation and window ownership

A native host reports anchored-menu, menu-bar, and independent-window capabilities after attachment through `eidos_ui_host_capabilities`. Default embedded hosts support anchored menus but do not own a menu bar or application windows. An owner must supply the native application coordination before advertising those capabilities.

Each window command carries an opaque token. After copying and releasing the borrowed batch, claim a token once through `eidos_window_claim`, construct a normal host with that returned `Ui`, and register its waker before draining updates. Report native attachment or failure through `eidos_window_event`. Close and destroy each claimed host through the usual lifecycle. `eidos_windows_shutdown` retires unclaimed creations at application termination. Use the host lifecycle to close an individual window.

Android hosts retained across configuration changes must replace their current activity owner and detach the old native root. Use the supplied mutable context in custom components. Caching an unwrapped activity keeps the old owner alive. Rust closures and opaque tokens do not survive process death. A missing restored token starts fresh application state.

## Apple signing and extensions

The optional `package.metadata.eidos.apple` table accepts `entitlements`, `macos_entitlements`, `provisioning_profile`, `signing_identity`, `extensions`, and an `info_plist` dictionary. Asset paths are package-relative. `macos_entitlements` overrides the common `entitlements` file for macOS only. Use it for macOS sandbox grants that should not enter iPhone or iPad bundles. iOS and iPadOS continue to use the common file when one is supplied. Bundle identity and executable keys cannot be overridden. Prebuilt `.appex` embedding currently supports iOS and iPadOS only.

Signing a device build requires both an identity and an issued profile. The build decodes the profile, checks expiry, platform, application identity and team, and checks requested provisioned grants. Keys present in the profile must permit the requested value. Unrestricted signing options such as macOS JIT are not required to appear in a profile. The OS and distribution service remain the final authority. A local signature does not grant restricted browser-engine capabilities.

Embedded extensions must already be signed for the target platform and ARM64, use a child bundle identifier, and share the parent's signing team. Their signatures and entitlements are preserved. The build verifies the parent signature and that its requested entitlements survived signing. It does not create provisioning profiles or build extension bundles.

Specify the entitlement file and issued profile in your package metadata.

```toml
[package.metadata.eidos.apple]
entitlements = "packaging/App.entitlements"
provisioning_profile = "packaging/App.mobileprovision"
signing_identity = "Apple Development: Example Developer (TEAMID)"
info_plist = { NSCameraUsageDescription = "Capture images for this document." }
```

Replace the identity and profile with values issued for the application's identifier.
