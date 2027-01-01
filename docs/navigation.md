# Navigation and application structure

Choose the navigation model by asking what Back should do. If Back returns to the previous screen, use a stack. If the user switches between peer views, use tabs. If the user selects an item to read or edit alongside a list, use a split view.

Try the [Application structure examples](../crates/eidos-catalog/src/navigation.rs) in [Gallery](../examples/rust-gallery/README.md). In **Navigation split view**, select **Three panes**, open a chapter and edit its note. Narrow the window. The editor stays open. Back returns to the chapter list.

## Sidebars and list items

Give a sidebar a bounded height or room to grow. Each section takes a signal so the app can restore which groups were open. Collapsing a group keeps its controls and selection alive.

```rust
use eidos::{signal, Icon, ListItem, Ui};

fn folders(ui: &mut Ui) {
    let selected = signal("Reading list");
    ui.sidebar(|ui| {
        ui.sidebar_section("Library", signal(true), |ui| {
            for (name, icon) in [("Reading list", Icon::Check), ("Searches", Icon::Search)] {
                let read = selected.clone();
                let write = selected.clone();
                ui.list_item(
                    ListItem::new(name).icon(icon).selected(move || read.get() == name),
                    move || write.set(name),
                );
            }
        });
    });
}
```

Use `subtitle` for a second line and `trailing` for a count or other short value. The whole row responds to activation. Assistive technology gets one name that includes the title, subtitle and trailing text. For a different arrangement, use `list_item_content(label, selected, clicked, build)` and supply that name yourself.

Use `list_item_with_action` when the trailing control performs a different action. The row and the action have separate focus targets.

```rust
use eidos::{Icon, ListItem, Ui};

fn message(ui: &mut Ui, open: impl FnMut() + 'static, remove: impl FnMut() + 'static) {
    ui.list_item_with_action(
        ListItem::new("Field notes").subtitle("Lake Sevan"),
        open,
        |ui| { ui.icon_button("Remove field notes", Icon::Remove, remove); },
    );
}
```

The optional numeric tokens `sidebar/inset` and `sidebar/gap` control the space around and between sections. Use `sidebar/heading` to set the section title color. Rows read `list-item/gap` between children, `list-item/inset` on each side and `list-item/padding` above and below. Leave foreground and background unset for platform selection colors. For thousands of records, put rows in a [virtual list](../crates/eidos/README.md#variable-height-virtual-lists).

### Keep a selected row disabled

Use `selectable_row` when you need to control a row’s enabled state or layout. It gives you the same selection behavior as `list_item_content` and leaves the style binding to you. Read the list defaults and your enabled signal in the same closure. A theme change then refreshes both together.

```rust
use eidos::{Signal, Ui};

fn result(ui: &mut Ui, name: Signal<String>, selected: Signal<bool>,
          enabled: Signal<bool>, open: impl FnMut() + 'static) {
    let title = name.clone();
    let row = ui.selectable_row(name.get(), move || selected.get(), open, |ui| {
        ui.text(move || title.get());
    });
    row.button_accessible_label(move || name.get());
    let tokens = ui.tokens();
    row.style(move || {
        let mut style = tokens.list_item_style();
        style.enabled = Some(enabled.get());
        style
    });
}
```

Keep the name nonblank. Selection and availability are independent, so disabling the row leaves the selection intact. If you supply your own layout, return your complete style from the same closure. Each style binding writes a complete snapshot. Adding another binding to `list_item_content` lets a later token refresh replace your custom values.

### Row position and middle click

Give the row a short name. Keep the position in a separate value so reordering does not change that name. Supply the position string in the app’s language.

```rust
use eidos::{Signal, Ui};

fn item(ui: &mut Ui, title: Signal<String>, selected: Signal<bool>,
        position: Signal<String>, open: impl FnMut() + 'static,
        preview: impl FnMut() + 'static) {
    let text = title.clone();
    let row = ui.selectable_row(title.get(), move || selected.get(), open, |ui| {
        ui.text(move || text.get());
    });
    row.button_accessible_label(move || title.get());
    row.accessible_details(move || (position.get(), String::new()));
    row.on_middle_click(preview);
}
```

On macOS, the row exposes selection and the spoken value separately. On Windows, a button reports selection through UI Automation `ItemStatus`. This does not provide the `SelectionItem` pattern. Leave the hint empty to expose the position through `HelpText`. An explicit hint takes precedence.

On macOS, Windows and Linux, `on_middle_click` binds a separate mouse action to a button or content button. Rebinding replaces the handler. The handler runs on release inside the button. On Windows, leaving the button cancels the gesture. Keyboard activation still uses the primary action. Provide another way to reach the secondary action for keyboard and touch users.

Eidos does not request focus for a middle click. The window manager may activate a background window before the button receives the press. The embedding app owns window activation policy.
## Reveal an element in a scroll view

Call `scroll_into_view()` on a mounted element to bring it into view without moving keyboard focus. For example, a button can reveal a heading while the user keeps typing in a search field.

```rust
use eidos::{style, Ui};

fn sections(ui: &mut Ui) {
    ui.scroll(style! { height: 240 }, |ui| {
        let heading = ui.text(|| "Preferences".into());
        heading.accessibility_heading(2);
        // Build the rest of the section here.
        ui.button("Back to preferences", move || heading.scroll_into_view());
    });
}
```

The nearest ordinary scroll view moves vertically after layout, just enough to show the target. If the target is taller than the viewport, scrolling stops when the target fills it. An outer scroll view stays in place. Only the last request for each scroll view in a batch applies.

Request the reveal when the target is mounted and visible in the UI tree. For a newly built section, issue the request from its builder after creating the heading. A hidden or removed target cannot trigger a later scroll. The request runs once, so subsequent updates leave the user’s scroll position alone. For a virtual list, use `VirtualList::reveal(index)` instead.

## Tabs

`tab_view` mounts a page for each key. Changing the label or moving the tab keeps its editor. Removing the key disposes its page. Change the selected key in the same signal update when you remove the selected item. With no selection, the first tab is displayed. An empty list has no page.

```rust
use eidos::{signal, Choice, ChoiceState, Icon, Ui};

fn notebook(ui: &mut Ui) {
    let pages = signal(ChoiceState {
        items: ["Notes", "Tasks"].into_iter()
            .map(|name| Choice { key: name.into(), label: name.into() })
            .collect(),
        selected: Some("Notes".into()),
    });
    let icon = |key: &str| match key {
        "Notes" => Some(Icon::Note),
        "Tasks" => Some(Icon::Checklist),
        _ => None,
    };
    ui.tab_view_with_icons("Notebook", pages, icon, |ui, key| {
        ui.input(format!("{key} draft"), signal(String::new()));
    });
}
```

Choose icons by key so they follow the page when a tab moves. Keep every label meaningful on its own. On iPhone and iPad, `tab_view_with_icons` uses SwiftUI's `TabView`. The system chooses where to put the bar and can show labels alone on iPad. For text-only tabs, use `tab_view`. Its UIKit bar sits below the page in windows narrower than 600 points and above it in wider windows.

On Mac both methods use SwiftUI tabs. Android, Windows and Linux use their existing text selectors. In scrolling content, give the tab view a height so it has room for both the selector and the page. Use `ui.tabs(label, pages)` for a selector you position yourself. Use a [segmented control](controls.md#segmented-controls) to filter one view.

## Toolbars

Put frequent actions first. Give each command a stable key and a visible label. Adjacent actions with the same group stay together visually. The host moves commands into an overflow menu when space runs out. Each activation delivers the command key, including repeated invocations of the same command.

```rust
use eidos::{ToolbarAction, Ui};

fn actions(ui: &mut Ui, run: impl FnMut(String) + 'static) {
    ui.toolbar("Document", || vec![
        ToolbarAction::new("new", "New"),
        ToolbarAction::new("share", "Share"),
        ToolbarAction::new("duplicate", "Duplicate").group("edit"),
        ToolbarAction::new("archive", "Archive").group("edit"),
    ], run);
}
```

The action list can read signals. For example, hide editing commands when a document is read-only. Use a short title that also makes sense in a menu.

## Navigation stacks

Use a Rust enum for the destinations. Every push creates a fresh page, even if the same route already appears in the path. Back disposes the current page and reveals the previous one. Keep a draft in the parent model if it must survive popping its own page.

```rust
use eidos::{signal, NavigationStack, Ui};

#[derive(Clone, PartialEq)]
enum Page { Planner, Booking }

fn trip(ui: &mut Ui) {
    let itinerary = signal(false);
    let show = itinerary.clone();
    let path = NavigationStack::new(Page::Planner)
        .title(|page| match page {
            Page::Planner => "Trip planner".into(),
            Page::Booking => "Booking".into(),
        })
        .action("Itinerary", move |_| show.set(true));
    ui.sheet("Itinerary", itinerary.clone(), move |ui| {
        ui.text(|| "Two nights in Tbilisi".into());
        let close = itinerary.clone();
        ui.button("Done", move || close.set(false));
    });
    ui.navigation_stack(path.clone(), move |ui, page| match page {
        Page::Planner => {
            ui.input("Destination", signal("Tbilisi".into()));
            let next = path.clone();
            ui.button("View booking", move || next.push(Page::Booking));
        }
        Page::Booking => {
            ui.text(|| "Two nights".into());
        }
    });
}
```

The title can read signals. The action receives the current route, so you can use one command across the stack. On iPhone and iPad, a titled stack uses SwiftUI navigation and puts the action in the system toolbar. Setting a custom `back_label` keeps the UIKit back button and places the title and action in the page header. Mac, Windows, Linux and Android also use a page header. The host window keeps its own toolbar.

`current()`, `depth()` and `can_go_back()` are reactive. The root has depth one. `pop()` returns false at the root. `pop_to_root()` removes every page above it.

## Split views

The width of the split view determines when it collapses. This also works inside a narrower pane of a larger window. Set the active pane whenever the user opens a destination, even while both panes are visible. That tells Eidos which pane to keep on screen if the window narrows.

```rust
use eidos::{signal, ListItem, NavigationPane, NavigationSplitView, Ui};

fn journal(ui: &mut Ui) {
    let view = NavigationSplitView::new().sidebar_width(200.).breakpoint(600.);
    ui.navigation_split_view(view.clone(), move |ui| {
        ui.sidebar(|ui| {
            ui.list_item(ListItem::new("Travelogue").selected(|| true),
                move || view.show(NavigationPane::Detail));
        });
    }, |ui| {
        ui.input("Trip note", signal(String::new()));
    });
}
```

For three panes, call `navigation_split_view_three(view, sidebar, content, detail)`. Use `show(NavigationPane::Content)` when a section opens a list and `show(NavigationPane::Detail)` when an item opens its editor. In compact mode Back goes from detail to content to sidebar. In two panes it goes straight to the sidebar. The selected item and the draft belong to your app. Keep separate drafts keyed by item if the user can switch records before saving.

The default sidebar is 224 logical units wide and the optional content column is 264. The default breakpoint reserves another 400 for detail. Override these with `sidebar_width`, `content_width` and `breakpoint`. For a divider the user can drag, see [split panes](editing.md#split-panes).

Hidden pages retain native views and reactive subscriptions. They take no layout space and cannot receive input. Choose small route values and load expensive data only when needed. Retained state lasts for the lifetime of the mounted view. Store any data you need after the app exits separately.

## Platform behavior

These controls live in the Eidos content area. A toolbar can belong to one pane. Window chrome and system navigation remain under the host application's control.

| Platform | Design and behavior |
| --- | --- |
| macOS | Use a [sidebar](https://developer.apple.com/design/human-interface-guidelines/sidebars) for a collection and keep [toolbar](https://developer.apple.com/design/human-interface-guidelines/toolbars) actions close to their content. AppKit groups in-page actions in segmented controls and moves overflow to a menu. Press `Command-[` to go back. |
| iOS | Keep [tab destinations](https://developer.apple.com/design/human-interface-guidelines/tab-bars) stable. Use the system Back action or swipe from the leading edge. Let the system choose the [material](https://developer.apple.com/design/human-interface-guidelines/materials) for each bar. |
| iPadOS | Let [split views](https://developer.apple.com/design/human-interface-guidelines/split-views) adapt to the window. Check narrow multitasking widths, the leading-edge gesture and a hardware keyboard. |
| Android | Follow the [list-detail pattern](https://developer.android.com/develop/adaptive-apps/guides/list-detail). System Back returns to the previous destination. Tabs scroll horizontally and less frequent [actions](https://developer.android.com/develop/ui/views/components/appbar/actions) move into a popup menu. |
| Windows | Follow the [NavigationView pattern](https://learn.microsoft.com/en-us/windows/apps/design/controls/navigationview) for major destinations. WinUI uses SelectorBar for tabs and [CommandBar](https://learn.microsoft.com/en-us/windows/apps/develop/ui/controls/command-bar) for actions. Alt+Left goes back. |
| Linux | Keep [view switchers](https://developer.gnome.org/hig/patterns/nav/view-switchers.html) short. GTK groups toolbar commands in a [menu](https://developer.gnome.org/hig/patterns/controls/menus.html) when the bar no longer fits. Alt+Left goes back. |

Apple and Android hosts can animate stack changes when system motion settings allow it. GTK and WinUI switch immediately. Check keyboard traversal, large text, contrast and reduced motion with the [platform design guide](platform-design.md).
