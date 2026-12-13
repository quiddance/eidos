# Focus Lab

Focus Lab requests and observes focus for native text inputs, a button, slider and choice picker. Each target has a focus status and a request button. Disable the Name field and try its request again, or remove and remount the conditional field. Type into the inputs and use the platform's normal keyboard navigation.

Requests need an attached, active host window and may be declined by the native control. On UIKit, input focus and hardware-navigation focus can belong to different controls. Focus status does not describe screen-reader focus or application activation.

The [focus_controls helper](src/lib.rs) takes an `&Element` and builds the request button and status for that target.

See [Native focus](../../docs/focus.md) for API behavior and observer lifetimes.

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-focus-lab --target macos --out build/focus-lab
python3 scripts/build.py macos build/focus-lab
open build/focus-lab/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
