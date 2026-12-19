# Native menus

For a button that opens a menu or a row with secondary actions, see [dropdowns and context menus](overlays.md#offer-commands).

`ui.menu(read, action)` creates a scoped native menu. The reader returns `Vec<MenuItem<K>>`, where your key type implements `Clone + Eq`. The action receives the key of the selected item.

```rust
use eidos::{signal, MenuItem};
let dirty = signal(true);
let status = signal(String::new());
let display = status.clone();
ui.text(move || display.get());
let selection = status.clone();
let menu = ui.menu(
    move || vec![MenuItem::Action {
        key: "save",
        label: "Save".into(),
        enabled: dirty.get(),
        checked: None,
    }],
    move |key| { if key == "save" { selection.set("Save requested".into()); } },
);
let anchor = ui.text(|| "Document actions".into());
ui.button("Show actions", move || {
    if let Err(error) = menu.show(&anchor) {
        status.set(error.to_string());
    }
});
```

Items can be actions, separators, or labeled submenus. `checked: Some(bool)` gives an action a native check state. The action callback updates the application signal. Keys must be unique throughout the tree. Native controls provide menu tracking, keyboard navigation, and accessibility.

`Menu::show(&Element)` queues presentation anchored to an element in the same host. The menu may still be waiting to appear when this call succeeds. Observe `menu.state()` for `Idle`, `Presented`, or `Failed(MenuError)`. Anchored UIKit menus use the native iOS 16 edit-menu interaction. A detached anchor or inactive owner cannot present a menu. `dismiss()` ends the current presentation and rejects a queued selection from it.

## Install a menu bar

`ui.menu_bar(read, action)` uses the same model, with top-level entries restricted to submenus. Only one live bar may be registered in a host. Read `ui.capabilities()` to discover `menu_bar` support. It is unknown until native attachment. Unsupported hosts report a failed menu state. UIKit menu bars require iPadOS 26 or later. The generated application delegate forwards native menu building to the active scene. On Windows, standalone Eidos windows provide a WinUI menu bar. An embedded XAML surface supports anchored menus only. A bar's `Idle` state can mean tracking ended while the bar remains installed.

## Update or remove a menu

Signals read by the menu model update native items. A model change dismisses an old anchored presentation. Actions captured from an older model are discarded, including changes made before the reactive update reaches native code. Selection callbacks run after native tracking ends. Removing the menu's scope or container retires its callbacks. Dropping a `Menu` handle does not remove the registration.

Each host supports 64 live menus. A menu contains at most 256 records, eight nested levels, and a 64 KiB encoded model. Action and submenu labels contain 1 to 256 UTF-8 bytes without controls or line/paragraph separators. Shared view backgrounds do not style their interiors. Register [keyboard shortcuts](shortcuts.md) separately with `ui.shortcut`.

[Menu Lab](../examples/rust-menu-lab) demonstrates reactive enabled/check states and a conditional submenu that changes the menu structure. It supports anchored presentation and reports native menu-bar availability.
