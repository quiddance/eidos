# Native controls

Use a [switch](#switches) for a Boolean setting, a [slider](#slider) for a numeric range or a [choice](#single-choice) for a list of named options. Each writes user edits to a signal. A [progress indicator](#progress) only reads state. All return an `Element` that accepts a reactive [style](layout.md#responsive-styles).

For sidebars, selectable rows, tabs, toolbars, stacks and split views, see [Navigation and application structure](navigation.md).

Use [overlays and popup menus](overlays.md) for contextual actions, custom dialogs, sheets and transient feedback.

For searchable options, hierarchical data, sortable tables and command palettes, see [advanced controls](advanced-controls.md).

For editable cells, date ranges, responsive collections and event timelines, see [specialized controls](specialized-controls.md).

For form validation, grouped choices, split buttons and retry flows, see [Forms, actions and feedback](forms-actions-feedback.md).

## Buttons and icons

Use `ui.button("Add task", add)` for a title. To put an icon, text, image or drawing inside the same hit target, add a content block. The first argument names the whole button for accessibility.

An ordinary button with automatic dimensions reserves at least 44 × 44 points on iOS and iPadOS or 48 × 48 dp on Android. Desktop hosts measure the native title and bezel. Check the hit area again if you constrain the size. Use `button_leading` or `button_trailing` to align a title with nearby content.

Field help, list subtitles, trailing values and timeline captions follow the host font by default. Set the `text/caption` font token to style them together. Validation messages use the platform error color unless you set `field/error`.

```rust
use eidos::{signal, ui, Icon, Ui};

fn actions(ui: &mut Ui) {
    let tasks = signal(0_u32);
    let count = tasks.clone();
    ui! { ui,
        button("Add task", move || tasks.update(|n| *n += 1)) {
            icon(Icon::Add);
            text("Add task");
        }
        text(move || format!("Tasks added {}", count.get()));
    }
}
```

The button lays out its children in a centered row. You can nest rows, columns, grids and stacks. Keep the contents decorative. Put a second action or an editor outside the button. A nested interactive control causes a panic during construction.

Use `button_content` directly to keep the element handle. Both kinds of button accept `button_variant`. Leave it at `Automatic` to use the platform default. Other choices are `Prominent`, `Plain` and `Destructive`. These hints affect presentation. Your callback decides what the action does.

```rust
use eidos::{style, ButtonVariant, Icon, Ui};

fn save(ui: &mut Ui, commit: impl FnMut() + 'static) {
    let button = ui.button_content("Save", commit, |ui| {
        ui.icon(Icon::Check);
        ui.text(|| "Save".to_owned());
    });
    button.style(|| style! { button_variant: ButtonVariant::Prominent });
    let state = button.button_state();
    ui.show_when(move || state.get().focused, |ui| {
        ui.text(|| "Save the current draft".to_owned());
    });
}
```

Call `button_state()` when another view needs to respond to `hovered`, `pressed`, `focused` or `disabled`. It returns a read-only `Memo<ButtonState>`. The host reports changes after it finishes applying updates, so the state can lag behind an edit. Use the activation callback to perform the action. Use an application signal for persistent state such as selection.

Content buttons start at a minimum of 44 logical points on iOS and iPadOS, 48 dp on Android and 32 logical units on desktop. Override `min_width` or `min_height` for a different minimum. The default horizontal and vertical insets are 12 and 6. Set `padding_x`, `padding_y` and `gap_x` to override them, including with zero.

Use `ui.icon(Icon::Search)` next to a title. For a standalone symbol with meaning, use `ui.labeled_icon(Icon::Search, "Search")`. Icons start at 18 × 18 logical units. Set `width`, `height` and `foreground` to change their size and tint. The available names are `Add`, `Remove`, `Close`, `Search`, `Settings`, `Back`, `Forward`, `Check`, `Delete` and `More`. Each host maps the names to SF Symbols, Fluent glyphs, GTK symbolic icons or Android vector paths.

On WinUI, set `border_width: 0` on the button to remove the native border around a centered glyph. Set `foreground` on the button and leave the child text color unset so it can inherit the button’s disabled color. An explicit foreground on the child takes precedence.

### Template images on Apple platforms

Register an `NSImage` or `UIImage` on the main thread before creating the host. Use a unique key in each registry. For example, a macOS app can supply a vector image from its asset catalog.

```swift
let registry = EidosNativeRegistry()
if let image = NSImage(named: "Inspect") {
    registry.registerTemplateImage("inspect", image: image)
}
let host = EidosHost(application: app, registry: registry)
```

Use the same key in Rust. If the registry has no matching image, or the app runs on another platform, Eidos uses the fallback icon. Keep the accessible name on the button.

```rust
use eidos::{style, ButtonVariant, Icon, Signal, Ui};

fn inspect(ui: &mut Ui, available: Signal<bool>, open: impl FnMut() + 'static) {
    let button = ui.button_content("Inspect", open, |ui| {
        ui.template_icon("inspect", Icon::Search)
            .style(|| style! {width: 16, height: 16});
    });
    button.style(move || style! {
        button_variant: ButtonVariant::Plain, enabled: available.get(),
        apple_preserve_disabled_content: true, macos_label_foreground: true
    });
}
```

When a substitute would change the meaning of an icon, call `registry.hasTemplateImage("status")` on the main thread after registration and before creating the host. If it returns false, handle the missing asset before mounting. Check every key the surface can use, including later states.

On Apple targets, `ui.required_template_icon("status", "Sync status")` requires that exact registered image. A missing registration is a precondition failure. The registry checks the key only. Your app must verify that the image is correct. Inside `button_content`, use `ui.required_template_icon("status", "")` so the button owns the accessible name. Choose the artwork separately on other platforms.

The image supplies the shape. The button supplies the tint unless the icon has its own foreground. On macOS, `macos_label_foreground` uses the system label color for a regular input, icon or content button. An explicit `foreground` wins.

On macOS, bind `button_feedback` to `Some(ButtonFeedback { .. })` to show press feedback through the background fill and keep the artwork at full opacity. Without that binding, pressing dims the artwork to 70% opacity.

Apple hosts dim disabled button content by default. Use `apple_preserve_disabled_content` when the surrounding UI already communicates that the action is unavailable. The button remains disabled for keyboard, pointer and accessibility actions.

### Icon fonts

Use `ui.decorative_text` for an icon-font glyph next to a control that already explains its purpose. The glyph stays visible and follows its signal. It has no keyboard stop or spoken name. On Windows it remains in the raw automation tree.

```rust
let glyph = ui.decorative_text(|| "\u{e721}".into());
glyph.style(|| eidos::style! {
    font_family: "ms-appx:///Icons.ttf#Example Icons",
    font_size: 14,
    inset_free_text: true,
    secondary_text: true
});
```

If a WinUI icon font must fit a fixed slot, call `glyph.windows_disable_text_scaling()` when you create the glyph. This turns off `TextBlock.IsTextScaleFactorEnabled` for that element only. It works on `ui.text` and `ui.decorative_text`. Leave scaling enabled for words and numbers so they follow the reader’s text size setting. Other hosts ignore this call.

Package your font with the application and use its family name and code point. This example uses a WinUI package URI. Inside `button_content`, ordinary `ui.text` is already decorative. Put the accessible name, tooltip and activation callback on the button. Keep meaningful text, such as a match count, accessible with `ui.text`.

For a floating action on Apple platforms, try `style! { apple::glass: true }`. See [materials and effects](platform-design.md#materials-and-effects) for availability, fallbacks and when to use this style.

### Section headings

Mark a standalone text label as a heading when you create it. Choose a level from 1 to 6 to reflect the section’s place in the document. The heading keeps its font, visible text and accessible name.

```rust
let heading = ui.text(|| "Notifications".into());
heading.accessibility_heading(2);
```

WinUI and GTK expose the level. GTK needs the role before the label is realized, so set it in the builder. AppKit on macOS 26 and later, UIKit and Android 9 and later expose a heading without a numeric level. Earlier macOS and Android versions keep the ordinary text role. Decorative text and button children cannot be headings.

## Separators

Use a horizontal separator between groups in a column. Use a vertical separator between items in a row.

```rust
use eidos::{style, Orientation, Ui};

fn actions(ui: &mut Ui) {
    ui.column(style! { gap: 8 }, |ui| {
        ui.text(|| "Recent files".into());
        ui.separator(Orientation::Horizontal);
        ui.row(style! { gap: 8, height: 32 }, |ui| {
            ui.text(|| "Local".into());
            ui.separator(Orientation::Vertical);
            ui.text(|| "Shared".into());
        });
    });
}
```

The separator stretches across its container and reserves one logical unit for its thickness. The host draws a hairline using the system separator color and display scale. Set the surrounding space with the parent's gap and padding.

Separators let clicks pass through and add no keyboard or screen reader stop. If a section needs a spoken name, give it a heading. Use a split pane for a draggable divider.

## Keeping a status row visible

To pause a dismissal timer while someone reads a message or uses its controls, observe the row once when you build it.

```rust
let row = ui.row(style! { padding: 8 }, |ui| {
    ui.text(|| "Download complete".into());
    ui.button("Open", open_download);
});
let pointer = row.hovered();
let focus = row.focus_within();
let paused = eidos::memo(move || pointer.get() || focus.get());
```

Read `paused.get()` in the effect that manages your timer. Rows, columns and stacks can observe the pointer over their bounds, including padding and passive text. The observer adds no tab stop and leaves clicks to the existing controls. On Windows, the XAML root must receive mouse movement. A completely transparent area with no hit target or a child that handles movement can prevent updates. Hover alone cannot tell you which overlapping view received a click.

`focus_within()` stays true while native focus moves between descendants. Use `focused()` for a single control. Hiding the container clears both hover and descendant focus.

## Polite live text on Windows

For a status label that changes over time, set the live region when you create the label.

```rust
let status = ui.text(move || message.get());
status.windows_live_polite();
```

Windows sets `AutomationProperties.LiveSetting` to `Polite` on the native TextBlock. Eidos leaves focus alone and raises no explicit notification. Other platforms ignore this setting. Keep the label mounted and update its text through the signal when possible. If you replace a keyed row, call the method on each new label. Assistive technology decides whether to announce a newly mounted label. Avoid sending a separate notification for the same change.

## Selectable text and copy feedback

Use `ui.selectable_text` for read-only text that people may want to copy in part. It wraps across lines and follows the same reactive updates as `ui.text`. Place it outside buttons. For a separate Copy button, write the entire value through [system services](system-services.md). Wait for the clipboard callback before announcing success.

```rust
use eidos::{signal, Ui};

fn version_block(ui: &mut Ui) {
    let version = signal(String::from("Version 2.4\nBuild 105"));
    let visible = version.clone();
    let block = ui.selectable_text(move || visible.get());
    let system = ui.system();
    ui.button("Copy version", move || {
        let source = block.clone();
        let request = system.write_clipboard_text(version.get(), move |result| {
            if result.is_ok() {
                source.windows_announce_polite("Copied");
            }
        });
        if request.is_err() {
            block.windows_announce_polite("Copy unavailable");
        }
    });
}
```

Call `button.windows_announce_polite("Copied")` on a button or use a standalone label as the source, as above. Windows queues a UI Automation notification without changing the accessible name or moving focus. The source must still be mounted, visible and enabled when Windows receives the request. Use a localized message of up to 4096 UTF-8 bytes without NUL characters. Empty messages have no effect. Other platforms ignore this call. Provide visible feedback for copy failures on every platform.

Call `block.center_text()` when you create a standalone `ui.text` or `ui.selectable_text` label to center each line within its bounds. The label keeps its place in the parent layout. Give it enough width for the alignment to be visible. Omit the call for native alignment.

On Windows, use `windows_select_all_and_copy` when Copy should also leave the whole block selected.

```rust
use eidos::Ui;

fn copy_block(ui: &mut Ui) {
    let block = ui.selectable_text(|| "Version 2.4\nBuild 105".into());
    block.center_text();
    let system = ui.system();
    ui.button("Copy version", move || {
        let source = block.clone();
        let request = system.windows_select_all_and_copy(&block, move |result| {
            source.windows_announce_polite(if result.is_ok() { "Copied" } else { "Copy failed" });
        });
        if request.is_err() {
            block.windows_announce_polite("Copy unavailable");
        }
    });
}
```

The service selects the current text when WinUI handles the request. Use a visible, enabled, nonempty selectable label from the same host. A successful reply means WinUI selected the full text and returned from `CopySelectionToClipboard`. Eidos never reads the clipboard to verify the write. A failed copy can leave the text selected. Cancellation suppresses the callback and cannot undo a completed copy. Other platforms return `Unsupported` immediately. Use `write_clipboard_text` for a portable copy action that leaves selection alone.

On macOS, selectable labels keep native cell insets so selection aligns with the text. If an embedded app has no Edit menu handling Copy and Select All, forward key events to `EidosHost.handleKeyEvent(_:)`. Selection belongs to the native control and can reset when the string changes.

## Fields and validation

Use `ui.field` to keep the label visible while someone types. Return the editor from the closure so Eidos can associate it with the label, required state and help text. The returned element still accepts `request_focus()` and `on_submit()`.

```rust
use eidos::{signal, Field, Ui};

fn profile(ui: &mut Ui) {
    let name = signal(String::new());
    let read = name.clone();
    let field = Field::new("Display name")
        .description("Other members can see this name.")
        .required(true)
        .error(move || read.get().trim().is_empty().then(|| "Enter a name.".into()));
    ui.field(field, |ui, label| ui.input(label, name));
}
```

A nonempty error replaces the description. Returning `None` or blank text restores it. The editor stays mounted while feedback changes. Use `required_when(move || ...)` if the requirement can change. The marker and accessibility metadata describe the requirement. Your application decides when to show an error or block submission.

The label and help use the system font. The optional [design tokens](design-systems.md) `field/gap` and `field/error` control spacing and error text color. Include a useful correction in the message so the reader can act on it without relying on color.

## Keyboard navigation in desktop dialogs

On macOS and Windows, call `grid.icon_grid_navigation(4)` for a four-column `ui.grid` whose direct children are buttons in row order. Pass the column count again if the layout changes. The grid has one Tab stop. Arrow keys move focus within a row or column, and Home and End move to the first and last available buttons. Moving focus leaves selection unchanged. Use `ui.selectable_row` for each icon and set the selection in its click handler.

Call `panel.dialog_keys(&save, &cancel)` after building both buttons inside the panel. Bind again if either button is replaced. The bindings apply while focus is inside the panel. Plain Return invokes the default action and Escape requests cancellation. Native editing, active composition, field submit actions and registered shortcuts take precedence. WinUI buttons keep their own Return behavior. AppKit overlays handle Escape before the panel.

In an embedded AppKit window, forward key-down events for Return, keypad Enter and Escape to `host.handleKeyEvent(event)`. Consume an event only when that method returns true. The standalone host already forwards these events.

## Plain inputs and changing counts

On Windows, call `field.windows_max_length(4096)` on a regular `ui.input` to set the native TextBox limit. WinUI handles typing, paste, composition and undo. Pass the limit in UTF-16 code units. Use zero to remove it. Eidos leaves the bound string intact, so validate programmatic values separately. Other platforms ignore this setting.

When a toolbar draws its own field background and focus outline, use `plain_input` on a regular `ui.input`. Call it once when building the field. The two arguments set the horizontal and vertical insets on each edge, in logical units. Use `plain_input(0, 0)` if the surrounding view supplies all the spacing. AppKit still leaves space inside its field editor.

For a rounded WinUI container with a translucent fill, set `windows_inner_border_background: true` on the surrounding row, column, grid or stack. The fill starts at the inside edge of the border, even when the border is transparent. The border takes no space in layout. Set padding separately to keep the editor clear of it. Other platforms ignore this setting.

To align the caret with a nearby label on macOS, call `field.plain_input_content_bounds(0, 0)` instead. The layout reserves the text area. The native field extends 2 points into the space on each side to accommodate AppKit’s editor padding. Leave that space free of other controls and clipping edges. Any horizontal and vertical insets you pass still apply inside the text area. Other platforms treat this call like `plain_input`.

```rust
use eidos::{signal, style, Ui};

fn query_bar(ui: &mut Ui) {
    let query = signal(String::new());
    ui.row(style! {}, |ui| {
        let field = ui.input("Search documents", query);
        field.plain_input(8, 4);
        field.style(|| style! {font_size: 13, min_height: 28, secondary_placeholder: true});
        let focused = field.focused();
        ui.style(move || style! {border_width: 1, focus_border: focused.get()});
    });

    let matches = signal(12);
    let visible = matches.clone();
    let count = ui.text(move || format!("{} / 30", visible.get()));
    count.style(|| style! {
        font_size: 12, font_weight: 500, tabular_digits: true,
        secondary_text: true, inset_free_text: true, character_ellipsis: true, max_width: 80
    });
    count.text_accessible_label(move || format!("Match {} of 30", matches.get()));
}
```

If a single-line label needs to match nearby SwiftUI text on macOS, call `count.macos_swiftui_text()` when you create it and set `inset_free_text: true` as above. SwiftUI draws the string using the label’s font and foreground. AppKit still measures the label and exposes its accessibility name and value. Turning off `inset_free_text` restores AppKit drawing.

Use this option only on standalone `ui.text` labels. Each opted-in label adds a hosting view. Other platforms keep their native rendering. This option leaves the surrounding views and shadows in their existing composition group.

Keep the border width constant so focus changes leave the editor in place. `focus_border` uses the platform focus color on rows, columns and stacks. `secondary_text` uses the platform secondary foreground for text. An explicit `border_color` or `foreground` takes precedence. Error text takes precedence over secondary text.

The hosts resolve these colors from the active native theme. Apple and WinUI use dynamic system colors or theme resources. GTK uses the theme’s dim label and selected background. Android uses theme attributes and switches to primary text color for increased contrast on Android 14 and later. Check the result with your actual background and contrast settings.

Use `secondary_placeholder` on `ui.input` to show its label as a hint in an empty field. WinUI uses the secondary text brush in the normal, pointer-over and focused states. GTK uses the theme’s entry placeholder. Omit this setting to keep the platform default.

If your app supplies its own palette, set `placeholder_color` on `ui.input`. Pass an `eidos::Color` or a packed `0xRRGGBBAA` value. The last byte sets opacity. Only the hint changes color. Typed text still uses `foreground`.

```rust
let field = ui.input("Search documents", eidos::signal(String::new()));
let tint = eidos::signal(Some(eidos::Color(0x374151cc)));
let read = tint.clone();
field.style(move || eidos::Style {
    placeholder_color: read.get(),
    secondary_placeholder: true,
    ..Default::default()
});
```

Set `tint` to `None` to return to the secondary color in this example. Without `secondary_placeholder`, clearing the override restores the native default. A zero alpha makes the hint transparent. It does not clear the override. In high contrast, Apple and WinUI use the system foreground. Android listens for contrast changes on Android 14 and later. GTK detects common high-contrast theme names. If a GTK theme or version does not expose the placeholder child, the native hint keeps its theme color.

Use `inset_free_text: true` on `ui.text` or `ui.decorative_text` when you want a single line without native label padding. On macOS, the natural width is the font’s typographic advance rounded up to a whole point. Ordinary labels keep the AppKit line height and baseline. Decorative glyphs stay centered vertically. The font’s side bearings and your layout gaps still apply. Leave room for glyphs that extend beyond their advance, since the label clips at its bounds. The setting preserves the label’s accessibility behavior.

`character_ellipsis` keeps a text label on one line and trims its end when the available width is too small. Give it a width constraint such as `max_width` or let the parent constrain it. The signal and spoken label keep their full strings. The native control decides how many characters fit and restores the text when the available width grows.

Use `middle_ellipsis` when the ending helps identify a long name.

```rust
let site = ui.text(|| "reports.europe.example.org".into());
site.style(|| style! { middle_ellipsis: true, max_width: 180 });
```

AppKit, UIKit, GTK and Android keep text from both ends when space allows. WinUI uses its native trailing ellipsis. The full text and any separate accessible name stay intact. If both ellipsis flags are set, `middle_ellipsis` takes precedence.

On macOS, `ui.input` uses AppKit’s selected text color by default. Set `macos_inherit_selection_foreground: true` to keep the field’s text color when the user selects a range. For example, use both settings below to keep the system label color during selection.

```rust
field.style(|| style! {
    macos_label_foreground: true,
    macos_inherit_selection_foreground: true
});
```

The selection background still follows AppKit. Check that the text remains legible against that background in both appearances and with increased contrast. Eidos restores the editor’s previous foreground setting when editing ends or you turn the option off. Other platforms ignore this setting.

The native editor still handles selection, marked text and submission. Supply a visible keyboard focus indicator whenever you remove native chrome. Layout padding controls the container. Editing insets control the text inside the field. Search, password and code fields keep their platform presentation.

`tabular_digits` asks the font for equal-width digits. Other characters keep their usual widths. A font without tabular figures may ignore this request. Set `font_family` to a monospaced family if the entire label should use fixed-width characters.

`text_accessible_label` binds a spoken name to standalone text. Return an empty string to restore the default. Keep automation identifiers stable when translating or updating the label. For decorative text inside a button, give the button its accessible name instead.

## Localized integer counts

Enable the `integer-format` feature on your `eidos` dependency. Create one formatter for the view and reuse it when the count changes.

```rust
use eidos::{IntegerFormatter, Signal, Ui};

fn results(ui: &mut Ui, total: Signal<i64>) -> Result<(), String> {
    let numbers = IntegerFormatter::current()?;
    ui.text(move || numbers.format(total.get()));
    Ok(())
}
```

Use `IntegerFormatter::new("en-US")?` for a specific formatting locale. It renders `123456789` as `123,456,789`. Format each number separately and let your translation determine the order and surrounding words. Allow space for grouping separators in the label.

On macOS, iOS and iPadOS, `current()` uses the current Core Foundation locale. Windows, Linux and Android use ICU4X with the system’s preferred locale. Supply the locale explicitly when an app overrides that preference. Recreate the formatter when the locale changes. The formatter accepts signed 64-bit integers and leaves numeric editing and parsing unchanged.

## Number fields

Pass a typed signal directly for an unbounded field. Use `NumberField` for inclusive limits, decimal formatting or a pair of step buttons.

```rust
use eidos::{signal, NumberField, Ui};

fn order(ui: &mut Ui) {
    ui.number_field("Reference", signal(100_u64));
    let tickets = signal(2_u32);
    ui.number_field("Tickets", NumberField::new(tickets).range(1, 12).step(1));
    let rate = signal(3.5_f64);
    ui.number_field("Rate", NumberField::new(rate).range(0., 100.).precision(2));
}
```

Each valid edit updates the signal. Partial input such as `-`, an overflowing integer, nonfinite value or out-of-range draft stays local to the editor. Submitting or leaving the field restores the latest valid value. An `on_submit` callback sees that value. A programmatic change updates the text without generating a user submission.

Integer values retain their original type and precision. Floating-point fields accept a period or comma as the decimal separator and display a period. Grouping separators are unsupported. `precision(2)` formats the committed text to two places and leaves the signal's value intact. Use a positive, finite step. The buttons stop at the bounds. Typing between steps is allowed. Use `step_labels("Decrease tickets", "Increase tickets")` to supply localized action names.

## Search fields

Use `input_accessible_label` when the spoken name differs from the placeholder. Both `ui.input` and `ui.search_field` support this binding.

```rust
let field = ui.input("Search…", query.clone());
field.input_accessible_label(|| "Search".into());
```

The closure can read a signal. Return an empty string to restore the original name. Changing the name leaves the placeholder, query and focus alone. For a custom clear action, use a separate named button beside `ui.input`. The native search field keeps its built-in clear behavior.

When a plain input stays mounted across sections, bind the placeholder and spoken name separately. Keep the field outside any keyed subtree that changes with the section.

```rust
let labels = signal(("Search books…", "Search books"));
let field = ui.input("Search", query.clone());
let hint = labels.clone();
let name = labels.clone();
field.input_placeholder(move || hint.get().0.into());
field.input_accessible_label(move || name.get().1.into());
labels.set(("Search authors…", "Search authors"));
```

An empty placeholder clears the hint. An empty spoken name restores the original constructor label. Neither binding writes the query or requests focus. Restore a saved query through its signal. Programmatic writes do not call `on_committed_edit`. Replacing the query itself can change the native selection.

Bind `ui.search_field` to a string. Read the string to filter results as the query changes. The native clear action sets the same signal to an empty string. Use `on_submit` for an explicit search.

```rust
use eidos::{signal, Ui};

fn search(ui: &mut Ui) {
    let query = signal(String::new());
    let submitted = signal(String::new());
    let last = submitted.clone();
    ui.search_field("Search cities", query.clone())
        .on_submit(move || submitted.set(query.get()));
    ui.text(move || format!("Last search · {}", last.get()));
}
```

### Actions during composition

A valid draft can still be on screen when the user starts composing another character. Read `field.is_composing()` to disable an action until the input method finishes. Check the same condition in the action itself.

```rust
use eidos::{memo, signal, style, Ui};

fn add_item(ui: &mut Ui, mut add: impl FnMut(String) + 'static) {
    let draft = signal(String::new());
    let field = ui.input("Item", draft.clone());
    let composing = field.is_composing();
    let read = draft.clone();
    let ready = memo(move || !composing.get() && !read.get().trim().is_empty());
    let allowed = ready.clone();
    let button = ui.button("Add", move || {
        if allowed.get() {
            add(draft.get());
        }
    });
    button.style(move || style! { enabled: ready.get() });
}
```

Call `is_composing()` when building a plain input or search field. It follows that editor’s native composition session, even if the final string matches the previous draft. Hiding, disabling or removing the field clears the observation. Use `on_committed_edit` for side effects that require a changed, committed string.

### Search after composition

Use `on_committed_edit` on `input` or `search_field` when a search should wait for the user to confirm an input method candidate. The signal still tracks live edits. Programmatic signal updates do not trigger the callback. During marked text entry on macOS and Windows, the native editor keeps its draft when a snapshot changes the signal. The final user edit takes precedence.

```rust
use eidos::{signal, Ui};

fn library(ui: &mut Ui) {
    let query = signal(String::new());
    let confirmed = signal(String::new());
    let direction = signal(1);
    let field = ui.search_field("Search library", query);
    field.automation_id("library.query");
    field.on_committed_edit(move |text| confirmed.set(text));
    field.on_submit_with_modifiers(move |keys| direction.set(if keys.shift { -1 } else { 1 }));
}
```

`on_submit` and `on_submit_with_modifiers` share a single handler. The last registration wins. `SubmitModifiers` exposes `shift`, `control`, `alt` and `command`. Software keyboards and UIKit's Return delegate can report all four as false.

### Search suggestions on macOS and Windows

Call `search_suggestions` once on a search field. Supply a snapshot of the results, with a stable key and a visible label for each row. Two rows can have the same label. AppKit uses a child panel with a native table. WinUI uses the suggestion list in its native search field. Other platforms ignore the binding.

```rust
use eidos::{signal, Choice, Ui, SearchSuggestionEvent, SearchSuggestions};

pub fn search(ui: &mut Ui, mut open: impl FnMut(String) + 'static,
              mut submit: impl FnMut(String) + 'static, mut dismiss: impl FnMut() + 'static) {
    let query = signal(String::new());
    let field = ui.search_field("Search books", query.clone());
    let results = signal(SearchSuggestions::default());
    let edits = results.clone();
    field.on_committed_edit(move |text| {
        let needle = text.to_lowercase();
        let items = [("a", "Orlando"), ("b", "The Waves")]
            .into_iter()
            .filter(|(_, title)| title.to_lowercase().contains(&needle))
            .map(|(key, title)| Choice { key: key.into(), label: title.into() })
            .collect();
        edits.set(SearchSuggestions {
            items,
            empty_label: Some("No books found".into()),
            open: !text.is_empty(),
        });
    });
    let read = results.clone();
    let bare = results.clone();
    field.search_suggestions(move || read.get(), move |event| match event {
        SearchSuggestionEvent::Chosen(_) => {}
        SearchSuggestionEvent::Escape => dismiss(),
        SearchSuggestionEvent::Submitted(key) => {
            results.update(|list| list.open = false);
            open(key);
        }
        SearchSuggestionEvent::OpenChanged(visible) => {
            results.update(|list| list.open = visible);
        }
    });
    field.on_submit(move || {
        bare.update(|list| list.open = false);
        submit(query.get());
    });
    field.request_focus();
}
```

Use `Chosen` for previews. Arrow keys can change the highlighted item several times before the user accepts it. Eidos disables automatic text replacement. To replace the query, set its signal yourself on `Submitted`. That write does not call `on_committed_edit`. A submission with no chosen item goes to `on_submit` instead.

Set `open` when the field is ready to show results. Mirror `OpenChanged` into your state so a dismissed popup stays closed. With no matches, `empty_label` supplies a disabled row with an accessible name. Use `None` to close an empty list. Changing keys, labels or the empty message invalidates pending row events. When loading asynchronously, discard responses for obsolete queries before updating the signal.

Keep the result set short. Each row creates a native list item while the popup is open. `SearchSuggestions::validate` checks up to 4,096 rows, unique nonempty keys of up to 256 bytes, nonempty labels of up to 4,096 bytes and a total encoded size of at most 1 MiB. Strings cannot contain NUL.

When you queue work, capture the submitted key in `Submitted` or read the query signal inside `on_submit` and copy that string into the request. A highlighted row only records a preview. A popup can close after a selection or after dismissal, so use `OpenChanged` only for visibility. Eidos waits for pending row events before reporting the native close. Replacing the results or explicitly closing the list invalidates queued selections. Keep the result list intact while previewing a row.

For on-demand search, build the field inside `ui.show_when` and set the visibility signal to false in `dismiss`. Keep the query separate from any persistent filters. Removing the field also removes the popup. A closed popup leaves the field itself accessible while it remains mounted.

On macOS, the field needs a visible key window and an active editor. Up and Down move the highlight while the editor keeps focus. Escape sends `SearchSuggestionEvent::Escape` even if the list is closed. During marked text entry the input method handles these keys. In an embedded host, give `EidosHost.handleKeyEvent(_:)` the first chance at Escape before handling window shortcuts. Pass unhandled events on to AppKit. Test actual input methods and VoiceOver in the embedding application.

Windows keeps its native dismissal behavior. `Escape` is a macOS event. Existing `windows_suggestions` bindings and `WindowsSuggestionEvent` continue to work on Windows. Choose one binding per field.

### WinUI query icon and popup height

Call either setter on an existing `search_field`. Package the icon font with the application and supply its WinUI family name and glyph.

```rust
let field = ui.search_field("Search books", query.clone());
field.windows_query_icon("ms-appx:///Icons.ttf#Example Icons", '\u{e721}', 14.0);
field.windows_max_suggestion_list_height(320.0);
```

The icon size and maximum popup height use positive, finite device-independent pixels. The glyph stays at the requested size when the reader changes text scaling. The editor keeps its own font and scaling. WinUI can show a shorter list when space is limited. Omit the setters to keep the standard Find symbol and native height limit. Other platforms ignore both calls.

### Select text after submitting on macOS

Use `macos_select_all_on_submit` with a regular `ui.input` when the next keystroke should replace the submitted text. Register a submit handler as usual.

```rust
use eidos::{signal, style, Ui};

fn search(ui: &mut Ui, mut navigate: impl FnMut(bool) + 'static) {
    let field = ui.input("Search", signal(String::new()));
    field.style(|| style! { macos_select_all_on_submit: true });
    field.on_submit_with_modifiers(move |keys| navigate(!keys.shift));
}
```

The selection applies only while the same editor still owns focus and contains the submitted text. It skips marked text, hidden fields and disabled controls. It never requests focus. Use [`focus_and_select_all()`](focus.md) for a separate command that should move focus to the field.

### Give controls stable automation identifiers

Call `element.automation_id("library.next")` when building a control. Reuse the identifier when rebuilding that control. Choose distinct names within a surface and scope lookups to the host when two windows show the same view. Identifiers must be nonblank, contain no control characters and fit in 256 UTF-8 bytes.

Apple uses the accessibility identifier, WinUI uses AutomationId, GTK uses the widget name and Android uses the view tag. Spoken labels stay separate. Controls without a custom identifier keep their generated defaults.

## Icon buttons and tooltips

Give an icon button an accessible action name even when it also has a tooltip. Bind `tooltip` to any element and return an empty string to remove the hint. The platform handles timing, placement and dismissal. On iPhone and iPad, the tooltip uses pointer interaction. A touch-only user needs a visible cue for essential information.

```rust
use eidos::{signal, Icon, Ui};

fn basket(ui: &mut Ui) {
    let count = signal(0_u32);
    let add = count.clone();
    ui.icon_button("Add item", Icon::Add, move || add.update(|n| *n += 1))
        .tooltip(|| "Add one item to the basket".into());
    ui.labeled_badge("Items in basket", move || count.get().to_string());
}
```

### Button accessibility hints

Use `button_accessible_hint` on a regular or content button to explain the action without changing its name. A content button can show text that changes while its name stays the same.

```rust
use eidos::{Signal, Ui};

fn review(ui: &mut Ui, title: Signal<String>, warning: Signal<String>,
          open: impl FnMut() + 'static) {
    let button = ui.button_content("Review document", open, |ui| {
        ui.text(move || title.get());
    });
    button.button_accessible_hint(move || warning.get());
}
```

Return an empty string to clear the hint. The visible tooltip stays independent. On Apple platforms, clearing the hint restores the current tooltip as accessibility help. WinUI clears the local UI Automation HelpText value. Screen readers can omit hints, so show important warnings visibly too.

### Give a status a name, value and help

Use `accessible_details` to bind a pair of strings in the order `(value, hint)`. Keep the name stable as the status changes. For a passive symbol, use a labeled icon. For an action, put the name and details on the button and keep the artwork decorative.

```rust
use eidos::{Icon, Signal, Ui};

fn status(ui: &mut Ui, state: Signal<String>) {
    let mark = ui.labeled_template_icon("sync", Icon::Check, "Sync status");
    mark.tooltip(|| "Last sync".into());
    mark.accessible_details(move || (state.get(), String::new()));
}

fn action(ui: &mut Ui, state: Signal<String>, open: impl FnMut() + 'static) {
    let button = ui.button_content("Sync status", open, |ui| {
        ui.template_icon("sync", Icon::Check);
    });
    button.accessible_details(move || (state.get(), "Show sync history".into()));
}
```

For a standalone font glyph, use `ui.text` and bind its name with `text_accessible_label`. For `ui.image`, supply the name in `Image::description`. You can also use `accessible_details` on a regular button or a labeled icon. Use one details binding per element. On buttons it replaces the need for `button_accessible_hint`.

Apple exposes the value and hint separately. An empty hint keeps the tooltip visual only. WinUI HelpText and GTK description each take one string, so they use the hint when present and otherwise the value. If both facts matter on those platforms, supply the complete localized help string as the hint. Android 30 and later expose state and hint separately. Older Android versions use the same fallback as WinUI. Return two empty strings to clear the details.

### Shortcut hints for Windows screen readers

Bind `windows_accelerator_key` to the localized shortcut your app already handles. WinUI exposes the string through `AutomationProperties.AcceleratorKey`. Return an empty string to clear it when the binding goes away. The accessible name and tooltip stay independent. This property installs no key handler and has no effect on other platforms.

```rust
use eidos::{Signal, Ui};

fn search(ui: &mut Ui, query: Signal<String>, shortcut: Signal<String>) {
    let field = ui.input("Search", query);
    field.windows_accelerator_key(move || shortcut.get());
}
```

### Pointer feedback on plain content buttons

On macOS and Windows, bind the hover and pressed fills to the button. Keep the shortcut in the localized tooltip. The tooltip does not register the shortcut.

```rust
use eidos::{style, ButtonFeedback, ButtonVariant, Color, Icon, Ui};

fn back_button(ui: &mut Ui, go_back: impl Fn() + 'static, hint: String) {
    let button = ui.button_content("Back", go_back, |ui| {
        ui.icon(Icon::Back);
    });
    button.style(|| style! {button_variant: ButtonVariant::Plain, radius: 6});
    button.tooltip(move || hint.clone());
    button.button_feedback(|| Some(ButtonFeedback {
        hover: Color(0x33558814),
        pressed: Color(0x33558824),
        macos_label_foreground: true,
        macos_hover_ms: 140,
    }));
}
```

AppKit uses the system label color with the supplied alpha when `macos_label_foreground` is true. Hover eases out unless Reduce Motion is on. Pressing changes the fill immediately and keeps the icon at full opacity. WinUI uses both RGBA colors with native button transitions. Disabled buttons show neither fill. Return `None` to restore ordinary button feedback. Other hosts keep their existing behavior.

## Segmented controls

Use a segmented control for a small set of mutually exclusive options. It shares [ChoiceState](#single-choice) with `ui.choice`. Selection follows an item's key if the items move. Start with `selected: None` to leave the selection empty. Use `ui.choice` if the labels won't fit side by side at large text sizes.

```rust
use eidos::{signal, Choice, ChoiceState, Ui};

fn period(ui: &mut Ui) {
    let period = signal(ChoiceState {
        items: vec![
            Choice { key: "day".into(), label: "Day".into() },
            Choice { key: "week".into(), label: "Week".into() },
        ],
        selected: Some("day".into()),
    });
    ui.segmented_control("Time period", period.clone());
    ui.text(move || period.get().selected.unwrap_or_default());
}
```

## Badges

Use `ui.badge(|| "New".into())` for a brief, read-only status. Use `ui.labeled_badge` to give an abbreviated value or count context. Both take a reactive text closure. The host measures the text and its insets. A badge has no click action. Put it inside [button content](#buttons-and-icons) to make the whole row actionable. To hide a zero count, wrap the badge in `ui.show_when`.

## Switches

Use `ui.toggle("Email alerts", enabled.clone())` when you want the control to display its own caption. Use `ui.switch("Email alerts", enabled.clone())` when the surrounding row already describes the setting. The switch uses the label as its accessible name. It takes the native size of the switch alone.

To send the parent app an intent only when the user changes the value, use `switch_with_action`. This example gives the description the spare width so the switch sits at the trailing edge of the row.

```rust
use eidos::{signal, style, Align, Ui};

fn alerts(ui: &mut Ui) {
    let enabled = signal(false);
    let settings = enabled.clone();
    let intents = ui.host_intents();
    ui.row(style! { gap: 12, align: Align::Center }, |ui| {
        ui.text(|| "Email me a weekly summary".into())
            .style(|| style! { grow: 1, shrink: 1 });
        ui.switch_with_action("Weekly email", enabled, move |checked| {
            intents.send([u8::from(checked)]);
        });
    });
    settings.set(true);
}
```

The example uses one byte for the new value. The action runs after the signal changes. Setting the value from Rust or applying a [host snapshot](native-integration.md#exchange-snapshots-and-intents) updates the switch without sending an intent. An `effect` would also run on initialization and programmatic writes.

## Tab completion and held Return

For an ordinary `ui.input` on macOS or Windows, use `on_plain_tab` to accept a completion only when one is available. Decide synchronously. Return `true` to consume Tab or `false` to leave focus navigation to the platform. Shift-Tab and other modified Tab combinations bypass the callback. While the input method has marked text, it keeps control of these keys.

```rust
use eidos::{signal, Signal, Ui};

pub fn title_input(
    ui: &mut Ui,
    completion: Signal<Option<String>>,
    mut save: impl FnMut(String, bool) + 'static,
) {
    let title = signal(String::new());
    let field = ui.input("Title", title.clone());
    let edit = title.clone();
    field.on_plain_tab(move || {
        let Some(text) = completion.get() else { return false };
        edit.set(text);
        completion.set(None);
        true
    });
    field.on_submit_once_with_modifiers(move |keys| save(title.get(), keys.alt));
}
```

Use `on_submit_once_with_modifiers` for one submission per Return press. Holding Return suppresses repeats on macOS and Windows. Releasing and pressing again submits again. Option on macOS and Alt on Windows both set `keys.alt`. This handler replaces any previous submit handler. The independent `on_committed_edit` callback still receives committed user edits. If you set the text from the Tab callback, update your completion state there too.

Both methods target `ui.input`. Other platforms ignore the Tab registration and use their ordinary modified-submit behavior. Rebuild the native host and Rust library together when adding these callbacks.

## Secure fields and keyboard submission

`ui.input` and `ui.secure_input` both bind to a `Signal<String>`. The secure field uses the platform's masked editor. Register `on_submit` on either field to handle Return or Done. Reading the signal in the callback gives you the current text. For a fixed number of digits, use a [grouped code field](#grouped-codes).

```rust
use eidos::{signal, Ui};

fn code_field(ui: &mut Ui, verify: impl Fn(&str) + 'static) {
    let code = signal(String::new());
    let field = ui.secure_input("Eight-digit code", code.clone());
    field.on_submit(move || {
        code.with(|text| verify(text));
        code.set(String::new());
    });
}
```

The field name describes its purpose. Your app decides which characters and lengths to accept. Registering another action replaces the previous one. Editing the text or moving focus away does not submit it.

`Ui::inspect()` returns an empty text value for a secure field. Masking protects the displayed text. The Rust signal, native editor and bridge still handle the original string. Keep it out of logs, analytics and accessible labels. Clearing the signal resets the field without guaranteeing that every copy in memory has been erased.

## Grouped codes

Use `otp_input` for a one-time code the user needs to check before submitting. Pass the number of digits in each group. For example, `&[4, 4]` draws two groups of four. The entire control has one accessible name, one focus target and one editable string.

```rust
use eidos::{signal, style, Ui};

fn pairing(ui: &mut Ui, verify: impl Fn(&str) + 'static) {
    let code = signal(String::new());
    let field = ui.otp_input("Eight-digit code", code.clone(), &[4, 4]);
    field.style(|| style! { max_width: 360, height: 52, shrink: 1 });
    field.on_submit(move || {
        code.with(|digits| {
            if digits.len() == 8 {
                verify(digits);
            }
        });
    });
    ui.button("Focus code", move || field.request_focus());
}
```

The cells share the available width. In a stretching column, `max_width` lets the field narrow from 360 to 272 logical units without changing the group sizes. Use `secure_otp_input` with the same arguments to draw dots.

For the device that shows the code, use `otp_display`. It draws the same cells at full contrast and exposes the grouped digits as one static accessibility value. It has no editor, selection, copy action or keyboard focus. Updating the signal replaces the digits.

```rust
use eidos::{signal, style, Ui};
let mut ui = Ui::new("Pairing", "com.example.pairing", 360., 100.);
let code = signal("00428761".to_owned());
ui.otp_display("Pairing code", code.clone(), &[4, 4])
    .style(|| style! { max_width: 360, height: 52, shrink: 1 });
```

Pasting `0012-3456` into an empty field writes `"00123456"` to the signal. The native editor discards non-digits and limits the insertion to the available slots. Filling the last slot never submits automatically. The user can still edit the code, then press Return or Done. Check completeness in the callback.

Choose at least one group. Each length must be positive and the total must fit within 32 digits. Set the signal to an empty string to clear the field. Rust writes must contain only ASCII digits and fit the configured capacity. Invalid groups or programmatic values panic. All three variants redact their text in `Ui::inspect()`. Only the masked variant hides the digits on screen.

## Slider

Keep the range, step and value in a single `SliderState` signal. When the range changes, set all three together so the current value stays in bounds.

```rust
use eidos::{signal, SliderState};
let mut ui = eidos::Ui::new("Controls", "dev.example.controls", 360., 200.);
let adjustment = signal(SliderState {
    min: -1.0,
    max: 1.0,
    value: 0.0,
    step: Some(0.25),
});
ui.slider("Adjustment", adjustment.clone());
adjustment.set(SliderState {
    min: -2.5,
    max: 2.5,
    value: 0.0,
    step: Some(0.5),
});
```

Native edits update `value` while preserving the current range and step. `None` means continuous interaction. WinUI uses the semantic range and a step frequency of 1/1,048,576 of the span for continuous sliders. Android uses 1,048,576 normalized intervals. UIKit also uses normalized Float positions. These controls can round intermediate values even in continuous mode.

A step must be positive and representable, with at most 1,048,576 intervals. Values are `min + n * step`, plus the exact maximum endpoint when the last interval is shorter. User edits snap to the nearest value, rounding ties up. `SliderState::snap` applies that rule to a candidate value. Use it with a valid range and step when an application explicitly wants snapping.

The range, its width and the value must be finite. The value must lie within the range. You can set a value between steps programmatically. Native display can quantize a value, but encoding never changes application state. `validate()` returns an error explaining an invalid state. Invalid states fail at mount time or when the signal updates.

## Single choice

```rust
use eidos::{signal, Choice, ChoiceState};
let mut ui = eidos::Ui::new("Controls", "dev.example.controls", 360., 200.);
let mode = signal(ChoiceState {
    items: vec![
        Choice { key: "quiet".into(), label: "Quiet".into() },
        Choice { key: "fast".into(), label: "Fast".into() },
    ],
    selected: Some("quiet".into()),
});
ui.choice("Mode", mode.clone());
```

Give each option a stable key so reordering the list preserves the selection. To remove a selected item, clear or replace `selected` in the same signal update. `None` represents no selection. Native user selection sets a key. An empty list is valid. No default selection is written into the signal.

Keys must be unique, contain 1 to 256 UTF-8 bytes and contain no NUL. Labels may contain up to 4,096 UTF-8 bytes and no NUL. A control supports at most 4,096 choices, with a total encoded snapshot of at most 1 MiB. `ChoiceState::validate()` checks these constraints, including whether the selected key exists.

A native menu action created before the ordered options change is ignored. Old slider events are likewise ignored after a range or step change. Value-only updates do not cancel already queued user edits. The UI loop processes them in order.

## Progress

```rust
let mut ui = eidos::Ui::new("Controls", "dev.example.controls", 360., 200.);
let busy = eidos::signal(false);
let completed = eidos::signal(0.25);
ui.progress("Download", move || {
    if busy.get() {
        eidos::Progress::Indeterminate
    } else {
        eidos::Progress::Fraction(completed.get())
    }
});
```

Fractions must be finite and between zero and one. Progress has no edit callback. Native hosts own indeterminate animation and stop it when the control is removed or the host closes. The Rust application does not run an animation loop.

If a row already announces the status, make the indicator decorative to avoid a second announcement. Use `progress_with_options` to stop indeterminate animation while paused or when the reader prefers reduced motion.

```rust
use eidos::{Progress, ProgressOptions, Signal, Ui};

fn transfer(ui: &mut Ui, fraction: Signal<Option<f64>>, paused: Signal<bool>) {
    let environment = ui.environment();
    ui.progress_with_options("Transfer", move || {
        let value = fraction.get();
        let reduce = environment.get().and_then(|e| e.reduced_motion);
        ProgressOptions {
            progress: value.map_or(Progress::Indeterminate, Progress::Fraction),
            decorative: value.is_none(),
            animate_indeterminate: !paused.get() && reduce == Some(false),
        }
    });
}
```

Have the row announce “Size unknown” until a fraction arrives. The example waits for an explicit motion preference before animating. Inactive indeterminate bars are always decorative. They keep their layout slot and can appear as an empty track or a stopped activity indicator. Keep the unknown state in your model. A fraction of zero means a known total with no work completed.

When the fraction becomes available, the same control exposes its measured value. Set `decorative: true` for every state if the row also announces percentages. The animation flag only affects indeterminate progress.

### Circular progress

Use a ring when you have a square space for progress. The same ring can show activity while the total is unknown and a measured fraction once it arrives.

```rust
use eidos::{style, Progress, Signal, Ui};

fn loading(ui: &mut Ui, fraction: Signal<Option<f64>>) {
    let ring = ui.progress_ring("Loading", move || {
        fraction.get().map_or(Progress::Indeterminate, Progress::Fraction)
    });
    ring.style(|| style! { width: 36, height: 36 });
}
```

A ring asks for 24 logical units per side by default. It takes no keyboard focus and lets pointer input pass through. A surrounding container can still receive clicks. The host draws the ring and runs its animation, so you only need to update the signal when progress changes.

When the host reports reduced motion, unknown progress becomes a stationary arc. It keeps its accessible label without reporting a percentage. Use `ui.progress_ring_with_options` with the same `ProgressOptions` as the bar to pause motion yourself or to set `decorative: true` when another control already announces progress. A measured ring continues to show its fraction in either motion setting.

## Appearance and native behavior

Use `style` for layout, outer decoration and enabled state. An ancestor's disabled state prevents interaction with its controls. Native keyboard and accessibility behavior remain available. Sliders report values in the units of your range. Android can publish a numeric accessibility range only when its Float endpoints and value remain finite and distinct. For wider or narrower double ranges, it announces the semantic value/range and provides increment and decrement actions. Continuous accessibility increments use one hundredth of the span. If rounding leaves the value unchanged, they advance to the next representable value toward the endpoint.

Background, border and corner radius describe the outer view. They do not specify a slider thumb, track or progress fill. Native interiors use platform defaults in this API. For example, a choice may appear as a menu on a phone and a drop-down on a desktop.

To replace the interior, register a native factory with the [built-in control's identity and exact version](native-controls-contract.md). Application factories take precedence over framework defaults, including in embedded hosts. Implement the complete binary contract, native interaction and accessibility behavior on each target you support. [Native Studio](../examples/rust-native-studio) registers a separate extension.

See [Controls Lab](../examples/rust-controls-lab/README.md) for dynamic ranges, keyed choices, progress modes and conditional mounting.
