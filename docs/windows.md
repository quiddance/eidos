# Independent windows

`ui.windows()` creates a handle for opening native windows from the current host. The child builder receives its own `Ui`. You can share signals with the original window.

```rust
use eidos::{signal, WindowOptions};
let status = signal(String::new());
let display = status.clone();
ui.text(move || display.get());
let windows = ui.windows();
let shared_count = signal(0);
ui.button("Open counter", move || {
    let count = shared_count.clone();
    let result = windows.open(
        WindowOptions::new("Counter", 480.0, 360.0),
        move |ui| {
            let read = count.clone();
            ui.text(move || format!("Count: {}", read.get()));
            ui.button("Increment", move || count.update(|value| *value += 1));
        },
    );
    if let Err(error) = result {
        status.set(error.to_string());
    }
});
```

## Track a window

On success, `open` returns a `Window` handle. Its `state()` method creates a memo with `Opening`, `Open`, `Closed`, or `Failed(WindowError)`. Create the memo once, outside the reactive reader.

```rust
let state = window.state();
ui.text(move || format!("Window: {:?}", state.get()));
```

Dropping the handle leaves the native window open. `request_activate()` requests native activation. `close()` requests closure. Native completion determines the final state. Closing the originating window does not close a child whose creation was already dispatched. An undispatched creation fails as unavailable when its originating host closes.

## Share state across windows

Each child owns a detached reactive root, native host, and service lifetime. Ordinary `Signal` clones can be shared across windows. Changes from one host wake other hosts with pending native updates. A `Memo` or effect still belongs to the scope in which it was created. Create derived values inside the child builder so they survive when the parent window closes.

## Check window support

Read `ui.capabilities()` after attachment and check `multiple_windows` before enabling window commands. On Windows, standalone hosts can open additional WinUI windows. Embedded XAML surfaces have no window coordinator.

`Windows::activate_current()` and `close_current()` operate on the handle's originating window and return a `Result`. They require known `multiple_windows` capability. Embedded hosts without an application window coordinator return `Unsupported` and leave the embedding application's window open. The capability is initially unknown.

The host supports up to 32 pending or live child windows. Each has its own lifecycle and native focus. Preferred width and height are finite positive logical dimensions up to 32,768 per axis. Titles contain at most 256 UTF-8 bytes without control characters or line/paragraph separators. Mobile systems decide actual placement and size. Application shutdown cancels pending creations and closes native hosts through their normal teardown paths.

### Mobile window lifetime

On iOS and iPadOS, independent windows require scene support reported by the system. Devices or configurations without it return `Unsupported`. On Android, a separate activity/task can be created, but simultaneous visibility and adjacent placement remain system decisions. Transient Android activity or UIKit scene reattachment preserves the in-memory root state while the application remains alive. This does not provide automatic persistence. The application starts with fresh state after process death.

On iOS and iPadOS, explicit close retires the window's UI and Eidos root once the scene is in the background and hidden. UIKit may retain session metadata until it discards the session. Eidos does not reopen a root for that closing session.

[Window Lab](../examples/rust-window-lab) shares text and a counter between independently closable windows. Open a child, close the main window, and continue editing in the child on a supported host.
