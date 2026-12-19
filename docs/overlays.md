# Overlays and popup menus

Open **Overlays** in [Gallery](../examples/rust-gallery/README.md) to try the [six examples](../crates/eidos-catalog/src/overlays.rs). Choose a component based on the task.

| Task | Builder | Dismissal |
| --- | --- | --- |
| Inspect a file beside its name | `popover` | Outside press or an explicit action |
| Choose a sort order | `dropdown` | Native menu selection or cancellation |
| Offer commands for a specific row | `context_menu` | Native menu selection or cancellation |
| Edit a value before committing | `dialog` | Explicit action, Escape or Back |
| Adjust several export options | `sheet` | Outside press, explicit action, Escape or Back |
| Browse a library over the current view | `drawer` | Outside press, explicit action, Escape or Back |
| Acknowledge a successful save | `toast` | Timer or app state |

Use [system alerts and confirmations](dialogs.md) for a standard prompt. For custom content, Eidos places native controls in a layer inside the current host view. The host supplies the material, backdrop, focus handling and dismissal gestures. The layer stays inside the app window, including when the app embeds Eidos in a smaller view.

## Open a drawer on the right

`ui.drawer` fills the height of the host and leaves the page underneath in place. The default width is 360 logical units. On smaller screens the drawer narrows to leave room to tap outside. Put a header and close button above a scroll view to keep them visible while the list scrolls.

```rust
use eidos::{signal, style, Overlay, Ui};

fn chapters(ui: &mut Ui) {
    let open = signal(false);
    let show = open.clone();
    let button = ui.button("Chapters", move || show.set(true));
    ui.drawer(Overlay::new("Chapters").opener(&button), open.clone(), move |ui| {
        let close = open.clone();
        ui.button("Close chapters", move || close.set(false));
        ui.scroll(style! {grow: 1, shrink: 1, min_height: 0}, |ui| {
            for number in 1..=50 {
                ui.text(move || format!("Chapter {number}"));
            }
        });
    });
}
```

## Show details beside a control

Keep a Boolean signal for each presentation. Setting it to true builds the contents. Closing the popover sets it to false and releases its controls. Give the popover an accessible name and add the text you want people to see inside the builder.

```rust
use eidos::{signal, Overlay, Ui};

fn details(ui: &mut Ui) {
    let open = signal(false);
    let show = open.clone();
    let anchor = ui.button("Show details", move || show.set(true));
    let options = Overlay::new("File details").width(280.);
    ui.popover(&anchor, options, open.clone(), move |ui| {
        ui.text(|| "Travel journal.pdf".into());
        ui.text(|| "PDF document · 2.4 MB".into());
        let close = open.clone();
        ui.button("Done", move || close.set(false));
    });
}
```

The host places the popover beside its anchor. On a compact iPhone, UIKit can present the same content as a sheet. A scroll view around the anchor does not clip the popover. When you only need to position a decoration beside a sibling, use [anchored layout](layout.md) instead.

## Offer commands

Use a dropdown for commands that should be easy to find. Attach a context menu to an existing control to offer secondary actions. The control keeps its primary action. Both use [native menus](menus.md) with typed keys, checked items, separators, submenus and reactive enabled states.

```rust
use eidos::{signal, MenuItem, Ui};

fn sorting(ui: &mut Ui) {
    let sort = signal("Name");
    let read = sort.clone();
    ui.dropdown("Sort by", move || {
        ["Name", "Size"].into_iter().map(|key| MenuItem::Action {
            key,
            label: key.into(),
            enabled: true,
            checked: Some(read.get() == key),
        }).collect()
    }, move |key| sort.set(key));
}
```

```rust
use eidos::{ListItem, MenuItem, Ui};

fn journal(ui: &mut Ui, open: impl FnMut() + 'static, archive: impl FnMut(()) + 'static) {
    let row = ui.list_item(ListItem::new("Travel journal"), open);
    ui.context_menu(&row, || vec![MenuItem::Action {
        key: (), label: "Archive".into(), enabled: true, checked: None,
    }], archive);
}
```

The context menu opens on secondary click or long press, depending on the device. Keep important commands available through a visible button or menu as well. You can call `show(&row)` on the returned menu to provide another way to open it.

## Edit a draft in a dialog

Create the draft inside the builder so Cancel and Escape discard it. Keep the saved value outside. The example uses `opener` to return focus to the Rename button when the dialog closes.

```rust
use eidos::{batch, signal, ButtonVariant, Overlay, Signal, Ui, style};

fn rename(ui: &mut Ui, name: Signal<String>) {
    let open = signal(false);
    let show = open.clone();
    let button = ui.button("Rename", move || show.set(true));
    let options = Overlay::new("Rename draft").opener(&button);
    ui.dialog(options, open.clone(), move |ui| {
        let draft = signal(name.get());
        ui.input("Draft name", draft.clone());
        let cancel = open.clone();
        let close = open.clone();
        let saved = name.clone();
        ui.row(style! { gap: 8 }, |ui| {
            ui.button("Cancel", move || cancel.set(false));
            ui.button("Save", move || batch(|| {
                saved.set(draft.get());
                close.set(false);
            })).style(|| style! { button_variant: ButtonVariant::Prominent });
        });
    });
}
```

A dialog ignores presses on the backdrop by default. Popovers and sheets allow outside dismissal where the system supports it. Override the policy with `.dismiss_on_outside(false)` or supply a closure to `.dismiss_on_outside_when(...)`. The host reads the policy when the panel opens. Always include an explicit way to close a panel, particularly for an attached Mac sheet.

While a panel is open, only the frontmost panel receives interaction. Escape and Android Back close it before navigating away. An overlay declared in a navigation page closes when the page hides. Place it in a common ancestor if it needs to outlive a particular destination.

## Adapt a sheet to the window

Use a sheet for a short task that needs more room than a popover. AppKit attaches a sheet to the owning window. UIKit chooses a presentation for the available space. Android places a sheet at the bottom of a dialog window. Keep the content short enough to use with the keyboard open.

Eidos can keep a panel inside its root when the host is embedded or the requested placement or styling needs a custom surface. In that layout, a sheet spans the bottom at widths below 600 logical units and sits in the center at larger widths. GTK and WinUI also use this layout for sheets. The open signal and the builder work the same way in either presentation.

```rust
use eidos::{signal, Overlay, Ui};

fn export(ui: &mut Ui) {
    let open = signal(false);
    let show = open.clone();
    let button = ui.button("Export options", move || show.set(true));
    let cover = signal(true);
    ui.sheet(Overlay::new("Export options").opener(&button), open.clone(), move |ui| {
        ui.text(|| "Export as PDF".into());
        ui.toggle("Include cover", cover.clone());
        let close = open.clone();
        ui.button("Done", move || close.set(false));
    });
}
```

The cover setting lives outside the builder, so each change takes effect immediately. Use the dialog's draft pattern if you need an Apply button.

## Acknowledge a result

A toast leaves the current editor and keyboard focus alone. Keep the message short. Use an inline error or an explicit prompt for anything the user has to act on.

```rust
use eidos::{signal, Toast, Ui};
use std::time::Duration;

fn feedback(ui: &mut Ui) {
    let saved = signal(false);
    ui.toast(Toast::new("Journal saved").duration(Duration::from_secs(3)), saved.clone());
    ui.button("Show confirmation", move || saved.set(true));
}
```

The default timeout is three seconds. A duration of zero keeps the message visible until you set the signal to false. Writing true to an already true signal leaves the current timer running. Android can extend the timeout for accessibility.

## Design tokens

| Token | Default |
| --- | --- |
| `overlay/surface` | Platform material or background |
| `overlay/radius` | Platform corner radius |
| `overlay/inset` | 18 logical units, or 12 for a toast |
| `overlay/gap` | 12 logical units between children |

Leave the surface unset to keep the system material. If you supply a color, check text contrast in both color schemes. The preferred widths are 300 for a popover, 400 for a dialog, 520 for a sheet and 320 for a toast. Use `Overlay::width` to change a panel's preferred width.

## Platform guidance

| Platform | What to check |
| --- | --- |
| macOS | Keep a [popover](https://developer.apple.com/design/human-interface-guidelines/popovers) close to the triggering control. Verify secondary click, Escape, Tab and focus restoration with AppKit. |
| iOS | Use a [sheet](https://developer.apple.com/design/human-interface-guidelines/sheets) for a focused task. Test large text, the software keyboard and VoiceOver escape. UIKit supplies the material behind the content. |
| iPadOS | Check the anchor after resizing a window. Offer a visible route to commands in a [context menu](https://developer.apple.com/design/human-interface-guidelines/context-menus). Test both touch and pointer input. |
| Android | Try long press and system Back with [menus](https://developer.android.com/develop/ui/views/components/menus). Keep [toast messages](https://developer.android.com/guide/topics/ui/notifiers/toasts) short enough for large text. |
| Windows | Follow the [dialog and flyout guidance](https://learn.microsoft.com/en-us/windows/apps/develop/ui/controls/dialogs-and-flyouts/). Check focus traversal, Escape and system contrast themes. |
| Linux | Reserve [dialogs](https://developer.gnome.org/hig/patterns/feedback/dialogs.html) for interruptions that require a decision. Use [toasts](https://developer.gnome.org/hig/patterns/feedback/toasts.html) for brief feedback. Check the Menu key and Shift+F10 in GTK. |
