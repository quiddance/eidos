# Native presentation bridge

Application code uses [dialogs](dialogs.md), [menus](menus.md) and [windows](windows.md). Follow the [bridge rules](bridge.md#ownership-and-failures) when implementing these APIs in a host.

Encode integers in little-endian order. Copy borrowed operands before scheduling native work. Queue completions from presentation and tracking callbacks, then call Rust on the UI thread after the batch ends.

## Capabilities

Pass exactly eight bytes to `eidos_ui_host_capabilities(app, bytes)`, starting with version `u32 = 1`, followed by a `u32` mask. Bits 0, 1, and 2 mean anchored menus, menu bars, and managed independent windows. Other bits are invalid. Report capabilities on attachment and when availability changes.

Default external hosts report anchored menus only. Advertising managed windows requires an application owner that handles opening, activation, and closure. Embedding does not grant permission to destroy the containing native window.

## Alerts and confirmations

Use service requests and cancellations with kinds 9 (alert) and 10 (confirmation). The request is version `u32 = 1`, followed by title, message, accept and cancel in order. Prefix each UTF-8 string with its `u32` byte length. Alerts require an empty cancel string.

Titles are bounded to 256 bytes, messages to 16 KiB, and nonempty button labels to 128 bytes. Reject NUL throughout. Titles and labels reject C0, C1, U+2028, and U+2029. Messages permit LF and tab but reject other C0/C1 characters. Line and paragraph separators are permitted in messages.

Successful alerts return an empty service payload. Successful confirmations return exactly one `u32`, 0 for cancellation/dismissal or 1 for acceptance. Native dismissal is a successful outcome. Programmatic cancellation suppresses completion through the existing scoped service registry.

Dialogs share presentation ownership with file pickers. Reject competing native presentation with `Busy`. Release ownership after dismissal, before delivering the completion callback.

## Menus

Each host supports 64 live registrations. Models contain at most 256 records, nesting depth 8, and 64 KiB of encoded bytes. Menu IDs are private nonzero `u32` values. Revisions are nonzero `u64` values.

| Operation | Fixed command fields | Text payload |
|---|---|---|
| 17, upsert | `id` menu, `parent` owning container, `index = 1`, `kind` 0 anchored or 1 bar | Revision `u64`, record count `u32`, preorder records |
| 18, show | `id` menu, `parent` anchor, `index = 1` | Revision `u64`, presentation serial `u64` |
| 19, dismiss | `id` menu | Presentation serial `u64` |
| 20, remove | `id` menu | Empty |

Write the kind, action ID, depth, flags and label byte length as five consecutive `u32` fields, then append the label bytes. Kinds are 0 action, 1 separator, and 2 submenu. Root records have depth 0. Action IDs are unique within a revision and range from 1 through 256. Other records use action ID 0.

Action flag bits are enabled (1), check-state present (2), and checked (4). Checked requires check-state present. Submenus use flags 1. Separators use flags 0 and an empty label. Other labels contain 1 to 256 UTF-8 bytes and reject the single-line characters listed above. Menu-bar roots must all be submenus. Only one live bar is allowed per host.

### Report menu state and actions

Pass exactly 32 bytes to `eidos_ui_menu(app, bytes)`.

| Offset | Value |
|---|---|
| 0 | Version `u32 = 1` |
| 4 | Menu ID `u32` |
| 8 | Revision `u64` |
| 16 | Presentation/activation serial `u64` |
| 24 | Event `u32` 0 state, 1 selected action |
| 28 | State code or action ID `u32` |

State codes are 0 idle/dismissed, 1 presented/installed, 2 unsupported, 3 unavailable, 4 busy, and 5 failed. Anchored events use the nonzero Rust presentation serial. A selection arrives before dismissal for that presentation, or by itself. Accepting the selection returns the Rust state to idle.

Bar state events use serial 0. State 1 enables action delivery after installation. State 0 ends tracking without uninstalling. Errors disable action delivery until another successful installation report. Every bar selection uses a strictly increasing nonzero native activation serial per registration, including across model revisions. This permits repeated clicks while rejecting replayed events.

### Dismiss a menu safely

Updating a model dismisses an old tracked presentation. Native and Rust both reject stale revisions and retired scopes. Rust rereads the current model before accepting an action, so a pending reactive update cannot retarget an old selection. Dismissal invalidates queued anchored selections.

A dismiss request with serial N retires visible or pending presentations of that menu with serial at most N. Older requests cannot close newer presentations. After actual retirement, acknowledge explicit dismissal with state 0 and request serial N. Spontaneous native closes retain their actual presentation serial. Rust coalesces pending models and presentation requests per menu. Native menu keyboard tracking remains in control of its own input.

## Windows

Window tokens are private, process-local, nonzero `u64` values. The UI-thread registry holds at most 32 pending or claimed child roots. A root is constructed in a detached reactive scope and held until claimed once by native code.

Operations 21 (open), 22 (activate), and 23 (close) use `id = 0`, `index = 1`, and an eight-byte token payload. Opening uses a nonzero token. Activate and close commands must match the receiving host's token. Token 0 represents the initial host only.

`eidos_window_claim(token)` transfers a child `Ui*` once. It returns null for unknown, retired, or already claimed tokens. The native owner calls it after copying and releasing the command batch, constructs a normal host around the returned root, and registers its waker before draining updates. Read the title with `eidos_ui_title` and the initial size with `eidos_ui_initial_size`. `eidos_ui_window_token(app)` identifies an adopted child's token, or returns 0 for the initial root.

`eidos_window_event(token, event)` reports 1 attached/open, 2 closed, 3 unsupported, 4 unavailable, or 5 failed. Closed/failed events retire registry ownership. A claimed root remains native-owned until its normal lifecycle and `eidos_ui_destroy` complete. Repeated terminal reports are harmless.

### Close the opener or shut down

Returning an open command from `eidos_ui_updates` marks it dispatched. Native code must copy the full batch before allowing an originating host to be destroyed. Closing an opener before dispatch fails the unclaimed child and releases it. Once dispatched, opening and subsequent child operations are independent of the opener.

`eidos_windows_shutdown()` releases unclaimed creations at application termination. The native application owner closes claimed hosts normally. Do not invoke global shutdown for an individual window close. Never serialize pointers in native scene activities or Android intents.

After a Rust boundary, pending updates in other live roots enqueue their native wakers. Callbacks must only schedule later UI-thread work. They must not reenter synchronously. This permits ordinary shared signals while preserving each root's native ownership.

### Restore a mobile scene or activity

After process death, the system cannot restore captured Rust closures. Start with fresh application state if the token is missing. Configuration reattachment must retain a complete native host with a replaceable current owner. A drained Rust graph must not be attached to an empty native view tree.
