# Window Lab

Open an independent child and edit the shared text or counter from either window. Choose "Open child and close this window" to close the opener before the new window appears. The child keeps the shared state. The next Open window action drops closed and failed handles. Check Capabilities if the host reports that it cannot open a window.

The [content function](src/lib.rs) receives the shared text and count signals for each new window.

See [managed windows](../../docs/windows.md) for ownership, callbacks, and platform availability.

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-window-lab --target macos --out build/window-lab
python3 scripts/build.py macos build/window-lab
open build/window-lab/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
