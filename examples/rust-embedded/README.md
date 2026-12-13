# Embed two surfaces in one app

The [Rust library](src/lib.rs) exports two factories. The default factory builds Overview. `details_create()` calls `eidos::create_app` to build Details. Both use the same `details` function, but each call creates its own message signal and intent sender.

The [manifest](Cargo.toml) selects an external host for Apple and Windows. Your application owns the event loop and mounts each native root in its view hierarchy. For the link settings and lifecycle calls, see [Native integration](../../docs/native-integration.md).

## Build the macOS consumer

Run these commands from the repository root with the [Apple tools](../../docs/platforms.md#macos) installed.

```sh
cargo run -p eidos-cli -- build examples/rust-embedded --target macos --out build/details
python3 scripts/build.py macos build/details
xcrun swiftc -target "$(uname -m)-apple-macosx13.0" -I build/details/build \
  scripts/EmbeddedCheck.swift build/details/build/libEidosHost.a -o build/details/check
build/details/check
```

The [Swift consumer](../../scripts/EmbeddedCheck.swift) creates one `EidosHost` per surface and checks the following behavior.

* Send a UTF-8 message with `updateSnapshot(_:)`. An empty message removes the label. Invalid UTF-8 or a NUL byte causes the update to fail.
* Call `sizeThatFits(width:)` with a long message at widths of 480 and 180 points. The narrower label wraps onto more lines. `onPreferredSizeChanged` reports the last size after pending changes settle. Call `resize(_:)` to return to a fixed viewport.
* Press Refresh. Only the owning host receives the bytes of `refresh` in `onIntent`.
* Close one host with work pending. Its pending callbacks stop and the other host still accepts messages.

## Use WinUI

The [WinUI consumer](../../scripts/check-windows-embedded.cpp) mounts two instances of the default factory. Follow the [Windows setup](../../docs/platforms.md#windows) to build it. To call `details_create()` from C++, link the Rust static library and host object together as described in [Native integration](../../docs/native-integration.md).
