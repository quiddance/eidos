# Eidos

Build native applications in Rust for macOS, iPhone, iPad, Windows, Linux, and Android. Compose views with `ui!`, keep state in typed signals, and let the platform handle input, accessibility, and rendering.

Eidos uses AppKit, UIKit, Win32 controls, GTK 4, and Android views. Taffy calculates geometry from native measurements. State changes update the properties that depend on them through a binary C ABI.

## Run an example

Install Rust, Python 3.10 or later, and the platform's development tools. On macOS, select an installed Xcode, then run these commands from the Eidos checkout:

```sh
cargo run -p eidos-cli -- build examples/rust-task-manager --target macos --out build/tasks-macos
python3 scripts/build.py macos build/tasks-macos
open build/tasks-macos/build/Eidos.app
```

The first command prepares a native project in an empty output directory. The second compiles the Rust application and native host in release mode. Repeat the second command after editing Rust application code. Generate into a new directory when updating the native host or package metadata.

See [platform setup](docs/platforms.md) for the other targets.

## Write an interface

An application is an ordinary Rust library. This counter creates a native label and button:

```rust
use eidos::{signal, ui, Ui};

fn app() -> Ui {
    let mut ui = Ui::new("Counter", "com.example.counter", 640., 480.);
    let count = signal(0_u64);
    let label = count.clone();

    ui! { ui,
        column(gap: 12, padding: 24) {
            text(move || format!("Count: {}", label.get()));
            button("Add one", move || count.update(|n| *n += 1));
        }
    }
    ui
}

eidos::app!(app);
```

`ui!` expands to Rust builder calls. Closures capture normal Rust values, so application logic can use structs, enums, collections, and functions. A cloned signal shares its state. Reading a signal inside a label or memo subscribes that calculation to changes.

Use `memo` for derived values and `batch` when several writes belong to one action. Inputs bind to `Signal<String>` and toggles to `Signal<bool>`. `show_when` owns a conditional view's lifetime. `for_each_keyed` preserves each row's native controls and local state when its position changes; the row receives a signal containing the latest item.

Read the [UI guide](crates/eidos/README.md) for composition and styling, the [state guide](crates/eidos-state/README.md) for signal semantics, and the [application package guide](crates/eidos-compiler/README.md) to create your own package.

Use shared properties such as `font_size`, `background`, and `radius` to style controls. Eidos maps them to each toolkit's native API. Prefixes identify platform-specific capabilities, such as `android::elevation` and `macos::bezel_style`; differences in native naming do not require different Eidos properties.

## Explore the apps

Use the [interactive app guide](examples/README.md) to build the interactive review set, install it on simulators, and open the apps on each platform.

| App | What to try |
| --- | --- |
| [Hello](examples/rust-hello) | Build a small app with a native label and button |
| [Layout](examples/rust-layout) | Arrange rows and columns with spacing and flexible widths |
| [Layout Lab](examples/rust-layout-lab) | Resize responsive grids, change spans, wrap rows and position overlays |
| [Strings](examples/rust-strings) | Edit Unicode text and display punctuation literally |
| [Tasks](examples/rust-task-manager) | Add and edit tasks, filter them, change completion, and reorder retained rows |
| [Profile form](examples/rust-form) | Validate input, reveal optional fields, submit a typed value, and reset a batch of fields |
| [State lab](examples/rust-state-lab) | Compose state, switch dependencies, mount local state, and change geometry |
| [Dashboard](examples/rust-dashboard) | Search and sort records, switch destinations, select details, and refresh records |
| [Dialog Lab](examples/rust-dialog-lab) | Native alerts and confirmations with scoped cancellation |
| [Menu Lab](examples/rust-menu-lab) | Reactive native menus, checked actions, and menu bar availability |
| [Window Lab](examples/rust-window-lab) | Independent native windows sharing typed signals |
| [Keyboard Lab](examples/rust-keyboard-lab) | Scoped native shortcuts, editing policies, and reactive rebinding |
| [Focus Lab](examples/rust-focus-lab) | Request and observe native focus across controls and conditional views |
| [Environment Lab](examples/rust-environment-lab) | Observe native color and motion preferences in a reactive custom preview |
| [Image Gallery](examples/rust-image-gallery) | Share image sources, change content fit, and observe native decoding |
| [Editor Lab](examples/rust-editor-lab) | Edit multiline text, apply formatting, observe native selection and composition |
| [Picker Lab](examples/rust-picker-lab) | Choose civil dates, times and RGB colors with reactive bounds |
| [Split Lab](examples/rust-split-lab) | Resize nested panes, collapse and restore their retained editors |
| [Controls Lab](examples/rust-controls-lab) | Edit native sliders and choices, change their models, and switch progress modes |
| [Native Studio](examples/rust-native-studio) | Register platform sliders with typed binary properties and events |
| [Async Catalog](examples/rust-async-catalog) | Deliver worker progress, cancel requests, and discard stale results |
| [System Services](examples/rust-system-services) | Copy and paste text, persist preferences, open URLs and cancel scoped requests |
| [File Workbench](examples/rust-file-workbench) | Read a bounded file snapshot and export bytes through native pickers |
| [Appearance](examples/rust-appearance) | Apply shared styles, use native-only properties, and restore defaults |
| [Showcase](examples/rust-showcase) | Search capability previews and change their presentation |
| [Performance lab](examples/rust-performance-lab) | Create controlled workloads and compare isolated and batched updates |
| [Virtual records](examples/rust-virtual-records) | Browse a million records, edit row text, expand wrapped rows, filter, reverse, and navigate with First, Last, or Jump |
| [Drawing studio](examples/rust-drawing-studio) | Select chart data with a pointer or native controls and change a retained drawing |
| [Interaction Lab](examples/rust-interaction-lab) | Track multiple contacts and manipulate a canvas with native gestures |
| [Transfer Lab](examples/rust-transfer-lab) | Drag text or file snapshots between labeled surfaces and cancel pending drops |

Each app runs without an account or remote service. Most examples keep data in memory and reset when closed. System Services persists application preferences. File Workbench imports a snapshot of a selected file and exports bytes to a destination chosen in the native picker.

The optional [Chromium browser](examples/rust-browser) uses a separately built engine and a persistent browser profile. Its [macOS and Linux host setup](experiments/chromium/README.md) is separate from the review-app launcher.

## Native integration

The generated project contains native host source, an ABI header, and packaging metadata. It links your compiled Rust library. Commands carry numeric IDs, fixed-size fields, and borrowed UTF-8 slices; application state stays in Rust. The native update path does not parse JSON.

`Ui::inspect()` returns an explicit snapshot for inspection tools, including source locations. See the [bridge guide](docs/bridge.md) for ownership and update ordering.

Use `virtual_list` for large collections. It mounts the visible rows plus an overscan margin and measures their content through the native toolkit. Rows can wrap or expand without a declared item height. `VirtualSource::signal` and `VirtualSource::memo` work with reactive collections; indexed providers can generate records on demand. Keep edits and selection in application state so they survive a row leaving the viewport.

Use `canvas` for custom drawing alongside native controls. A reactive closure builds a retained `Drawing` with shapes, paths, text, transforms, and clipping. Native paint callbacks replay it without calling Rust. Pointer events use the drawing's logical coordinates. Supply an accessible label and native controls or text for interactions and information within the drawing. The [interaction guide](docs/interactions.md) covers contact tracking, canvas gestures, and native text and file transfers.

Eidos also provides rows, columns, text, buttons, text inputs, toggles, scrolling, conditional views, and keyed collections. `for_each_keyed` instantiates every row; choose it for bounded collections that need to stay mounted. Use scoped channels for background results and registered native extensions for platform views. Navigation, persistence, and rich text still need application code. See the [native integration guide](docs/native-integration.md) for source packaging, external hosts, lifecycle events, and Apple signing.

The [performance guide](benchmarks/README.md) explains how to measure framework work. Display presentation also depends on the native toolkit and compositor; a fast layout calculation alone cannot establish a frame-rate guarantee.
