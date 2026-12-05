# System services

`Ui::system()` creates a service handle for clipboard text, URL opening and application preferences. The same Rust API works with each native host. Call it while building the UI scope that owns the requests, then clone the handle into button handlers.

```rust
use eidos::{signal, Ui};

fn clipboard(ui: &mut Ui) {
    let system = ui.system();
    let status = signal(String::new());
    let output = status.clone();
    ui.button("Copy greeting", move || {
        let done = output.clone();
        let request = system.write_clipboard_text("Hello", move |result| {
            done.set(match result {
                Ok(()) => "Copied".into(),
                Err(error) => format!("{:?}: {}", error.kind, error.message),
            });
        });
        if let Err(error) = request {
            output.set(format!("{:?}: {}", error.kind, error.message));
        }
    });
    ui.text(move || status.get());
}
```

Each method returns `Result<SystemRequest, SystemError>` immediately. An error here means the request was rejected before reaching the host. An accepted request completes later through its callback on the UI thread. Callbacks can update signals and enqueue other service requests.

## Operations

| Method | Callback result |
| --- | --- |
| `capabilities(callback)` | `Result<SystemCapabilities, SystemError>` |
| `read_clipboard_text(callback)` | `Result<Option<String>, SystemError>` |
| `write_clipboard_text(text, callback)` | `Result<(), SystemError>` |
| `open_url(url, callback)` | `Result<(), SystemError>` |
| `read_preference(key, callback)` | `Result<Option<String>, SystemError>` |
| `write_preference(key, value, callback)` | `Result<(), SystemError>` |
| `remove_preference(key, callback)` | `Result<(), SystemError>` |

Use `SystemCapabilities::supports(SystemOperation)` to check whether an operation is implemented. Support does not guarantee access: clipboard state, application activity, installed URL handlers and system policy can still cause an operation to fail.

A missing preference or clipboard without text returns `Ok(None)`. An empty stored string returns `Ok(Some(String::new()))`. Removing a missing preference succeeds. Preference keys are case-sensitive and scoped to the application's identifier. Preferences store ordinary strings; use a separate credential store for secrets.

`open_url` requires an explicit scheme, such as `https:` or `mailto:`. The native host parses the URL and asks the system to handle it. Success means the request was handed to the system, not that a page loaded or another application completed its work. Open URLs in response to a deliberate user action.

## Cancellation and lifetime

The handle belongs to the UI scope where `Ui::system()` was called. Requests created later by button handlers still belong to that scope. Removing a conditional panel or keyed row cancels its outstanding requests. App closing cancels all outstanding requests and rejects new ones.

Call `SystemRequest::cancel()` to cancel an individual request. Dropping the request handle leaves the operation running. Cancellation suppresses the callback and removes work that has not been dispatched. It cannot undo an operation the system has already performed, such as a clipboard write or URL launch. Late and duplicate native replies are ignored.

`System` and `SystemRequest` stay on the UI thread. Use `Ui::channel()` to deliver worker results before requesting services from that thread. Service callbacks must not call back into the C bridge while a bridge call is active.

## Validation and errors

`SystemError` has a `kind` and a human-readable `message`. Match on `SystemErrorKind`, which includes `Unsupported`, `Denied`, `Cancelled`, `Unavailable`, `InvalidInput`, `Failed`, `Closed` and `Busy`. Native user cancellation can produce `Cancelled`; explicit request or scope cancellation suppresses the callback instead.

The application permits at most 256 pending service requests. Clipboard text is limited to 1 MiB, preference values to 64 KiB, and URLs to 8,192 UTF-8 bytes. Preference keys contain 1–128 ASCII letters, digits, periods, underscores or hyphens. Text cannot contain NUL. URLs cannot contain whitespace or control characters. Invalid input returns `InvalidInput`; reaching the request limit returns `Busy`.

## Native behavior

| Platform | Clipboard and URL handling | Preferences |
| --- | --- | --- |
| macOS | AppKit pasteboard and workspace URL opening | Application-scoped `UserDefaults` domain |
| iPhone and iPad | UIKit pasteboard and application URL opening; system paste permission and app activity rules apply | Application-scoped `UserDefaults` domain |
| Windows | Unicode clipboard and native URI/shell URL handling | Current user's application-specific registry key |
| Linux | GTK display clipboard and GIO URL handling; requires a graphical session and suitable handler | Application file under the user's configuration directory |
| Android | Android clipboard and view intent; foreground access and system clipboard rules apply | Application-scoped `SharedPreferences` |

A successful preference write follows the native store's persistence semantics; it is not a cross-platform crash-durability guarantee. Uninstalling the app or clearing its application data can remove preferences. Embedded applications keep the same service API and must close the host before destroying its native owner.

Build the [System Services example](../examples/rust-system-services/README.md) to try the operations and scope cancellation. [Native integration](native-integration.md) describes embedding and host ownership.
