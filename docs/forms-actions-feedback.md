# Forms, actions and feedback

Open **Forms**, **Actions** or **Feedback** in [Gallery](../examples/rust-gallery/README.md). Pick a variant and open **Guide** to copy the Rust example. You can also [add these collections to your own catalog](design-systems.md#reuse-the-built-in-catalog).

## Forms

A `Form<T, E>` keeps a draft in a signal and a snapshot of the last successful submission. The draft can be a string, a number or a struct. Validation returns `Result<(), E>` so you can use a short message or a set of field errors.

```rust
use eidos::{signal, Field, Form, Ui};

fn profile(ui: &mut Ui) {
    let form = Form::new(signal(String::from("Ada")), |name| {
        if name.trim().is_empty() { Err("Enter a display name") } else { Ok(()) }
    });
    let check = form.clone();
    let field = Field::new("Display name").required(true)
        .error(move || check.validate().err().map(str::to_owned));
    let input = ui.field(field, |ui, label| ui.input(label, form.value()));
    let submit = form.clone();
    let save = move || {
        let _ = submit.submit(|name| println!("Saved {name}"));
    };
    input.on_submit(save.clone());
    ui.button("Save", save);
    let reset = form.clone();
    ui.button("Revert", move || reset.reset());
    ui.text(move || if form.is_dirty() { "Unsaved changes" } else { "Saved" }.into());
}
```

`validate()` checks the current draft. `submit` validates a snapshot, calls the save closure only on success and records the submitted snapshot. `reset()` restores that value, or the initial value before the first submission. If a network request can fail, validate first and track the pending request separately. Calling `submit` marks the snapshot saved as soon as the closure returns.

| Control | Binding and behavior |
| --- | --- |
| `ui.radio_group` | Pass pairs of unique keys and labels plus a signal holding one key. Use a key from the options as the initial selection. |
| `ui.checkbox` | Pass a spoken name and a Boolean signal. The checkbox has no visible caption. Use it beside your own row content. |
| `ui.checkbox_with_action` | Add a callback that receives the new Boolean after activation. Programmatic changes to the signal leave the callback silent. |
| `ui.checkbox_group` | Pass the same kind of pairs and a signal holding a vector of keys. Select all adds the missing options or clears the group. Keys outside the group stay in the vector. |
| `ui.tag_input` | Bind a vector of strings. Return or Add tag trims the new text and skips blanks and exact duplicates. Activate a tag to remove it. |
| `ui.password_field` | Bind a string signal. The field starts masked. Show password reveals the same value and Hide password masks it again. |

```rust
use eidos::{signal, Ui};

fn preferences(ui: &mut Ui) {
    ui.radio_group("Delivery", [(1, "Standard"), (2, "Express")], signal(1));
    ui.checkbox_group("alerts", [("mail", "Email"), ("sms", "SMS")], signal(vec!["mail"]));
    ui.tag_input("Topics", signal(vec!["Design".to_owned()]));
    ui.password_field("Password", signal(String::new()));
}
```

Revealing a password remounts the native editor and can move the caret. Both modes omit the value from `Ui::inspect()`. The signal and the local native updates still contain the text. Keep passwords out of logs, inspector properties and saved state. Live device previews exclude secure fields. Use a standalone build and sample values to check password entry.

## Actions

Use `button_group` for related commands with independent focus targets. A `split_button` gives the most common command its own action and opens a native menu for alternatives. For a menu without a primary action, use `menu_button`. Its [menu items](menus.md) can include checked items, separators and submenus.

```rust
use eidos::{signal, MenuItem, Ui};

fn tools(ui: &mut Ui) {
    let pinned = signal(false);
    ui.button_group(|ui| {
        ui.toggle_button("Pin", pinned);
        ui.link("Help", signal(false), || println!("Open help"));
    });
    ui.split_button("Send", || println!("Send now"), "Options", || vec![
        MenuItem::Action { key: "later", label: "Schedule".into(), enabled: true, checked: None },
    ], |key| println!("Selected {key}"));
}
```

A toggle button reads and writes a Boolean. A link calls your navigation callback, then marks its visited signal true. Decide where to navigate in the callback. For external destinations, see [system services](system-services.md).

Use a short action name such as “Send” for the primary half of a split button. Give the menu its own name, such as “Send options”. Some hosts display only the menu indicator and use the name for accessibility. Leave arrows out of the label. The host chooses the indicator and its placement.

## Feedback

Use a banner for a message that stays with the current view. Supply any actions in its content closure. Use an empty state when a successful query returns no items. An error state offers Retry. For a process with known stages, `ProgressSteps::new(labels, current)` takes a zero-based step index. Set it to the number of stages to mark every step complete.

`AsyncView<T, E>` describes a request's state. The app starts the request and writes its result to the signal. The view shows native progress while loading. Success and error renderers receive signals, so subsequent results can update their content in place.

```rust
use eidos::{signal, AsyncView, Signal, Ui};

fn drafts(ui: &mut Ui) {
    let state = signal(AsyncView::Error("Offline"));
    let retry = state.clone();
    ui.async_view("Loading drafts", state,
        |ui, title: Signal<&str>| { ui.text(move || title.get().into()); },
        |ui| { ui.text(|| "No drafts".into()); },
        |ui, reason| { ui.text(move || reason.get().into()); },
        move || retry.set(AsyncView::Success("Recovered draft")),
    );
}
```

## Design tokens

| Tokens | Defaults |
| --- | --- |
| `form/gap`, `button-group/gap` | 8 and 6 logical units |
| `link/default`, `link/visited` | Fall back to `emphasis`, then the native button color |
| `banner/background`, `banner/radius` | Translucent blue and 10 logical units |
| `space/small`, `space/inset` | 8 units between feedback elements and 16 around them |

## Platform checks

| Platform | What to try |
| --- | --- |
| macOS | Check the [radio and checkbox states](https://developer.apple.com/design/human-interface-guidelines/toggles) with keyboard navigation enabled. Use Return to save a field. |
| iOS | Use short labels for [data entry](https://developer.apple.com/design/human-interface-guidelines/entering-data). Check the selected and mixed symbols with VoiceOver, larger text and the software keyboard. |
| iPadOS | Test [buttons](https://developer.apple.com/design/human-interface-guidelines/buttons) with touch, pointer and an external keyboard. Resize the window with a form open. |
| Android | Check the [radio buttons](https://developer.android.com/develop/ui/views/components/radiobutton) and [checkboxes](https://developer.android.com/develop/ui/views/components/checkbox) with TalkBack. Try the IME Done action on a tag. |
| Windows | Keep the [radio group](https://learn.microsoft.com/en-us/windows/apps/develop/ui/controls/radio-button) distinct from independent [checkboxes](https://learn.microsoft.com/en-us/windows/apps/develop/ui/controls/checkbox). Check mixed state in a contrast theme and with Narrator. |
| Linux | Test [GTK check buttons](https://docs.gtk.org/gtk4/class.CheckButton.html) with Space, arrow keys and a high-contrast theme. Verify that Retry remains reachable after an error. |
