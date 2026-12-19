# Eidos examples

Start with [Hello](rust-hello/README.md) to check your [platform setup](../docs/platforms.md). For an app you can edit, try [Tasks](rust-task-manager/README.md). Its [Rust source](rust-task-manager/src/lib.rs) keeps the task model and keyed rows in one file.

Run the commands in this directory's guides from the repository root. Each standalone example includes a macOS build. See [Getting started](../docs/getting-started.md) for the steps behind those commands.

## First apps

| Example | What to try | App identifier |
| --- | --- | --- |
| [Hello](rust-hello/README.md) | Display one native label and check your build. | `dev.eidos.hello` |
| [Layout](rust-layout/README.md) | Give one column a fixed width and let the other take the remaining space. | `dev.eidos.layout` |
| [Strings](rust-strings/README.md) | Edit Georgian and Japanese text alongside an emoji. | `dev.eidos.strings` |
| [Profile](rust-form/README.md) | Validate a name and email, reveal optional notes and preview the submission locally. | `dev.eidos.profile` |
| [Tasks](rust-task-manager/README.md) | Add tasks, edit text, filter, reorder, complete and remove them. | `dev.eidos.tasks` |
| [State Lab](rust-state-lab/README.md) | Change independent counters, switch the observed counter, batch a name change, reorder keyed counters and unmount/remount the local panel. | `dev.eidos.statelab` |
| [Accounts](rust-dashboard/README.md) | Change account data and inspect the derived dashboard totals. | `dev.eidos.dashboard` |

## Controls and layout

| Example | What to try | App identifier |
| --- | --- | --- |
| [Gallery](rust-gallery/README.md) | Edit live properties, compare variants and inspect design tokens. | `dev.eidos.gallery` |
| [Showcase](rust-showcase/README.md) | Filter the gallery and see which previews keep their state. | `dev.eidos.showcase` |
| [Appearance](rust-appearance/README.md) | Change the custom theme, disable the preview button and restore native defaults. | `dev.eidos.appearance` |
| [Layout Lab](rust-layout-lab/README.md) | Resize the native viewport, switch grid columns, span a card, wrap rows and position an overlay. | `dev.eidos.layoutlab` |
| [Controls Lab](rust-controls-lab/README.md) | Change fractional ranges, reorder choices and switch native progress modes. | `dev.eidos.controlslab` |
| [Editor Lab](rust-editor-lab/README.md) | Edit Unicode text, format selections and observe native composition. | `dev.eidos.editorlab` |
| [Picker Lab](rust-picker-lab/README.md) | Choose dates, times and RGB colors, then change the allowed bounds. | `dev.eidos.pickerlab` |
| [Split Lab](rust-split-lab/README.md) | Resize nested panes and retain edited documents through collapse and restoration. | `dev.eidos.splitlab` |
| [Image Gallery](rust-image-gallery/README.md) | Share PNG/JPEG sources, change fit, remount views and open an image file. | `dev.eidos.imagegallery` |
| [Environment Lab](rust-environment-lab/README.md) | Observe native preferences, switch the custom palette and start or stop a motion-aware progress preview. | `dev.eidos.environmentlab` |

## Input and windows

| Example | What to try | App identifier |
| --- | --- | --- |
| [Focus Lab](rust-focus-lab/README.md) | Request focus for native controls, disable a target and remove a conditional field. | `dev.eidos.focuslab` |
| [Keyboard Lab](rust-keyboard-lab/README.md) | Press the same shortcut with focus in two different scopes. | `dev.eidos.keyboardlab` |
| [Interaction Lab](rust-interaction-lab/README.md) | Move, scale and rotate the canvas artwork with native gestures or labeled controls. Observe contact IDs and compare canvas manipulation with parent scrolling. | `dev.eidos.interactionlab` |
| [Transfer Lab](rust-transfer-lab/README.md) | Drag text or a generated file to the target, change its byte limit, cancel a pending drop and share a received file. | `dev.eidos.transferlab` |
| [Dialog Lab](rust-dialog-lab/README.md) | Queue an alert, cancel it or chain a confirmation. | `dev.eidos.dialoglab` |
| [Menu Lab](rust-menu-lab/README.md) | Share checked actions between an anchored menu and a menu bar. | `dev.eidos.menulab` |
| [Window Lab](rust-window-lab/README.md) | Open a child window that shares state with its parent. | `dev.eidos.windowlab` |

## Services and background work

| Example | What to try | App identifier |
| --- | --- | --- |
| [System Services](rust-system-services/README.md) | Copy and paste text, save and load preferences across relaunch, open a URL, inspect capabilities and cancel a scoped read. | `dev.eidos.systemservices` |
| [File Workbench](rust-file-workbench/README.md) | Open a file, inspect the first 32 bytes and export a copy. | `dev.eidos.fileworkbench` |
| [Async Catalog](rust-async-catalog/README.md) | Load records on a worker, inspect progress, cancel, replace a request, and retry a failure. | `dev.eidos.asynccatalog` |

## Large lists and drawing

| Example | What to try | App identifier |
| --- | --- | --- |
| [Virtual Records](rust-virtual-records/README.md) | Choose a million records, jump to Last, expand a row, edit Row text, filter even records, reverse the order and narrow the viewport. Row heights follow the native text measurement. | `dev.eidos.virtualrecords` |
| [Drawing Studio](rust-drawing-studio/README.md) | Select a chart bar by pointer or Previous/Next. Turn off Interactive chart, choose 100, 1,000 or 10,000 drawing groups, then shift the retained scene. | `dev.eidos.drawingstudio` |
| [Performance Lab](rust-performance-lab/README.md) | Compare individual and batched writes with every row mounted. | `dev.eidos.performance` |

## Native integration and benchmarks

| Example | What to try | App identifier |
| --- | --- | --- |
| [Native Studio](rust-native-studio/README.md) | Change a platform slider, disable it, and unmount or remount its native extension. | `dev.eidos.nativestudio` |
| [Embedded surfaces](rust-embedded/README.md) | Mount two surfaces with separate snapshots and intent callbacks. | `dev.eidos.embedded` |
| [Browser](rust-browser/README.md) | Connect a native toolbar to a Chromium page on macOS or Linux X11. | `dev.eidos.browser` |
| [Native Benchmark](rust-native-bench/README.md) | Drive a list, drawing or resize workload from a native test harness. | `dev.eidos.nativebench` |

## Build several apps

[review-apps.py](../scripts/review-apps.py) builds a selection of interactive examples. Run it with `--help` to list the accepted names. Use the directory name without `rust-` for each `--app` argument. Omit `--app` to build the full selection. The script writes artifacts and a `catalog.json` with launch arguments to `build/review-apps/<target>/`.

```sh
python3 scripts/review-apps.py macos --app virtual-records --app drawing-studio
open 'build/review-apps/macos/Eidos Virtual Records.app'
```

For iPhone or iPad, replace the UDID with one from `xcrun simctl list devices booted`. The `--device` option installs each selected app.

```sh
python3 scripts/review-apps.py ios-simulator --app virtual-records --device IPHONE_UDID
python3 scripts/review-apps.py ipados-simulator --app virtual-records --device IPAD_UDID
xcrun simctl launch IPHONE_UDID dev.eidos.virtualrecords
```

On Android, add the SDK's `platform-tools` to `PATH` and replace `ANDROID_SERIAL` with a serial from `adb devices`.

```sh
python3 scripts/review-apps.py android --app virtual-records --device ANDROID_SERIAL
adb -s ANDROID_SERIAL shell am start -n dev.eidos.virtualrecords/dev.eidos.EidosHost
```

On Linux, install the GTK 4 development packages before building.

```sh
python3 scripts/review-apps.py linux --app virtual-records
'build/review-apps/linux/Eidos Virtual Records'
```

On Windows, use the [WinUI build instructions](../docs/platforms.md#windows) in a Visual Studio developer shell. The review script copies only the executable. Run the app in its original build directory so WinUI can find the runtime files and language resources.

```powershell
cargo run -p eidos-cli -- build examples/rust-virtual-records --target windows --out build/records
python scripts/build.py windows build/records
& 'build/records/build/Eidos.exe'
```
