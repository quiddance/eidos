# Design tokens and Eidos Gallery

A component can read the current theme through `ui.tokens()`. The app chooses the theme. A preview can switch themes without recreating the component or losing an edit.

[Run the Gallery example](../examples/rust-gallery/README.md) to try the seat selector. Click **Add**, then switch to **Night**. The seat count stays the same while the typeface, colors and spacing change. Open **Tokens** to see the values in use.

See [Designing native Eidos components](platform-design.md) for guidance on system colors, materials, input and adaptive layouts on each platform.

## Define a theme

Use semantic names for the decisions a component makes. For example, two labels might use the same blue today, but only one represents an action. Give each label its own alias so you can change them independently.

```rust
use eidos::{style, Color, DesignTokens, Font, Ui};

fn light() -> DesignTokens {
    let mut t = DesignTokens::new();
    t.set("palette/blue", Color::rgb(0x145acd));
    t.alias("text/action", "palette/blue");
    t.alias("text/link", "palette/blue");
    t.set("space/card", 16.0);
    t.set("type/title", Font::system(20.).weight(600));
    t
}

fn heading(ui: &mut Ui) {
    let t = ui.tokens();
    ui.text(|| "Payment details".into()).style(move || style! {
        font: t.font("type/title").unwrap(),
        foreground: t.color("text/action").unwrap(),
        padding: t.number("space/card").unwrap()
    });
}

fn app() -> Ui {
    let mut ui = Ui::new("Checkout", "com.example.checkout", 400., 340.);
    ui.set_tokens(light()).unwrap();
    heading(&mut ui);
    ui
}
```

Each `Ui` owns one token store. Nested components, keyed rows and conditional sections share it. A different window or embedded surface can use a different theme. Cloning the handle keeps it connected to the same store.

| Value | Read it with | Example use |
| --- | --- | --- |
| `Color` | `color` | Text, background, borders, drawing |
| `f32` | `number` | Padding, width, corner radius, font size |
| `String` or `&str` | `string` | Font family or display text |
| `bool` | `boolean` | Italic text or a presentation option |
| `Font` | `font` | Size, family, weight and italic together |

The typed getters return `None` for a missing name or a different type. Use `unwrap_or` for optional values. `get` returns an optional `TokenValue` and `names` lists the current names in sorted order. For tools that display an entire theme, `entries()` returns a sorted map of resolved values and subscribes to changes across the theme.

Read tokens inside a reactive closure to follow changes. A value read while building a static container stays fixed. To update a container's spacing, use `ui.style(move || style! { ... })` inside its builder. Each style replaces the whole previous style.

```rust
use eidos::{Color, DesignTokens, Font, Ui};

fn contrast_button(ui: &mut Ui, base: DesignTokens) {
    let tokens = ui.tokens();
    ui.button("Use high contrast", move || {
        let mut theme = base.clone();
        theme.set("palette/blue", Color::rgb(0x09255a));
        theme.set("type/title", Font::system(22.).family("Georgia").weight(700).italic(true));
        tokens.replace(theme).unwrap();
    });
}
```

`replace` installs a complete theme. Omitted names disappear. It checks aliases and values before applying the theme, so a missing target or a cycle leaves the previous theme intact. Readers of changed names update together. Replacing a value with an equal value leaves its readers alone.

`font` sets all four font properties. To change one property, put it after `font` in the same `style!` block. The shared properties are `font_family`, `font_size`, `font_weight` (1 to 1000) and `font_italic`. Use a family available on the device. Native font matching, available weights and accessibility scaling vary by platform. Canvas text has its own drawing API.

## Import from Figma

The CLI reads a local JSON file and writes Rust source. Keep the generated file separate from your overrides. To regenerate the example from the repository root, run the following command.

```sh
cargo run -p eidos-cli -- tokens figma examples/rust-gallery/tokens.json --out examples/rust-gallery/src/generated.rs
```

For your own app, put the generated file in `src/generated.rs`, declare `mod generated;` and call `ui.set_tokens(generated::design_tokens())?` in a function that returns a `Result`. The app uses the compiled values and needs no Figma credentials.

The importer accepts two input formats.

- **A single DTCG token file** such as the [example](../examples/rust-gallery/tokens.json). Nested groups become slash-separated names. The reference `{palette.indigo}` points to `palette/indigo`. Supported values include sRGB colors, hex colors, pixel dimensions, numbers, strings, booleans, single font families and font weights. Import each mode file separately.
- **A saved [Figma local variables response](https://developers.figma.com/docs/rest-api/variables-endpoints/)** with `meta.variables` and `meta.variableCollections`. This keeps Figma names and follows variable aliases across collections. Each collection uses its default mode unless you select a matching name.

```sh
cargo run -p eidos-cli -- tokens figma variables.json --out src/night.rs --mode Dark
```

Mode names are case-sensitive. A collection without that mode uses its default. The command fails if no collection has the requested mode, two variables share a name, an alias is broken or a value uses an unsupported format. It validates the input before writing the output. Figma styles, font files and composite typography objects need separate handling. The [example](../examples/rust-gallery/src/lib.rs) combines imported family, size and weight tokens into a `Font`.

## Preview your components

Create a separate [Eidos application package](getting-started.md) for the catalog. Add `eidos-story` from `crates/eidos-story` alongside `eidos` in its dependencies. Import your component functions from the same library you use in the app.

```rust
use eidos::{signal, ui, Signal, Ui};
use eidos_story::{Gallery, StoryProps};

#[derive(StoryProps)]
struct Counter {
    #[story(label = "Starting value", min = 0, max = 20, step = 1)]
    value: Signal<u32>,
    locked: Signal<bool>,
}

fn counter(ui: &mut Ui, props: &Counter) {
    let value = props.value.clone();
    let edit = value.clone();
    let locked = props.locked.clone();
    ui! { ui,
        text(move || format!("Count {}", value.get()));
        button("Add", move || edit.update(|n| *n = (*n + 1).min(20)))
            .style(move || eidos::style! { enabled: !locked.get() });
    }
}

fn app() -> Ui {
    let mut ui = Ui::new("Catalog", "com.example.catalog", 980., 720.);
    Gallery::new()
        .collection("Inputs", |group| {
            group.component("Counter", counter)
                .id("inputs.counter")
                .guide("Press Add to increase the count.", "let count = signal(0u32);")
                .variant("Empty", || Counter { value: signal(0), locked: signal(false) })
                .variant("Locked", || Counter { value: signal(3), locked: signal(true) });
        })
        .mount(&mut ui);
    ui
}
eidos::app!(app);
```

Add more `group.component(...)` calls to the same collection or chain another `.collection(...)`. Use unique names within each group and give each component at least one variant.

### Switch between light and dark

Set the color scheme on each token set to switch Gallery and native controls together. Theme names are display labels. Without an explicit scheme, a theme follows the host.

```rust
use eidos::ColorScheme;

day.set_color_scheme(Some(ColorScheme::Light));
night.set_color_scheme(Some(ColorScheme::Dark));
gallery.theme("Day", day).theme("Night", night).mount(&mut ui);
```

Gallery opens with the first theme and remembers the selected theme by name during hot reload. With no registered themes it uses the UI's existing tokens. Read `ui.color_scheme()` inside a reactive closure when drawing custom controls. Pass `None` to `set_color_scheme` to restore host preferences.

Create fresh signals inside each variant factory. Selecting a different variant or pressing **Reset** runs the factory again. **Compare** mounts each variant independently. Searching the library, switching inspector tabs or changing themes leaves the preview mounted.

### Reuse the built-in catalog

Add `eidos-catalog` from [crates/eidos-catalog](../crates/eidos-catalog/) to your Gallery package alongside `eidos` and `eidos-story`. The catalog contains the same stories as the Eidos Gallery application. Your app can depend on `eidos` alone.

```rust
use eidos::Ui;
use eidos_catalog::BuiltinCatalog;
use eidos_story::Gallery;

fn preview(ui: &mut Ui) {
    Gallery::new()
        .collection("My app", |group| {
            group.component("Greeting", |ui, _: &()| {
                ui.text(|| "Welcome".into());
            }).variant("Default", || ());
        })
        .builtins()
        .mount(ui);
}
```

To include only one group, replace `.builtins()` with `.collection("Account controls", eidos_catalog::forms::register)`. The [catalog modules](../crates/eidos-catalog/src/lib.rs) each expose a `register` function. Collections share your current theme and use their own defaults for missing tokens.

### Add a guide

Chain `.guide(usage, rust)` on a component to add **Guide** beside **Controls** and **Tokens**. All its variants share the note and code. Switching tabs keeps the running preview and its edits. In **Compare**, choose one variant first.

The built-in Rust examples are statements for a builder with `ui: &mut Ui` and `use eidos::*;` in scope. Select text in the read-only editor or use **Copy code**. In a live device preview, use the device’s text selection menu. The host process has no access to the device clipboard.

### Inspect a component's tokens

Open **Tokens** below a single preview. Gallery lists the names the component reads through `ui.tokens()`, including reads in nested components, reactive styles and drawings. If a style switches from `text/action` to `text/disabled`, the list follows it. An alias appears under the name the component requested. For instance, using `space/inset` doesn't add its target `space/medium` to the list.

Acquire the token handle inside the component builder. Gallery can't attribute reads through a handle captured outside the preview or a value that was resolved before rendering.

### Browse the whole theme

Choose **Design tokens** in the sidebar. On narrow screens, tap the **Gallery** logo to open the library from the right. Search by name, category or displayed value. You can also mount a catalog with just a theme and no component collections.

Gallery groups colors and `Font` values by type. For individual values, it uses words in the token name. For example, `title/weight` shows a type sample, `gap/actions` shows the space between two blocks, `radius/card` rounds a rectangle and `size/icon` draws a size bar. Unrecognized names appear under **Other**. Large samples shrink to fit the preview area. The displayed value stays exact.

Switching back to **Components** restores the selected variant and its edited properties. The component renders again, so local state created inside the renderer starts fresh.

### Run Gallery on a device

From the Eidos checkout, list the devices the CLI can see. Use `--doctor` to check the toolchain, device and signing settings without compiling or installing the app. A normal launch runs the same checks, builds the catalog, installs it and opens it.

```sh
cargo run -p eidos-cli -- gallery --list-devices
cargo run -p eidos-cli -- gallery --target android --doctor
cargo run -p eidos-cli -- gallery --target android --device DEVICE_ID
```

Omit `--device` when the target has one available device. If several devices match, copy the ID from the list or use a unique name in quotes. To run your own catalog, pass the standalone package directory or its `Cargo.toml` after `gallery`. The checkout root defaults to [the bundled example](../examples/rust-gallery/).

| Target | Where Gallery runs | Rust target |
| --- | --- | --- |
| `android` | ARM64 Android phone, tablet or emulator, API 26 or newer | `aarch64-linux-android` |
| `ios` or `ipados` | Paired iPhone or iPad on a Mac with Xcode | `aarch64-apple-ios` |
| `ios-simulator` or `ipados-simulator` | Booted iPhone or iPad simulator on an Apple silicon Mac | `aarch64-apple-ios-sim` |

For **Android**, follow the [Android setup guide](platforms.md#android) on macOS or Linux. Install the SDK, Platform-Tools, Build-Tools and NDK in Android Studio's SDK Manager. Point `ANDROID_HOME` at the SDK directory. Enable USB debugging, unlock the phone and accept the [ADB authorization prompt](https://developer.android.com/tools/adb). Gallery uses the local debug key to update the app. If the installed app uses a different key, use the original key or a separate package identifier.

For **iPhone or iPad**, install Xcode with iOS support and open it to complete setup. Pair the device in **Window → Devices and Simulators** and [enable Developer Mode](https://developer.apple.com/documentation/xcode/enabling-developer-mode-on-a-device). Use `security find-identity -v -p codesigning` to find an Apple Development identity. Its certificate, the device and your bundle ID must match the [development profile](https://developer.apple.com/help/account/provisioning-profiles/create-a-development-provisioning-profile/).

Configure [Apple signing in your package](native-integration.md#apple-signing-and-extensions) or supply the settings for one run. Replace the example ID, profile path and certificate fingerprint with yours. Use `--target ipados` for an iPad.

```sh
cargo run -p eidos-cli -- gallery --target ios --device DEVICE_ID \
  --bundle-id com.example.gallery \
  --profile ~/Downloads/Gallery.mobileprovision \
  --signing-identity CERTIFICATE_FINGERPRINT
```

The overrides apply only to the temporary build. To try Gallery without a signing profile, boot a device in Simulator and run `cargo run -p eidos-cli -- gallery --target ios-simulator`.

Without `--watch`, the installed app runs on its own. To include changes in that build, [regenerate any imported tokens](#import-from-figma) and run the launch command again.

### Preview live edits on a device

Add `--watch` to the launch command. Gallery installs a development receiver once per session. Leave the command running while you edit Rust. Your computer rebuilds the catalog and runs its logic and layout. The device draws and measures native controls and sends interactions back. No Rust library is sent to the device.

For an iPhone or iPad, connect a USB cable and install [iproxy](https://github.com/libimobiledevice/libusbmuxd) with [Homebrew](https://formulae.brew.sh/formula/libusbmuxd). Use the same signing settings as for a standalone build. If your package already specifies them, run these commands from the checkout.

```sh
brew install libusbmuxd
cargo run -p eidos-cli -- gallery --target ios --watch --doctor
cargo run -p eidos-cli -- gallery --target ios --watch --device DEVICE_ID
```

Android uses ADB port forwarding. Simulator connects directly on the Mac. Both support the same Rust and token edits.

```sh
cargo run -p eidos-cli -- gallery --target android --watch
cargo run -p eidos-cli -- gallery --target ios-simulator --watch --tokens examples/rust-gallery/tokens.json
```

Try selecting **Seat selector**, pressing **Add** and editing the title in `examples/rust-gallery/src/lib.rs`. The new title appears with the edited count. The [reload rules](#reload-a-running-catalog) also apply to components, groups, variants and token files. Press Ctrl-C in the terminal to end the session.

Use a development bundle ID. The receiver replaces any installed build with that ID and needs the running command. The connection uses loopback and a per-session key. Text entered in a preview reaches the development computer, so use sample data. Live previews support [overlays and popup menus](overlays.md), [advanced controls](advanced-controls.md) and [scoped keyboard shortcuts](shortcuts.md). Secure and one-time-code inputs, extra windows, application menu bars, transfers and system services are outside the live preview.

Rust `cfg(target_os)` checks reflect the development computer. Use a standalone build to test device-specific Rust code, offline use and performance. Restart the watch command when you change the Swift or Java host, native extensions or signing settings.

### Reload a running catalog

On macOS, Linux or Windows, install the [native build tools](platforms.md) and run this command from the Eidos checkout. Replace `examples/rust-gallery` with your standalone catalog package to watch your own components.

```sh
cargo run -p eidos-cli -- gallery examples/rust-gallery --watch
```

Save a Rust file in the catalog or a local library dependency. Cargo rebuilds the catalog incrementally while the current preview stays interactive. After a successful build, the same window shows the updated library. If compilation fails, the terminal shows the error and you can keep using the last working preview.

Gallery matches components by name within a group. A name that's unique across the catalog can also follow a component to a new group. To keep a component selected when you rename it, give it a stable `.id("inputs.counter")` before renaming it. IDs must be unique across groups.

| What changed | What stays open |
| --- | --- |
| Groups, components or variants moved in the list | The same component and named variant |
| The selected variant disappeared | The first variant of the same component |
| The selected component disappeared | The first component in its group, or the first available component if the group is gone |
| The last component disappeared | An empty catalog until you add a component |

Gallery keeps the search query, library visibility, inspector tab and named theme when available. **Compare** stays open if the component still has multiple variants. For a single variant, edited controls from `#[derive(StoryProps)]` keep their values when the field name and type still match and the value fits the new range. Untouched fields pick up new defaults. Custom and skipped fields, local preview state and individual **Compare** previews start fresh.

To edit colors, fonts or spacing without recompiling, add `--tokens examples/rust-gallery/tokens.json`. The file overrides the first registered theme. With a saved Figma variables response, use `--mode Dark` to select a mode. A valid edit updates reactive readers in place. Errors appear in the terminal. Run the [import command](#import-from-figma) to include your changes in a regular build.

Watch mode keeps older library code mapped until the process exits so outstanding callbacks can finish safely. Close the window to end the session. Restart the command after editing the native host or its build configuration.

### Choose controls

`#[derive(StoryProps)]` uses the named fields of your Rust struct. Each editor shares the component's signal, so changes flow both ways. The explorer turns underscores in field names into spaces.

| Field or attribute | Inspector behavior |
| --- | --- |
| `Signal<String>` | Text input |
| `Signal<bool>` | Switch |
| `Signal<Color>` | Color picker and opacity slider |
| Integer or floating-point signal | Numeric input that keeps incomplete edits local |
| `#[story(min = 0, max = 10, step = 1)]` | Slider with a bounded range |
| `#[story(label = "Display name")]` | Custom caption |
| `#[story(skip)]` | Omit a field such as a callback or private state |
| `#[story(with = edit_mode)]` | Call a function with `(&mut Ui, &str, &FieldType)` |

For a component with no properties, use `()` as the factory result. For a custom inspector, implement `StoryProps::controls(&self, ui: &mut Ui)` directly. Eidos uses the same native builders and signal subscriptions in the inspector and the component.
