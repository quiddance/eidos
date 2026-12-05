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

Replace the identity and profile with values issued for the application's identifier. Native Studio's Windows trackbar and Android SeekBar use integral steps; Apple and GTK slider events retain fractional values.

Use `ui.style(|| style! {grow: 1})` inside a conditional branch, keyed row, or composition function to style its current container. This lets an embedded native view fill that container without exposing node identifiers. Style the outer conditional element with `grow: 1` as well when it should take the remaining parent space; conditional containers otherwise keep their content-based size.

## Forward scoped keyboard commands

Generated applications route keyboard commands to their host. An embedding application must preserve that routing without changing the native first responder.

On macOS, call `EidosHost.handleKeyEvent(_ event: NSEvent) -> Bool` from the owning window's `performKeyEquivalent` for Command chords and from `sendEvent` for Escape. Stop forwarding when it returns true; otherwise continue native handling. This explicit window route lets Escape reach the host without a global event monitor.

On iOS and iPadOS, the owning view controller exposes `host.shortcutKeyCommands` from `keyCommands`, forwards command eligibility to `host.canPerformShortcut(_:)` from `canPerformAction`, and forwards its command selector to `host.performShortcut(_:)`. The generated view controller shows the complete forwarding pattern. UIKit chooses commands through its responder chain; changing eligibility after native acceptance can discard an action but cannot replay its original key.

On Windows, call `eidos_windows_host_preprocess_message(EidosHost *host, const MSG *message)` before `TranslateMessage` or `IsDialogMessage` for that host's own UI-thread messages. A return value of 1 means consumed; 0 continues normal handling. No thread-wide or global keyboard hook is installed. Character shortcuts require Windows 10 version 1607 or later and a Windows 10 `supportedOS` entry in the embedding application's compatibility manifest. Without that manifest entry they remain unhandled, including on Windows 11. Generated applications include the entry.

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
