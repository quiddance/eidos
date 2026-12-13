# Eidos Browser

The [Rust toolbar](src/lib.rs) sends navigation commands to a Chromium page through a native extension. The address field accepts a complete URL. Choose Go to navigate. Back, Forward, Reload and Stop operate on the current page. The title and status come from Chromium events. Reload becomes available after the native page reports its URL. Closing the tab destroys its native page. Opening it creates a page at the current address with fresh history.

The app requires a host that registers `dev.eidos.experimental.chromium.page`, version 2. The [manifest](Cargo.toml) selects an external host on every target. The ordinary Eidos host does not include Chromium. Use the [Chromium host setup](../../experiments/chromium/README.md) to build and launch the supplied macOS or Linux X11 adapter. Linux can use Xwayland in a Wayland session. Windows, iOS, iPadOS and Android require their own engine adapters.

Set `EIDOS_EXPERIMENT_PAGES` to the absolute path of the [local pages](pages) directory to start with deterministic local content. `EIDOS_BROWSER_HOME` overrides the initial URL. Without either variable the browser opens `about:blank`.

The local pages contain links, a form, a long scrolling region and a button that changes the title. Page input and scrolling belong to Chromium. The toolbar belongs to Eidos.

The macOS launcher stores browser data under `~/Library/Application Support/Eidos Browser/` with a separate Keychain identity. The Linux launcher uses `~/eidos-browser/profile`. Both locations are separate from the engine provider's browser profile.

## Native contract

All integers use little-endian encoding. Strings use a `u32` byte count followed by UTF-8 bytes, without a terminator. Receivers reject truncated strings, invalid UTF-8, unknown flags or opcodes, and trailing bytes.

Properties contain an opcode (`u8`), sequence (`u64`), and URL string. The opcodes are Idle = 0, Navigate = 1, Back = 2, Forward = 3, Reload = 4 and Stop = 5. Only Navigate accepts a nonempty URL field. Each action increments the sequence, including repeated actions. A mounted adapter executes a sequence at most once and retains the same native page across actions.

Events contain flags (`u8`), URL, title and error strings, in that order. Flag bits are loading = 1, can go back = 2 and can go forward = 4. Each event is a complete snapshot. An empty error clears the previous error. Events update the address only when the reported URL changes, so title and loading changes do not overwrite an address being edited.

The native adapter owns its page, event subscription and attached surface. Unmounting must unsubscribe, detach the surface and destroy the page. Callbacks from a removed page must not reach a replacement node. Host shutdown must release all pages before shutting down the Chromium runtime.
