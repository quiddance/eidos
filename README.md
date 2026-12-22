<p align="center">
  <a href="https://quid.dance/projects/eidos/"><img src=".github/logo.svg" alt="Eidos logo" width="112" height="112"></a>
</p>

<h1 align="center">Eidos</h1>

<p align="center">
  <strong>Build native desktop and mobile interfaces in Rust</strong>
</p>

<p align="center">
  <a href="https://github.com/quiddance/eidos/actions/workflows/native.yml"><img src="https://github.com/quiddance/eidos/actions/workflows/native.yml/badge.svg?branch=main" alt="Native builds CI"></a>
  <a href="crates/eidos/"><img src="https://img.shields.io/badge/UI-Rust-baa4ff" alt="Rust UI"></a>
  <a href="docs/platforms.md"><img src="https://img.shields.io/badge/native%20targets-6-76e0c9" alt="Six native targets"></a>
</p>

<p align="center">
  <a href="https://quid.dance/docs/eidos/">Documentation</a> &nbsp;·&nbsp;
  <a href="docs/getting-started.md">Quick start</a> &nbsp;·&nbsp;
  <a href="examples/README.md">Examples</a> &nbsp;·&nbsp;
  <a href="docs/native-integration.md">Embed a view</a> &nbsp;·&nbsp;
  <a href="docs/design-systems.md">Gallery</a>
</p>

---

Eidos lets you build a standalone app in Rust or embed one view in an existing app. The same layout runs on macOS, iOS, iPadOS, Windows, Linux and Android. Eidos creates the controls with AppKit, UIKit, WinUI 3, GTK 4 or Android Views.

Try typing in **Filter tasks** in the [Tasks app](examples/rust-task-manager/). The native field handles text input, selection and accessibility. A Rust signal holds the query. As you type, Eidos sends changes through the [native bridge](docs/bridge.md) in batches, and rows that still match keep their controls.

## A counter

`ui!` expands to Rust method calls. The label reads a signal and the button changes it. Each click updates the label without rebuilding the button.

```rust
use eidos::{signal, ui, Ui};

fn app() -> Ui {
    let mut ui = Ui::new("Counter", "com.example.counter", 360., 180.);
    let count = signal(0_u64);
    let label = count.clone();

    ui! { ui,
        column(padding: 24, gap: 12) {
            text(move || format!("Count: {}", label.get()));
            button("Add one", move || count.update(|n| *n += 1));
        }
    }
    ui
}

eidos::app!(app);
```

Put this in `src/lib.rs`. The [getting started guide](docs/getting-started.md) gives you the matching Cargo manifest and build commands.

## A settings section

To add a settings section, put this function in the same file. Call `notifications(&mut ui);` just before `app` returns `ui`.

```rust
fn notifications(ui: &mut Ui) {
    let enabled = signal(false);
    let address = signal(String::new());

    ui! { ui,
        column(gap: 8) {
            toggle("Email alerts", enabled.clone());
            show_when(move || enabled.get(), move |ui: &mut Ui| {
                ui.input("Email address", address.clone());
            });
        }
    }
}
```

Turn email alerts on, type an address, then turn alerts off and on again. The field comes back with the address intact because the address signal lives outside `show_when`.

In an [embedded section](docs/native-integration.md#embed-a-section-with-a-variable-height), the parent supplies a width and receives the new height when the field appears or disappears.

## What you can build

Browse the [developer guides](docs/README.md) or start with one of these examples.

- [Forms and editors](docs/editing.md) with rich text, native pickers, [focus control](docs/focus.md) and [keyboard shortcuts](docs/shortcuts.md).
- [Responsive layouts](docs/layout.md) with rows, columns, grids and overlays. Taffy calculates positions using the toolkit's text and control measurements.
- [Keyed lists](crates/eidos/README.md#conditional-sections-and-keyed-collections) that keep each row's state when sorted. For large collections, a [virtual list](crates/eidos/README.md#variable-height-virtual-lists) mounts only the visible rows and a small margin.
- [Interactive drawings](docs/interactions.md) with paths, text, gestures and drag and drop.
- [Native windows](docs/windows.md) that share Rust state, or [custom platform controls](docs/native-integration.md#add-a-native-control) alongside built-in widgets.

## Run an example

With Rust, Python 3.10 or later and Xcode installed, run these commands from the Eidos checkout on macOS. In Tasks, add two rows, edit one and click **Reverse order** to see how the edit follows the row.

```sh
cargo run -p eidos-cli -- build examples/rust-task-manager --target macos --out build/tasks
python3 scripts/build.py macos build/tasks
open build/tasks/build/Eidos.app
```

The first command prepares a native project in a new or empty directory. Repeat the second after editing Rust. See [platform setup](docs/platforms.md) for the other targets.

## Performance

The [surface benchmark](benchmarks/surfaces/README.md) times the work from a state change through synchronous native layout. These three cases place an Eidos view beside native controls.

| Embedded update, p95 | [Mac, AppKit](benchmarks/results/2026-12-13-surfaces/) | [Windows 11 ARM64 VM, WinUI 3](benchmarks/results/2026-12-13-winui/) |
| --- | ---: | ---: |
| Change 10 of 1,000 labels | 2.64 ms | 5.20 ms |
| Rotate the first of 100 rows to the end | 1.64 ms | 2.64 ms |
| Change 20 of 100 wrapping paragraphs | 2.85 ms | 4.24 ms |

In a separate WinUI profile, editing those 20 paragraphs took 20 native text measurements. The other 80 paragraphs kept their cached sizes.

Each value is the 95th percentile of 120 updates on a physical Mac or 240 updates across two Windows runs in Parallels. The timer stops before display presentation. See the [benchmark guide](benchmarks/README.md) for all six targets, raw samples and timing methods.
