# Native extensions and host integration

Use `Ui::native::<Contract>` to mount a platform view beside Eidos controls. The contract implements `NativeExtension`: a stable name, a version, a Rust properties type, an event type, and binary encoding and decoding. Properties are reactive. Removing the element disposes its native component and its Rust subscriptions.

[Native Studio](../examples/rust-native-studio) implements a slider on all six targets. Its properties are three little-endian `f64` values (minimum, maximum, value); events contain one `f64`. Both sides validate the payload. The native factory receives an accessible label, initial properties, an event callback, and an intrinsic-size invalidation callback. It returns a view with update, measure, and dispose operations.

Register factories in each host's registry before creating its views. Registries belong to hosts, so embedded applications can use different implementations of the same contract. Native callbacks are deferred until borrowed bridge batches have been consumed. Disposal must disconnect native callbacks and release resources owned by the component.

## Package native source

Declare package-relative directories and a registration function in `Cargo.toml`:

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

Apple accepts Swift, C, C++, Objective-C and Objective-C++; Linux and Windows accept C and C++; Android accepts Java, C and C++. Header and module-map files can accompany sources. Source paths must remain inside the package; nested symlinks and duplicate source directories are rejected. Generate into a fresh output directory after changing metadata or native sources.

`native.apple` applies to macOS, iOS and iPadOS. A target-specific table adds sources and can override its registration function and entry mode. Native Studio contains complete factories and buildable manifests.

## Own the application startup

Set `entry = "external"` in a native target table when another application owns the process and event loop. The build emits:

| Target | Output |
|---|---|
| Apple | `libEidosHost.a` and `EidosHost.swiftmodule` |
| Linux | `libEidosHost.so` |
| Windows | `EidosHost.dll` and its import library |
| Android | `EidosHost-sources.zip`, including Java sources, `classes.jar`, and the ARM64 native library |

The Android output is an integration source package, not an AAR. Its consumer owns the manifest, permissions, activities, and application startup. Windows consumers own executable packaging, capabilities, and process startup. Compile the Apple module for the consumer's SDK and architecture. Keep the generated ABI header with the library.

The external owner sends `Launch` once after construction. Create the host on the UI thread, attach its native root to the application's view hierarchy, resize it when its available area changes, forward lifecycle events, and close it before destroying its surrounding application. Apple exposes `EidosHost`; Android exposes `EidosViewHost`. Desktop C interfaces are declared in the generated `host.h`. Worker delivery uses the host's native event loop. Closing one embedded host does not close another host or the surrounding process. Apple and Android `close` return an optional error after cleanup; GTK destroy returns a success status. Inspect that result to surface failures in application closing callbacks.

## Embed a section with a variable height

[Embedded](../examples/rust-embedded) exports two Rust factories in one library. Keep one `eidos::app!(app)` for the default surface. Export other factories under distinct C names.

```rust
#[no_mangle]
pub extern "C" fn details_create() -> *mut eidos::Ui {
    eidos::create_app(|| details("Details"))
}
```

Each call creates a separate root scope, update queue and lifecycle. Give each returned pointer to exactly one host. Register one `ui.on_snapshot` receiver per surface. Decode and validate the complete message before setting signals. Return `Err` to reject a snapshot. The runtime batches signal writes during the callback.

```rust
let incoming = message.clone();
ui.on_snapshot(move |bytes| {
    let text = std::str::from_utf8(bytes).map_err(|e| e.to_string())?;
    if text.contains('\0') {
        return Err("A label cannot contain NUL".into());
    }
    incoming.set(text.to_owned());
    Ok(())
});
let intents = ui.host_intents();
ui.button("Refresh", move || {
    intents.send(b"refresh");
});
```

Snapshots and intents carry up to 1 MiB each. The application defines their binary format. A host delivers intents on its UI loop after releasing the update batch. Closing the host drops queued callbacks. Use the existing channel API for results that originate on worker threads.

Measure at the width available inside the surrounding container. This selects intrinsic height until you switch back to a fixed viewport. The measurement commits child frames, so repeat it at the final width if the parent probes several widths. During intrinsic layout, `ui.viewport()` reports the proposed width and a height of zero. Give scrollable content a bounded height. A preferred-size callback reports the latest changed size on the UI loop, including changes from updated text, conditional rows and font metrics. Each host coalesces changes independently.

### Mount a Swift surface

Build the example and its separate macOS consumer from the repository root.

```sh
cargo run -p eidos-cli -- build examples/rust-embedded --target macos --out build/details
python3 scripts/build.py macos build/details
xcrun swiftc -target "$(uname -m)-apple-macosx13.0" -I build/details/build \
  scripts/EmbeddedCheck.swift build/details/build/libEidosHost.a -o build/details/check
build/details/check
```

Keep `EidosHost.swiftmodule`, `module.modulemap` and `eidos_ui.h` together on the Swift import path. Link `libEidosHost.a` once. You can declare additional Rust factories in the consumer's C header as functions returning `EidosUi *`. Wrap the returned handle with `EidosHost(application:registry:)`.

```swift
import Foundation
import EidosHost

let host = EidosHost()
host.onIntent = { data in
    if data == Data("refresh".utf8) { reload() }
}
host.onPreferredSizeChanged = { size in heightConstraint.constant = size.height }
container.addSubview(host.root)
host.lifecycle(0)
host.updateSnapshot(Data("Last updated today".utf8))
heightConstraint.constant = host.sizeThatFits(width: container.bounds.width).height
```

The parent owns the root frame. In SwiftUI, keep the host in a coordinator, return `host.root` from the representable and pass the proposed width to `sizeThatFits(width:)`. The root invalidates its intrinsic height on change. Use weak captures for callbacks that refer back to the owner. Call `close()` during dismantling. Use `resize(_:)` for a fixed viewport.

### Mount a WinUI surface

Include the generated `host.h`, link `EidosHost.lib` and put `EidosHost.dll` beside the executable. Initialize WinUI and its control resources in the application. Create the host on the XAML dispatcher thread. The first argument to `eidos_windows_host_create` can be a top-level HWND for file pickers. The returned root is a XAML `FrameworkElement`.

```cpp
auto host = eidos_windows_host_create(nullptr, nullptr, nullptr);
if (!host) throw std::runtime_error(eidos_windows_host_error());
auto root = eidos_windows_root(host);
panel.Children().Append(root);
eidos_windows_host_lifecycle(host, EIDOS_LAUNCH);
EidosUiSize preferred{};
eidos_windows_host_measure(host, 480, &preferred);
```

Use `eidos_windows_host_callbacks` to register a context, a size callback and an intent callback. Send data through `eidos_windows_host_snapshot`. Check the status of these calls and read `eidos_windows_host_error()` on failure. Width and height use DIPs. Detached controls can report a provisional size. When the root loads, the host measures again with the applied control templates. The root sets its own preferred height. Use `eidos_windows_host_resize` for fixed dimensions. Remove the root from its parent and call `eidos_windows_host_dispose` on the UI thread.

For multiple named factories in one executable, compile the generated host with `EIDOS_EXTERNAL_HOST` and define `EIDOS_HOST_STATIC` when including `host.h` in the consumer. Link the host object, any native extension objects and the Rust static library into the same binary. Pass each factory result as the second argument to `eidos_windows_host_create`. Keep the Rust runtime and its app handles in the same binary. The [WinUI consumer](../scripts/check-windows-embedded.cpp) demonstrates two independent mounts using the default factory.

### GTK and Android

GTK exposes `eidos_host_size_that_fits`, `eidos_host_set_callbacks`, `eidos_host_update_snapshot` and `eidos_host_use_fixed_viewport`. On Android, `EidosViewHost.sizeThatFits(width)` returns the height in dp. Use `setPreferredSizeHandler`, `setIntentHandler`, `updateSnapshot` and `useFixedViewport` on the main thread.

## Deliver background results

Signals and UI handles remain on the UI thread. `ui.channel(capacity, handler)` returns a thread-safe sender for owned `Send` messages. The native host wakes its UI loop and dispatches messages to the handler. `try_send` reports `Full` or `Closed`; choose an explicit policy for each. Closing the owning scope discards pending messages and closes its senders.

[Async Catalog](../examples/rust-async-catalog) creates a channel inside a keyed request scope. Replacing or removing that request cancels delivery. Its worker checks cancellation between chunks, may drop intermediate progress when the queue is full, and retries the final result. Application lifecycle handlers can cancel work when entering the background. Cancellation is cooperative; an external blocking operation still needs its own cancellation mechanism.

## Apple signing and extensions

The optional `package.metadata.eidos.apple` table accepts `entitlements`, `macos_entitlements`, `provisioning_profile`, `signing_identity`, `extensions`, and an `info_plist` dictionary. Asset paths are package-relative. `macos_entitlements` overrides the common `entitlements` file for macOS only. Use it for macOS sandbox grants that should not enter iPhone or iPad bundles. iOS and iPadOS continue to use the common file when one is supplied. Bundle identity and executable keys cannot be overridden. Prebuilt `.appex` embedding currently supports iOS and iPadOS only.

A requested device signing configuration requires both an identity and an issued profile. The build decodes the profile, checks expiry, platform, application identity and team, and checks requested provisioned grants. Keys present in the profile must permit the requested value. Unrestricted signing options such as macOS JIT are not required to appear in a profile. The OS and distribution service remain the final authority; a local signature does not grant restricted browser-engine capabilities.

Embedded extensions must already be signed for the target platform and ARM64, use a child bundle identifier, and share the parent's signing team. Their signatures and entitlements are preserved. The build verifies the parent signature and that its requested entitlements survived signing. It does not create provisioning profiles or build extension bundles.

## Minimal host and worker usage

A macOS consumer links the generated static archive and imports its Swift module:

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

A Rust worker sends owned values and never captures a signal:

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

For replaceable requests and cooperative cancellation, use the scoped pattern in Async Catalog.

Apple packaging metadata can include an application-owned entitlement file and an issued profile:

```toml
[package.metadata.eidos.apple]
entitlements = "packaging/App.entitlements"
provisioning_profile = "packaging/App.mobileprovision"
signing_identity = "Apple Development: Example Developer (TEAMID)"
info_plist = { NSCameraUsageDescription = "Capture images for this document." }
```

Replace the identity and profile with values issued for the application's identifier. Native Studio uses WinUI Slider on Windows and SeekBar on Android.

Use `ui.style(|| style! {grow: 1})` inside a conditional branch, keyed row, or composition function to style its current container. This lets an embedded native view fill that container without exposing node identifiers. Style the outer conditional element with `grow: 1` as well when it should take the remaining parent space; conditional containers otherwise keep their content-based size.

## Forward scoped keyboard commands

Generated applications route keyboard commands to their host. An embedding application must preserve that routing without changing the native first responder.

On macOS, call `EidosHost.handleKeyEvent(_ event: NSEvent) -> Bool` from the owning window's `performKeyEquivalent` for Command chords and from `sendEvent` for Escape. Stop forwarding when it returns true; otherwise continue native handling. This explicit window route lets Escape reach the host without a global event monitor.

On iOS and iPadOS, the owning view controller exposes `host.shortcutKeyCommands` from `keyCommands`, forwards command eligibility to `host.canPerformShortcut(_:)` from `canPerformAction`, and forwards its command selector to `host.performShortcut(_:)`. The generated view controller shows the complete forwarding pattern. UIKit chooses commands through its responder chain; changing eligibility after native acceptance can discard an action but cannot replay its original key.

On Windows the root receives `PreviewKeyDown` from its focused descendants. WinUI routes the event through the XAML tree automatically.

Custom native components report whether their focused editor is navigating, editing text, or composing through their keyboard-state hook:

| Platform | Hook | Values |
|---|---|---|
| Swift | `EidosNativeComponent` initializer argument `keyboardState: () -> EidosKeyboardState` | `.unknown`, `.navigation`, `.textInput`, `.composing` |
| Android | `Component.keyboardState(): EidosNativeRegistry.KeyboardState` | `UNKNOWN`, `NAVIGATION`, `TEXT_INPUT`, `COMPOSING` |
| Windows | `EidosNativeView.keyboard_state`, a `uint32_t (*)(void *)` callback | `EIDOS_KEYBOARD_UNKNOWN`, `EIDOS_KEYBOARD_NAVIGATION`, `EIDOS_KEYBOARD_TEXT_INPUT`, `EIDOS_KEYBOARD_COMPOSING` |
| GTK | `EidosNativeComponent.keyboard_state`, a `uint32_t (*)(void *)` callback | The same `EIDOS_KEYBOARD_*` constants |

The host queries this hook on the UI thread. Report the editor's actual current state; the default is unknown, which blocks shortcuts. These callbacks report state, not focus actions, and do not replace native input handling. See [keyboard shortcuts](shortcuts.md) for scope and editing-policy rules.

## Presentation and window ownership

A native host reports anchored-menu, menu-bar, and independent-window capabilities after attachment through `eidos_ui_host_capabilities`. Default embedded hosts support anchored menus but do not own a menu bar or application windows. An owner must supply the native application coordination before advertising those capabilities.

Window commands contain opaque tokens, not Rust pointers. After copying and releasing the borrowed batch, claim a token once through `eidos_window_claim`, construct a normal host with that returned `Ui`, and register its waker before draining updates. Report native attachment/failure through `eidos_window_event`. Close and destroy each claimed host through the usual lifecycle. `eidos_windows_shutdown` retires unclaimed creations at application termination; it is not an individual-window close operation.

Android hosts retained across configuration changes must replace their current activity owner and detach the old native root. Custom components should use the supplied mutable context rather than cache an unwrapped activity. Rust closures and opaque tokens do not survive process death; a missing restored token starts fresh application state.
