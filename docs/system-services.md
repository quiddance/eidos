# System services

`Ui::system()` creates a service handle for clipboard text, URL opening, application preferences, file selection and [dialogs](dialogs.md). Create the handle in the UI scope that owns the requests. Clone it into button handlers that share that lifetime.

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
| `open_file(max_bytes, callback)` | `Result<SelectedFile, SystemError>` |
| `export_file(name, bytes, callback)` | `Result<(), SystemError>` |
| `alert(dialog, callback)` | `Result<(), SystemError>` |
| `confirm(dialog, callback)` | `Result<bool, SystemError>` |

Use `SystemCapabilities::supports(SystemOperation)` to check current native support. Capability bits can depend on the attached presentation owner and its availability. A supported operation can still fail because of clipboard state, application activity, missing URL handlers or system policy.

A missing preference or clipboard without text returns `Ok(None)`. An empty stored string returns `Ok(Some(String::new()))`. Removing a missing preference succeeds. Preference keys are case-sensitive and scoped to the application's identifier. Preferences store ordinary strings. Use a separate credential store for secrets.

`open_url` requires an explicit scheme, such as `https:` or `mailto:`. The native host parses the URL and asks the system to handle it. Success means the system accepted the request. The callback cannot tell you whether a page loaded or another application finished its work. Open URLs in response to a deliberate user action.

## Selected files

`open_file(max_bytes, callback)` presents a native file picker and reads the selected file into `SelectedFile { name: String, bytes: Vec<u8> }`. Choose a maximum between 1 byte and 16 MiB. Empty files are valid. The host checks the size while reading and returns an error if the file exceeds the limit, including when it grows after selection. File bytes may contain any value.

`export_file(name, bytes, callback)` takes an owned `Vec<u8>` of up to 16 MiB and presents the platform's export or save picker. The suggested name must be a single portable basename of 1 to 255 UTF-8 bytes. It cannot contain path separators, NUL, control characters or `:*?"<>|`, end in a period or space, or use a Windows device basename such as `CON` or `LPT1`. Selected display names must also fit within 255 UTF-8 bytes. A selected file's display name can contain characters that would be rejected in an export suggestion.

Both operations need an attached native presentation owner. Capabilities can reflect current presentation availability. An unavailable provider or denied access can still prevent a supported request. File pickers and dialogs share one presentation slot per host. Additional requests return `Busy`. Cancelling the picker produces `Cancelled`. Cancelling the Rust request or its scope suppresses its callback.

The host closes the file after reading and does not request persistent grants. The API returns a snapshot without a filesystem path, persistent grant or promise of later access to the original. It does not support directories or document editing in place. File I/O runs outside the UI thread. Export completion follows the chosen provider's semantics. Cloud synchronization and cross-platform crash durability are outside this contract.

[File Workbench](../examples/rust-file-workbench/README.md) demonstrates binary reads, bounded previews and export. Sandboxed macOS apps need `com.apple.security.files.user-selected.read-write` in their macOS entitlements. See [Apple packaging](native-integration.md#apple-signing-and-extensions).

## Cancellation and lifetime

The handle belongs to the UI scope where `Ui::system()` was called. Requests created later by button handlers still belong to that scope. Removing a conditional panel or keyed row cancels its outstanding requests. App closing cancels all outstanding requests and rejects new ones.

Call `SystemRequest::cancel()` to cancel an individual request. Dropping the request handle leaves the operation running. Cancellation suppresses the callback and removes work that has not been dispatched. It cannot undo an operation the system has already performed, such as a clipboard write or URL launch. Late and duplicate native replies are ignored.

`System` and `SystemRequest` stay on the UI thread. Use `Ui::channel()` to deliver worker results before requesting services from that thread. Service callbacks must not call back into the C bridge while a bridge call is active.

## Validation and errors

`SystemError` has a `kind` and a human-readable `message`. Match on `SystemErrorKind`, which includes `Unsupported`, `Denied`, `Cancelled`, `Unavailable`, `InvalidInput`, `Failed`, `Closed` and `Busy`. Native user cancellation can produce `Cancelled`. Explicit request or scope cancellation suppresses the callback instead.

Each host permits at most 256 pending service requests. Clipboard text is limited to 1 MiB, preference values to 64 KiB, and URLs to 8,192 UTF-8 bytes. Preference keys contain 1 to 128 ASCII letters, digits, periods, underscores or hyphens. Text cannot contain NUL. URLs cannot contain whitespace or control characters. Invalid input returns `InvalidInput`. Reaching the request limit returns `Busy`.

## Native behavior

| Platform | Clipboard and URL handling | Preferences |
| --- | --- | --- |
| macOS | AppKit pasteboard and workspace URL opening | Application-scoped `UserDefaults` domain |
| iPhone and iPad | UIKit pasteboard and application URL opening. System paste permission and app activity rules apply | Application-scoped `UserDefaults` domain |
| Windows | Unicode clipboard and native URI/shell URL handling | Current user's application-specific registry key |
| Linux | GTK display clipboard and GIO URL handling. Requires a graphical session and suitable handler | Application file under the user's configuration directory |
| Android | Android clipboard and view intent. Foreground access and system clipboard rules apply | Application-scoped `SharedPreferences` |

A successful preference write follows the native store's persistence semantics. A crash can still lose a recent write. Uninstalling the app or clearing its application data can remove preferences. Embedded applications keep the same service API and must close the host before destroying its native owner.

Build the [System Services example](../examples/rust-system-services/README.md) to try the operations and scope cancellation. [Native integration](native-integration.md) describes embedding and host ownership.
