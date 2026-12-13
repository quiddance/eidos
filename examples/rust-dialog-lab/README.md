# Dialog Lab

Edit the title and message, then show a native alert or confirmation. Choose "Cancel queued dialog" to withdraw the request before the alert appears. Its completion callback never runs. "Chain dialogs" opens a confirmation when you dismiss the alert.

Compare the two cancellation buttons in [src/lib.rs](src/lib.rs). One acts on the pending handle. The other queues and cancels a request within the same button action.

Read [dialogs](../../docs/dialogs.md) for ownership, callbacks, and platform availability.

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-dialog-lab --target macos --out build/dialog-lab
python3 scripts/build.py macos build/dialog-lab
open build/dialog-lab/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
